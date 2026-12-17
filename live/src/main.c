/* tsa - live prices and per-minute forecasts.  See live/README.md. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <process.h>
#include <stdarg.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "feed.h"
#include "model.h"
#include "score.h"
#include "store.h"
#include "ui.h"

#define MAX_SYMS      16
#define BAR           60
#define MAX_STEPS     30               /* older than this: market closed, no forecast */
#define REFIT_MS      (30 * 60 * 1000.0)
#define PENDING       64
#define HIST          240              /* bars sent to the dashboard chart */
#define LATER         15
#define MODEL_ID      "garch-t-1"      /* change when the model changes, so scores stay separate */
#define CARD_MS       60000.0
#define FIT_BARS_MIN  300
#define FIT_BARS_MAX  10000            /* fit on recent bars only, about 7 to 10 days */
#define MAX_SERIES    600000
#define SETTLE_SEC    1200             /* record bars once the delayed feed is done with them */

/* ---- a symbol's series ---- */

typedef struct {
    int n;
    long long t[MAX_SERIES];
    double c[MAX_SERIES], r[MAX_SERIES];
    int gap[MAX_SERIES];
} Series;

static void series_add(Series *s, long long t, double c)
{
    if (s->n && t <= s->t[s->n - 1]) return;
    if (s->n == MAX_SERIES) {
        int drop = MAX_SERIES / 4, keep = MAX_SERIES - drop;
        memmove(s->t, s->t + drop, keep * sizeof *s->t);
        memmove(s->c, s->c + drop, keep * sizeof *s->c);
        memmove(s->r, s->r + drop, keep * sizeof *s->r);
        memmove(s->gap, s->gap + drop, keep * sizeof *s->gap);
        s->n = keep;
    }
    int i = s->n++;
    s->t[i] = t;
    s->c[i] = c;
    s->gap[i] = i ? (int)((t - s->t[i - 1]) / BAR) : 0;
    s->r[i] = i ? RET_SCALE * log(c / s->c[i - 1]) : 0;
}

/* Fit on the bars just before end and bring the state up to date with them. */
static int fit_recent(const Series *s, int end, Params *p, State *st)
{
    int from = end > FIT_BARS_MAX ? end - FIT_BARS_MAX : 0;
    if (!model_fit(s->r + from, s->gap + from, end - from, p)) return 0;
    model_loglik(p, s->r + from, s->gap + from, end - from, st);
    return 1;
}

/* ---- live engine: one worker thread and one connection per symbol ---- */

typedef struct { long long target; Forecast f; } Pending;

typedef struct {
    char symbol[24], name[64], status[48];
    int ready, have_fc, steps;
    double price, change_pct;
    long long price_time, target;
    Forecast now, later;               /* end of this minute; 15 minutes after */
    double net_ms, calc_us;
    int scored, in80, in95;
    int nh, nf;                        /* chart: recent bars, then the forecast fan */
    long long ht[HIST];                /* bar close times; fan[k] is k+1 minutes after the last */
    double hc[HIST];
    Forecast fan[MAX_STEPS + LATER];
} Row;

enum { SLOT_FREE, SLOT_ON, SLOT_REMOVING };

static Row rows[MAX_SYMS];
static int nrows;                      /* slots ever used; only the dashboard frees any */
static volatile LONG slot[MAX_SYMS];
static HANDLE threads[MAX_SYMS];
static Card cards[MAX_SYMS];

static int load_stored(Series *s, const char *sym);
static int make_card(const Series *s, const char *sym, Card *card);
static SRWLOCK lock = SRWLOCK_INIT;
static volatile LONG stopping;
static int poll_ms = 5000;

static void set_status(int i, const char *s)
{
    AcquireSRWLockExclusive(&lock);
    snprintf(rows[i].status, sizeof rows[i].status, "%s", s);
    ReleaseSRWLockExclusive(&lock);
}

static void describe_error(int rc, char *buf, size_t n)
{
    if (rc == 404) snprintf(buf, n, "unknown symbol");
    else if (rc == 429) snprintf(buf, n, "rate limited, backing off");
    else if (rc > 0) snprintf(buf, n, "feed error HTTP %d", rc);
    else snprintf(buf, n, "no connection or no data");
}

static void score(Row *row, Pending *pend, const Series *s, int from)
{
    for (int i = from; i < s->n; i++)
        for (int k = 0; k < PENDING; k++)
            if (pend[k].target && pend[k].target == s->t[i] + BAR) {
                const Forecast *f = &pend[k].f;
                row->scored++;
                row->in80 += s->c[i] >= f->lo80 && s->c[i] <= f->hi80;
                row->in95 += s->c[i] >= f->lo95 && s->c[i] <= f->hi95;
                pend[k].target = 0;
            }
}

static unsigned __stdcall worker(void *arg)
{
    int id = (int)(intptr_t)arg, fitted = 0, fails = 0, npend = 0;
    Series *s = calloc(1, sizeof *s);
    Chart *ch = calloc(1, sizeof *ch);
    Feed *feed = feed_open();
    Pending pend[PENDING] = {0};
    Params p = {0};
    State st = {0};
    double last_fit = 0, last_card = 0;
    int loaded = 0;
    Row row;

    if (!s || !ch || !feed) { set_status(id, "could not start"); goto out; }
    row = rows[id];
    load_stored(s, row.symbol);

    while (!stopping && slot[id] == SLOT_ON) {
        double start = now_ms(), net = 0, parse = 0;
        int rc = feed_chart(feed, row.symbol, loaded ? "1d" : "7d", "1m", ch, &net, &parse);
        if (rc) {
            char msg[48];
            describe_error(rc, msg, sizeof msg);
            set_status(id, msg);
            if (rc == 404) break;
            if (fails < 5) fails++;
        } else {
            fails = 0;
            loaded = 1;
            double t0 = now_ms();
            int from = s->n;
            long long newest = from ? s->t[from - 1] : 0;
            for (int i = 0; i < ch->n; i++) series_add(s, ch->t[i], ch->c[i]);
            if (s->n < from) {                       /* buffer was trimmed */
                from = s->n;
                while (from && s->t[from - 1] > newest) from--;
            }
            if (fitted) {
                for (int i = from; i < s->n; i++) model_update(&p, &st, s->r[i], s->gap[i]);
            } else if (s->n >= FIT_BARS_MIN && fit_recent(s, s->n, &p, &st)) {
                fitted = 1;
                last_fit = now_ms();
                t0 = last_fit;                       /* don't report the fit as update time */
            }
            score(&row, pend, s, from);

            row.ready = 1;
            row.have_fc = row.nf = 0;
            row.nh = s->n < HIST ? s->n : HIST;
            for (int k = 0; k < row.nh; k++) {
                row.ht[k] = s->t[s->n - row.nh + k] + BAR;
                row.hc[k] = s->c[s->n - row.nh + k];
            }
            row.price = ch->price;
            row.change_pct = ch->change_pct;
            row.price_time = ch->price_time;
            row.net_ms = net;
            snprintf(row.name, sizeof row.name, "%s", ch->name);
            snprintf(row.status, sizeof row.status, "%s", fitted ? "" : "not enough history");
            if (fitted) {
                long long now = (long long)time(NULL);
                int i = s->n - 1;
                row.target = now / BAR * BAR + BAR;
                /* The feed can lag, so look as far ahead as it takes to reach this minute. */
                long long steps = (row.target - (s->t[i] + BAR)) / BAR;
                if (steps < 1) steps = 1;
                if (steps <= MAX_STEPS) {
                    row.steps = (int)steps;
                    row.have_fc = 1;
                    model_forecast(&p, &st, s->c[i], row.steps, &row.now);
                    model_forecast(&p, &st, s->c[i], row.steps + LATER, &row.later);
                    row.nf = row.steps + LATER;
                    for (int k = 0; k < row.nf; k++) model_forecast(&p, &st, s->c[i], k + 1, &row.fan[k]);
                    int prev = (npend + PENDING - 1) % PENDING;
                    if (pend[prev].target != row.target) {
                        pend[npend].target = row.target;
                        pend[npend].f = row.now;
                        npend = (npend + 1) % PENDING;
                    }
                } else snprintf(row.status, sizeof row.status, "market closed");
            }
            row.calc_us = 1000 * (parse + now_ms() - t0);
            AcquireSRWLockExclusive(&lock);
            rows[id] = row;
            ReleaseSRWLockExclusive(&lock);

            if (!last_card || now_ms() - last_card > CARD_MS) {
                Card card;
                if (make_card(s, row.symbol, &card)) {
                    AcquireSRWLockExclusive(&lock);
                    cards[id] = card;
                    ReleaseSRWLockExclusive(&lock);
                }
                last_card = now_ms();
            }

            /* Refit after publishing so the user never waits for it. */
            if (fitted && now_ms() - last_fit > REFIT_MS) {
                Params q;
                State z;
                if (fit_recent(s, s->n, &q, &z)) { p = q; st = z; }
                last_fit = now_ms();
            }
        }
        double wait = poll_ms * (double)(1 << fails) - (now_ms() - start);
        for (; wait > 0 && !stopping && slot[id] == SLOT_ON; wait -= 100) Sleep(wait > 100 ? 100 : (DWORD)wait);
    }
out:
    feed_close(feed);
    free(s);
    free(ch);
    /* After an error the row stays visible until the user removes it. */
    while (!stopping && slot[id] == SLOT_ON) Sleep(100);
    InterlockedExchange(&slot[id], SLOT_FREE);
    return 0;
}

static void start_worker(int i)
{
    threads[i] = (HANDLE)_beginthreadex(NULL, 0, worker, (void *)(intptr_t)i, 0, NULL);
}

static void stop_workers(void)
{
    InterlockedExchange(&stopping, 1);
    for (int i = 0; i < nrows; i++)
        if (threads[i]) WaitForSingleObject(threads[i], 15000);
}

/* ---- display ---- */

static void clock_str(long long t, char *b, size_t n)
{
    time_t tt = (time_t)t;
    struct tm tm;
    localtime_s(&tm, &tt);
    strftime(b, n, "%H:%M", &tm);
}

static void age_str(long long sec, char *b, size_t n)
{
    if (sec < 0) sec = 0;
    if (sec < 120) snprintf(b, n, "%llds", sec);
    else if (sec < 7200) snprintf(b, n, "%lldm", sec / 60);
    else if (sec < 172800) snprintf(b, n, "%lldh", sec / 3600);
    else snprintf(b, n, "%lldd", sec / 86400);
}

static void render(int color)
{
    Row r[MAX_SYMS];
    AcquireSRWLockShared(&lock);
    memcpy(r, rows, sizeof r);
    ReleaseSRWLockShared(&lock);

    const char *eol = color ? "\x1b[K\n" : "\n", *off = color ? "\x1b[0m" : "";
    long long now = (long long)time(NULL);
    char a[16], b[16];
    clock_str(now / BAR * BAR + BAR, a, sizeof a);
    clock_str(now / BAR * BAR + BAR + 15 * BAR, b, sizeof b);
    if (color) printf("\x1b[H");
    printf("%-9s %10s %8s %6s | %-10s %-21s %5s | %-10s %-21s | %s%s", "SYMBOL", "LAST", "DAY",
           "DELAY", a, "95% range", "P(up)", b, "95% range", "net / calc", eol);
    for (int i = 0; i < nrows; i++) {
        Row *w = &r[i];
        if (!w->ready) {
            printf("%-9s %s%s", w->symbol, w->status[0] ? w->status : "loading...", eol);
            continue;
        }
        char age[16], r1[40] = "", r2[40] = "";
        int d = w->price < 10 ? 4 : w->price < 1000 ? 3 : 2;
        age_str(now - w->price_time, age, sizeof age);
        printf("%-9s %10.*f %s%+7.2f%%%s %6s | ", w->symbol, d, w->price,
               !color ? "" : w->change_pct < 0 ? "\x1b[31m" : "\x1b[32m", w->change_pct, off, age);
        if (w->have_fc) {
            snprintf(r1, sizeof r1, "%.*f - %.*f", d, w->now.lo95, d, w->now.hi95);
            snprintf(r2, sizeof r2, "%.*f - %.*f", d, w->later.lo95, d, w->later.hi95);
            printf("%-10.*f %-21s %4.0f%% | %-10.*f %-21s | %.0f ms / %.0f us", d, w->now.price, r1,
                   100 * w->now.p_up, d, w->later.price, r2, w->net_ms, w->calc_us);
        }
        printf("%s%s", w->status, eol);
    }
    printf("%s", eol);
    for (int i = 0; i < nrows; i++)
        if (r[i].scored)
            printf("%-9s this session: %d of %d closes inside the 95%% range, %d inside 80%%%s",
                   r[i].symbol, r[i].in95, r[i].scored, r[i].in80, eol);
    printf("Forecasts are for the close of the minute shown. DELAY is the age of the quote.%s", eol);
    printf("P(up) is versus the last completed bar. Research tool, not investment advice.%s", eol);
    if (color) printf("Ctrl+C to quit.\x1b[J");
    fflush(stdout);
}

static BOOL WINAPI on_ctrl(DWORD type) { (void)type; InterlockedExchange(&stopping, 1); return TRUE; }

static int run_live(int once)
{
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    int vt = !once && GetConsoleMode(out, &mode) &&
             SetConsoleMode(out, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    if (!vt) once = 1;
    static char buf[1 << 16];
    setvbuf(stdout, buf, _IOFBF, sizeof buf);
    SetConsoleCtrlHandler(on_ctrl, TRUE);
    for (int i = 0; i < nrows; i++) start_worker(i);
    if (vt) printf("\x1b[?1049h\x1b[?25l");
    int failed = 0;
    for (int tick = 0; !stopping; tick++) {
        if (!once) { render(1); Sleep(250); continue; }
        int waiting = 0;
        failed = 0;
        AcquireSRWLockShared(&lock);
        for (int i = 0; i < nrows; i++) {
            waiting += !rows[i].ready && !rows[i].status[0];
            failed += !rows[i].ready;
        }
        ReleaseSRWLockShared(&lock);
        if (!waiting || tick > 600) break;
        Sleep(50);
    }
    if (vt) { printf("\x1b[?25h\x1b[?1049l"); fflush(stdout); SetConsoleMode(out, mode); }
    if (once && !stopping) render(0);
    stop_workers();
    return failed ? 1 : 0;
}

/* ---- recorder ---- */

static char data_dir[MAX_PATH];

static void data_path(const char *sym, char *b, size_t n)
{
    snprintf(b, n, "%s\\%s_1m.csv", data_dir, sym);
}

/* Default: the data folder next to the build folder that holds tsa.exe. */
static void default_data_dir(void)
{
    char exe[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, exe, sizeof exe);
    if (!n || n >= sizeof exe) { strcpy(data_dir, "data"); return; }
    for (int up = 0; up < 2; up++) {
        char *cut = strrchr(exe, '\\');
        if (cut) *cut = 0;
    }
    snprintf(data_dir, sizeof data_dir, "%.240s\\data", exe);
}

/* Yahoo keeps 7 days of minute bars, so each run also fills whatever earlier runs missed. */
static int run_record(void)
{
    Feed *feed = feed_open();
    Chart *ch = calloc(1, sizeof *ch);
    Bar *add = malloc(MAX_BARS * sizeof *add);
    int failed = 0;
    if (!feed || !ch || !add) { printf("could not start\n"); return 1; }
    if (!CreateDirectoryA(data_dir, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
        printf("Cannot create folder: %s\n", data_dir);
        return 1;
    }
    /* Two recorders at once would each write back only their own bars. */
    HANDLE mutex = CreateMutexA(NULL, FALSE, "tsa-recorder");
    if (!mutex || WaitForSingleObject(mutex, 60000) == WAIT_TIMEOUT) {
        printf("Another recorder is still running.\n");
        return 1;
    }
    ch->full = 1;
    for (int i = 0; i < nrows; i++) {
        char path[MAX_PATH], stamp[32], msg[48];
        time_t now = time(NULL);
        struct tm tm;
        int n = 0, total, differs, rc;
        localtime_s(&tm, &now);
        strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M", &tm);
        printf("%s  %-9s ", stamp, rows[i].symbol);
        for (int tries = 0; (rc = feed_chart(feed, rows[i].symbol, "7d", "1m", ch, NULL, NULL)) != 0 &&
                            rc != 404 && tries < 3; tries++) Sleep(5000u << tries);
        if (rc) {
            describe_error(rc, msg, sizeof msg);
            printf("FAILED: %s\n", msg);
            failed = 1;
            continue;
        }
        for (int k = 0; k < ch->n; k++)
            if (ch->t[k] + BAR + SETTLE_SEC <= (long long)now) {
                Bar b = { ch->t[k], ch->o[k], ch->h[k], ch->l[k], ch->c[k], ch->v[k] };
                add[n++] = b;
            }
        data_path(rows[i].symbol, path, sizeof path);
        int added = store_merge(path, add, n, &total, &differs);
        if (added < 0) {
            printf("FAILED: cannot update %s%s\n", path, total < 0 ? " (unreadable or damaged, left as it was)" : "");
            failed = 1;
            continue;
        }
        printf("%6d new, %7d total", added, total);
        if (differs) printf("   note: %d stored closes differ from Yahoo's now (kept as recorded)", differs);
        printf("\n");
    }
    ReleaseMutex(mutex);
    CloseHandle(mutex);
    feed_close(feed);
    free(ch);
    free(add);
    return failed;
}

/* ---- walk-forward backtest ---- */

static int cmp_dbl(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

/* Index of the bar exactly h minutes after bar i, or -1 if it is missing. */
static int bar_at(const Series *s, int i, int h)
{
    long long want = s->t[i] + (long long)h * BAR;
    for (int j = i + 1; j < s->n && j <= i + h; j++) {
        if (s->t[j] == want) return j;
        if (s->t[j] > want) break;
    }
    return -1;
}

/* The baseline: where the middle 95% of recent h-minute moves fell, whatever the volatility now. */
static void fixed_range(const Series *s, int end, int h, double *tmp, double *lo, double *hi)
{
    int c = 0;
    for (int j = end > FIT_BARS_MAX ? end - FIT_BARS_MAX : 0; j < end; j++) {
        int e = bar_at(s, j, h);
        if (e >= 0 && e <= end) tmp[c++] = RET_SCALE * log(s->c[e] / s->c[j]);
    }
    qsort(tmp, c, sizeof *tmp, cmp_dbl);
    *lo = c ? tmp[(int)(0.025 * (c - 1))] : 0;
    *hi = c ? tmp[(int)(0.975 * (c - 1))] : 0;
}

/* Starts s with the bars on disk. Returns 0 if the file is damaged. */
static int load_stored(Series *s, const char *sym)
{
    char path[MAX_PATH];
    Bar *old;
    data_path(sym, path, sizeof path);
    int n = store_load(path, &old);
    s->n = 0;
    for (int i = 0; i < n; i++) series_add(s, old[i].t, old[i].c);
    free(old);
    return n >= 0;
}

static int load_series(Feed *feed, const char *sym, Series *s)
{
    Chart *ch = calloc(1, sizeof *ch);
    if (!ch) return 0;
    if (!load_stored(s, sym)) printf("%s: ignoring its unreadable or damaged bar file\n", sym);
    int rc = feed_chart(feed, sym, "7d", "1m", ch, NULL, NULL);
    if (!rc) for (int i = 0; i < ch->n; i++) series_add(s, ch->t[i], ch->c[i]);
    else { char m[48]; describe_error(rc, m, sizeof m); printf("%s: %s\n", sym, m); }
    free(ch);
    return !rc;
}

static void backtest(const Series *s, const char *sym)
{
    enum { NH = 4, REFIT = 240 };
    static const int H[NH] = { 1, 5, 11, 26 };
    struct { int n, in80, in95, hit, dir; double ae, ae0, se, se0, is, is0; } m[NH] = {0};
    double qlo[NH], qhi[NH], *tmp = malloc(sizeof(double) * FIT_BARS_MAX);
    int start = s->n / 2 < FIT_BARS_MAX ? s->n / 2 : FIT_BARS_MAX, last_refit = -REFIT;
    Params p = {0};
    State st = {0};
    if (!tmp || start < FIT_BARS_MIN) { printf("%s: not enough history\n", sym); free(tmp); return; }

    for (int i = start; i < s->n; i++) {
        /* At time i only bars 0..i are known. */
        if (i - last_refit >= REFIT) {
            if (!fit_recent(s, i + 1, &p, &st)) { printf("%s: fit failed\n", sym); break; }
            last_refit = i;
            for (int k = 0; k < NH; k++) fixed_range(s, i, H[k], tmp, &qlo[k], &qhi[k]);
        } else model_update(&p, &st, s->r[i], s->gap[i]);

        for (int k = 0; k < NH; k++) {
            int e = bar_at(s, i, H[k]);
            if (e < 0) continue;
            Forecast f;
            model_forecast(&p, &st, 1.0, H[k], &f);
            double y = RET_SCALE * log(s->c[e] / s->c[i]);
            double lo = RET_SCALE * log(f.lo95), hi = RET_SCALE * log(f.hi95);
            m[k].n++;
            m[k].in95 += y >= lo && y <= hi;
            m[k].in80 += y >= RET_SCALE * log(f.lo80) && y <= RET_SCALE * log(f.hi80);
            m[k].ae += fabs(y - f.mean);
            m[k].ae0 += fabs(y);
            m[k].se += (y - f.mean) * (y - f.mean);
            m[k].se0 += y * y;
            m[k].is += interval_score(y, lo, hi);
            m[k].is0 += interval_score(y, qlo[k], qhi[k]);
            if (y != 0) { m[k].dir++; m[k].hit += (y > 0) == (f.mean > 0); }
        }
    }
    printf("\n%s  %d bars, tested on the last %d. phi=%.3f alpha=%.3f beta=%.3f nu=%.2f\n", sym, s->n,
           s->n - start, p.phi, p.alpha, p.beta, p.nu);
    printf("%5s %6s %10s %10s %9s %7s %7s %12s %12s\n", "ahead", "n", "MAE model", "MAE naive",
           "RMSE chg", "in 80%", "in 95%", "range skill", "direction");
    for (int k = 0; k < NH; k++) {
        double n = m[k].n;
        if (!n) continue;
        printf("%4dm %6d %7.3f bp %7.3f bp %+8.2f%% %6.1f%% %6.1f%% %+11.1f%% %5.1f%% +/-%.1f\n", H[k],
               m[k].n, m[k].ae / n, m[k].ae0 / n, 100 * (sqrt(m[k].se / m[k].se0) - 1),
               100 * m[k].in80 / n, 100 * m[k].in95 / n, 100 * (1 - m[k].is / m[k].is0),
               100.0 * m[k].hit / m[k].dir, 196 * sqrt(0.25 / m[k].dir * H[k]));
    }
    free(tmp);
}

static int run_backtest(void)
{
    Feed *feed = feed_open();
    Series *s = malloc(sizeof *s);
    int ok = feed && s;
    for (int i = 0; ok && i < nrows; i++)
        if (load_series(feed, rows[i].symbol, s)) backtest(s, rows[i].symbol);
    printf("\nnaive = price stays where it is. RMSE chg: negative is better than naive.\n"
           "range skill: 95%% interval score versus fixed-width ranges; positive is better.\n"
           "direction: hit rate with an approximate 95%% margin; 50%% is a coin flip.\n");
    feed_close(feed);
    free(s);
    return !ok;
}

/* ---- forecast log and track record ---- */

static void log_path(const char *sym, char *b, size_t n)
{
    snprintf(b, n, "%s\\%s_forecasts.csv", data_dir, sym);
}

static double close_at(const void *ctx, long long t)
{
    const Series *s = ctx;
    int lo = 0, hi = s->n - 1;
    for (t -= BAR; lo <= hi;) {            /* a bar that opens at t - 60 closes at t */
        int m = (lo + hi) / 2;
        if (s->t[m] == t) return s->c[m];
        if (s->t[m] < t) lo = m + 1; else hi = m - 1;
    }
    return 0;
}

static int make_card(const Series *s, const char *sym, Card *card)
{
    char path[MAX_PATH];
    Entry *e;
    log_path(sym, path, sizeof path);
    int n = log_load(path, &e, &card->bad);
    if (n < 0) return 0;
    score_card(e, n, close_at, s, s->n ? s->t[s->n - 1] + BAR : 0, card);
    free(e);
    return 1;
}

/* Makes one set of forecasts per symbol, writes them down and exits. */
static int run_log(void)
{
    Feed *feed = feed_open();
    Series *s = malloc(sizeof *s);
    double *tmp = malloc(sizeof(double) * FIT_BARS_MAX);
    int failed = 0;
    if (!feed || !s || !tmp) { printf("could not start\n"); return 1; }
    if (!CreateDirectoryA(data_dir, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
        printf("Cannot create folder: %s\n", data_dir);
        return 1;
    }
    HANDLE mutex = CreateMutexA(NULL, FALSE, "tsa-logger");
    if (!mutex || WaitForSingleObject(mutex, 60000) == WAIT_TIMEOUT) {
        printf("Another logger is still running.\n");
        return 1;
    }
    for (int i = 0; i < nrows; i++) {
        const char *sym = rows[i].symbol;
        char path[MAX_PATH], stamp[32];
        Entry e[NKIND] = {0};
        Params p;
        State st;
        time_t now = time(NULL);
        struct tm tm;
        localtime_s(&tm, &now);
        strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M", &tm);
        printf("%s  %-9s ", stamp, sym);
        if (!load_series(feed, sym, s)) { failed = 1; continue; }
        if (s->n < FIT_BARS_MIN || !fit_recent(s, s->n, &p, &st)) {
            printf("FAILED: not enough history to fit\n");
            failed = 1;
            continue;
        }
        int last = s->n - 1;
        now = time(NULL);                  /* after the work, so "made" is never too early */
        long long data_to = s->t[last] + BAR, target = (long long)now / BAR * BAR + BAR;
        if ((target - data_to) / BAR > MAX_STEPS) { printf("market closed, nothing to log\n"); continue; }
        for (int k = 0; k < NKIND; k++) {
            Forecast f;
            double lo, hi;
            e[k].made = now;
            e[k].data_to = data_to;
            e[k].target = target + KIND_MIN[k] * BAR;
            e[k].kind = KIND_MIN[k];
            strcpy(e[k].model, MODEL_ID);
            int steps = (int)((e[k].target - data_to) / BAR);
            model_forecast(&p, &st, s->c[last], steps, &f);
            fixed_range(s, last, steps, tmp, &lo, &hi);
            e[k].last = s->c[last];
            e[k].price = f.price;
            e[k].lo80 = f.lo80; e[k].hi80 = f.hi80;
            e[k].lo95 = f.lo95; e[k].hi95 = f.hi95;
            e[k].p_up = f.p_up;
            e[k].fix_lo = s->c[last] * exp(lo / RET_SCALE);
            e[k].fix_hi = s->c[last] * exp(hi / RET_SCALE);
        }
        log_path(sym, path, sizeof path);
        int rc = log_append(path, e, NKIND);
        if (rc < 0) { printf("FAILED: cannot write %s\n", path); failed = 1; }
        else if (!rc) printf("already logged this quarter hour\n");
        else printf("logged %d forecasts, prices up to %lld min ago\n", NKIND, ((long long)now - data_to) / 60);
    }
    ReleaseMutex(mutex);
    CloseHandle(mutex);
    feed_close(feed);
    free(s);
    free(tmp);
    return failed;
}

static const char *kind_name(int k)
{
    static const char *const names[NKIND] = { "this minute", "15 min later", "60 min later" };
    return names[k];
}

static int run_score(void)
{
    Feed *feed = feed_open();
    Series *s = malloc(sizeof *s);
    if (!feed || !s) { printf("could not start\n"); return 1; }
    for (int i = 0; i < nrows; i++) {
        Card c = {0};
        char day[32];
        load_series(feed, rows[i].symbol, s);
        if (!make_card(s, rows[i].symbol, &c)) { printf("%s: cannot read its forecast log\n", rows[i].symbol); continue; }
        printf("\n%s  ", rows[i].symbol);
        if (!c.sets) { printf("no forecasts logged yet\n"); continue; }
        time_t t = (time_t)c.first_made;
        struct tm tm;
        localtime_s(&tm, &t);
        strftime(day, sizeof day, "%Y-%m-%d %H:%M", &tm);
        printf("%d sets logged since %s%s\n", c.sets, day, c.bad ? " (some damaged lines skipped)" : "");
        printf("%-13s %6s %7s %7s %11s %11s %8s %9s  %s\n", "for", "scored", "in 80%", "in 95%", "price err",
               "range skill", "waiting", "no price", "verdict");
        for (int k = 0; k < NKIND; k++) {
            const KindScore *x = &c.k[k];
            printf("%-13s %6d ", kind_name(k), x->n);
            if (x->n) printf("%6.1f%% %6.1f%% %+10.1f%% %+10.1f%%", 100.0 * x->in80 / x->n, 100.0 * x->in95 / x->n,
                             x->err_naive > 0 ? 100 * (x->err / x->err_naive - 1) : 0.0,
                             x->width_fix > 0 ? 100 * (1 - x->width / x->width_fix) : 0.0);
            else printf("%7s %7s %11s %11s", "-", "-", "-", "-");
            printf(" %8d %9d  %s\n", x->pending, x->noprice, verdict_text(x->verdict));
        }
    }
    printf("\nprice err: versus assuming no change; negative is better.\n"
           "range skill: versus fixed-width ranges; positive is better.\n");
    feed_close(feed);
    free(s);
    return 0;
}

/* ---- latency benchmark ---- */

static int run_bench(void)
{
    enum { REQ = 20, N = 1000000 };
    Feed *feed = feed_open();
    Series *s = malloc(sizeof *s);
    Chart *ch = calloc(1, sizeof *ch);
    double net[REQ], parse[REQ], first = 0;
    if (!feed || !s || !ch || !load_series(feed, rows[0].symbol, s)) return 1;
    feed_close(feed);
    feed = feed_open();
    for (int i = 0; i <= REQ; i++) {
        double a, b;
        if (feed_chart(feed, rows[0].symbol, "1d", "1m", ch, &a, &b)) { printf("feed error\n"); return 1; }
        if (i) { net[i - 1] = a; parse[i - 1] = b; } else first = a;
        Sleep(250);
    }
    qsort(net, REQ, sizeof *net, cmp_dbl);
    qsort(parse, REQ, sizeof *parse, cmp_dbl);

    Params p;
    State st;
    Forecast f;
    double t0 = now_ms(), sink = 0;
    if (!fit_recent(s, s->n, &p, &st)) { printf("fit failed\n"); return 1; }
    double fit = now_ms() - t0;
    t0 = now_ms();
    for (int i = 0; i < N; i++) {
        int k = i % s->n;
        model_update(&p, &st, s->r[k], s->gap[k]);
        model_forecast(&p, &st, s->c[k], 1, &f);
        sink += f.lo95;
    }
    double upd = (now_ms() - t0) * 1e6 / N;
    printf("%s, %d bars\n", rows[0].symbol, s->n);
    printf("  first request (new connection)  %8.1f ms\n", first);
    printf("  request, connection reused      %8.1f ms median, %.1f ms worst of %d\n", net[REQ / 2], net[REQ - 1], REQ);
    printf("  parse one day of minute bars    %8.3f ms median\n", parse[REQ / 2]);
    printf("  update model + forecast         %8.0f ns average\n", upd);
    printf("  full refit (background)         %8.1f ms\n", fit);
    printf("  quote age at source             %8lld s\n", (long long)time(NULL) - ch->price_time);
    if (sink == 0) printf(" ");
    feed_close(feed); free(s); free(ch);
    return 0;
}

/* ---- dashboard ---- */

static int valid_symbol(const char *s)
{
    size_t n = strlen(s);
    return n && n <= 20 &&
           strspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.=^-") == n;
}

static void set_symbol(int i, const char *s)
{
    memset(&rows[i], 0, sizeof rows[i]);
    memset(&cards[i], 0, sizeof cards[i]);
    for (size_t k = 0; s[k]; k++)
        rows[i].symbol[k] = (char)(s[k] >= 'a' && s[k] <= 'z' ? s[k] - 32 : s[k]);
    slot[i] = SLOT_ON;
}

static const char *api_add(const char *sym)
{
    const char *err = NULL;
    int to = -1;
    if (!valid_symbol(sym)) return "That is not a valid ticker.";
    AcquireSRWLockExclusive(&lock);
    for (int i = 0; i < nrows; i++) {
        if (slot[i] == SLOT_ON && !_stricmp(rows[i].symbol, sym)) goto done;
        if (slot[i] == SLOT_FREE && to < 0) to = i;
    }
    if (to < 0 && nrows < MAX_SYMS) to = nrows++;
    if (to < 0) { err = "The list is full. Remove a ticker first."; goto done; }
    if (threads[to]) CloseHandle(threads[to]);
    set_symbol(to, sym);
    start_worker(to);
done:
    ReleaseSRWLockExclusive(&lock);
    return err;
}

static void api_remove(const char *sym)
{
    AcquireSRWLockExclusive(&lock);
    for (int i = 0; i < nrows; i++)
        if (!_stricmp(rows[i].symbol, sym))
            InterlockedCompareExchange(&slot[i], SLOT_REMOVING, SLOT_ON);
    ReleaseSRWLockExclusive(&lock);
}

typedef struct { char *b; size_t n, cap; } Out;

static void put(Out *o, const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    int k = vsnprintf(o->b + o->n, o->cap - o->n, fmt, a);
    va_end(a);
    if (k > 0) o->n = o->n + k < o->cap ? o->n + k : o->cap - 1;
}

static void put_str(Out *o, const char *key, const char *s)
{
    put(o, "\"%s\":\"", key);
    for (; *s; s++) put(o, *s == '"' || *s == '\\' ? "\\%c" : "%c", *s);
    put(o, "\",");
}

static void put_fc(Out *o, const Forecast *f)
{
    put(o, "[%.9g,%.9g,%.9g,%.9g,%.9g,%.4f]", f->price, f->lo80, f->hi80, f->lo95, f->hi95, f->p_up);
}

static void put_card(Out *o, const Card *c)
{
    put(o, ",\"card\":{\"first\":%lld,\"last\":%lld,\"sets\":%d,\"bad\":%d,\"kinds\":[", c->first_made, c->last_made,
        c->sets, c->bad);
    for (int k = 0; k < NKIND; k++) {
        const KindScore *x = &c->k[k];
        put(o, "%s{\"min\":%d,\"n\":%d,\"in80\":%d,\"in95\":%d,\"pending\":%d,\"noprice\":%d,\"verdict\":%d,"
               "\"err\":%.4f,\"skill\":%.4f}", k ? "," : "", KIND_MIN[k], x->n, x->in80, x->in95, x->pending,
            x->noprice, x->verdict, x->err_naive > 0 ? x->err / x->err_naive - 1 : 0.0,
            x->width_fix > 0 ? 1 - x->width / x->width_fix : 0.0);
    }
    put(o, "],\"days\":[");
    for (int d = 0; d < c->ndays; d++) {
        put(o, "%s{\"day\":%lld,\"k\":[", d ? "," : "", c->day[d].day);
        for (int k = 0; k < NKIND; k++)
            put(o, "%s[%d,%d,%d]", k ? "," : "", c->day[d].n[k], c->day[d].in80[k], c->day[d].in95[k]);
        put(o, "]}");
    }
    put(o, "]}");
}

static size_t api_state(const char *selected, char *buf, size_t cap)
{
    Out o = { buf, 0, cap };
    int first = 1;
    put(&o, "{\"now\":%lld,\"rows\":[", (long long)time(NULL));
    AcquireSRWLockShared(&lock);
    for (int i = 0; i < nrows; i++) {
        const Row *r = &rows[i];
        if (slot[i] != SLOT_ON) continue;
        put(&o, first ? "{" : ",{");
        first = 0;
        put_str(&o, "symbol", r->symbol);
        put_str(&o, "name", r->name);
        put_str(&o, "status", r->status);
        put(&o, "\"ready\":%d,\"price\":%.9g,\"change\":%.4f,\"time\":%lld,\"net\":%.1f,\"calc\":%.1f,"
                "\"scored\":%d,\"in80\":%d,\"in95\":%d", r->ready, r->price, r->change_pct, r->price_time,
            r->net_ms, r->calc_us, r->scored, r->in80, r->in95);
        if (r->have_fc) {
            put(&o, ",\"target\":%lld,\"fc\":", r->target);
            put_fc(&o, &r->now);
            put(&o, ",\"later\":");
            put_fc(&o, &r->later);
        }
        if (!_stricmp(r->symbol, selected)) {
            put(&o, ",\"hist\":[");
            for (int k = 0; k < r->nh; k++) put(&o, "%s[%lld,%.9g]", k ? "," : "", r->ht[k], r->hc[k]);
            put(&o, "],\"fan\":[");
            for (int k = 0; k < r->nf; k++) { if (k) put(&o, ","); put_fc(&o, &r->fan[k]); }
            put(&o, "]");
            put_card(&o, &cards[i]);
        }
        put(&o, "}");
    }
    ReleaseSRWLockShared(&lock);
    put(&o, "]}");
    return o.n;
}

static int run_ui(int port, int open_browser)
{
    static const UiApi api = { api_state, api_add, api_remove };
    SetConsoleCtrlHandler(on_ctrl, TRUE);
    for (int i = 0; i < nrows; i++) start_worker(i);
    int rc = ui_serve(port, open_browser, &api, &stopping);
    stop_workers();
    return rc;
}

static int usage(void)
{
    printf("tsa [ui|watch|once|record|log|score|backtest|bench] [options] [SYMBOL ...]\n\n"
           "  ui        dashboard in your browser (default)\n"
           "  watch     live table in the terminal\n"
           "  once      print the table once and exit\n"
           "  record    save new minute bars to disk and exit; run it at least every 6 days\n"
           "  log       write down one set of forecasts and exit; at most one per quarter hour\n"
           "  score     check logged forecasts against what happened\n"
           "  backtest  walk-forward test on recorded bars plus the last 7 days\n"
           "  bench     measure latency\n\n"
           "  --every SECONDS   how often to poll (default 5)\n"
           "  --data FOLDER     where recorded bars are kept (default: live\\data)\n"
           "  --out FILE        add messages to FILE instead of the screen\n"
           "  --port NUMBER     dashboard port (default 8710)\n"
           "  --no-open         do not open the browser\n\n"
           "Symbols are Yahoo tickers: AAPL, MSFT, ^GSPC, GC=F. Default: GC=F DX-Y.NYB CL=F\n");
    return 2;
}

static int add_symbol(const char *s)
{
    if (nrows == MAX_SYMS) { printf("At most %d symbols.\n", MAX_SYMS); return 0; }
    if (!valid_symbol(s)) {
        printf("Not a valid symbol: %s\n", s);
        return 0;
    }
    set_symbol(nrows++, s);
    return 1;
}

int main(int argc, char **argv)
{
    const char *cmd = "ui";
    int i = 1, port = 8710, open_browser = 1;
    default_data_dir();
    if (argc > 1 && (!strcmp(argv[1], "ui") || !strcmp(argv[1], "watch") || !strcmp(argv[1], "once") || !strcmp(argv[1], "record") ||
                     !strcmp(argv[1], "log") || !strcmp(argv[1], "score") ||
                     !strcmp(argv[1], "backtest") || !strcmp(argv[1], "bench")))
        cmd = argv[i++];
    for (; i < argc; i++) {
        if (!strcmp(argv[i], "--every") && i + 1 < argc) {
            int sec = atoi(argv[++i]);
            if (sec < 2 || sec > 3600) { printf("--every takes 2 to 3600 seconds.\n"); return 2; }
            poll_ms = sec * 1000;
        } else if (!strcmp(argv[i], "--port") && i + 1 < argc) {
            port = atoi(argv[++i]);
            if (port < 1024 || port > 65535) { printf("--port takes 1024 to 65535.\n"); return 2; }
        } else if (!strcmp(argv[i], "--out") && i + 1 < argc) {
            if (!freopen(argv[++i], "a", stdout)) return 2;
        } else if (!strcmp(argv[i], "--no-open")) {
            open_browser = 0;
        } else if (!strcmp(argv[i], "--data") && i + 1 < argc) {
            if (strlen(argv[++i]) > 220) { printf("--data path is too long.\n"); return 2; }
            strcpy(data_dir, argv[i]);
        } else if (argv[i][0] == '-') return usage();
        else if (!add_symbol(argv[i])) return 2;
    }
    if (!nrows) { add_symbol("GC=F"); add_symbol("DX-Y.NYB"); add_symbol("CL=F"); }
    if (!strcmp(cmd, "ui")) return run_ui(port, open_browser);
    if (!strcmp(cmd, "record")) return run_record();
    if (!strcmp(cmd, "log")) return run_log();
    if (!strcmp(cmd, "score")) return run_score();
    if (!strcmp(cmd, "backtest")) return run_backtest();
    if (!strcmp(cmd, "bench")) return run_bench();
    return run_live(!strcmp(cmd, "once"));
}
