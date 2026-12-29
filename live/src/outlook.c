#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "events.h"
#include "model.h"
#include "outlook.h"
#include "score.h"

#define MIN_DAYS  500
#define JUMP      3500.0        /* a daily move above 35% is a bad print or a roll, not a return */
#define STALE     5             /* days an options quote may be carried forward */

const char *options_index(const char *s)
{
    return !strcmp(s, "GC=F") ? "^GVZ" : !strcmp(s, "CL=F") ? "^OVX" : NULL;
}

int daily_rival(const char *s)
{
    return !strcmp(s, "CL=F") ? DM_HAR_OPTIONS : !strcmp(s, "DX-Y.NYB") ? DM_BLEND : 0;
}

static int cmp_dbl(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

#define HAR_K 5
double har_sd(const double *r, const int *gap, const double *c, const double *hi, const double *lo,
              const double *iv, int n)
{
    double *lx = malloc(3 * (n + 1) * sizeof *lx), *y2 = lx + n + 1, *lv = y2 + n + 1;
    double A[HAR_K][HAR_K + 1] = {0}, b[HAR_K], sd = 0;
    int m = 0, k = iv ? 5 : 4, last = 0;
    if (!lx) return 0;
    for (int i = 1; i < n; i++) {
        if (gap[i] != 1 || (iv && !(iv[i] > 0))) continue;
        /* The day's range including any jump from the last close. Bad highs and lows fall back to the closes. */
        double h = fmax(fmax(c[i], c[i - 1]), hi[i]), l = fmin(c[i], c[i - 1]);
        if (lo[i] > 0) l = fmin(l, lo[i]);
        lx[m] = RET_SCALE * log(h / l);
        y2[m] = r[i] * r[i];
        lv[m++] = iv ? 2 * log(iv[i]) : 0;
        last = i;
    }
    if (m < MIN_DAYS || last != n - 1) goto out;
    double *tmp = malloc(m * sizeof *tmp);
    if (!tmp) goto out;
    memcpy(tmp, lx, m * sizeof *tmp);
    qsort(tmp, m, sizeof *tmp, cmp_dbl);
    double floor_ = 0.1 * (m % 2 ? tmp[m / 2] : (tmp[m / 2 - 1] + tmp[m / 2]) / 2);
    free(tmp);
    if (floor_ <= 0) goto out;
    for (int i = 0; i < m; i++) lx[i] = 2 * log(fmax(lx[i], floor_)) - log(4 * log(2.0));   /* Parkinson */

    /* Least squares by the normal equations; then the same rows again to match the size of past returns */
    double mean_y = 0, mean_p = 0;
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 21; i < m; i++) {
            double x[HAR_K] = { 1, lx[i], 0, 0, lv[i] }, p = 0;
            for (int j = 0; j < 22; j++) {
                if (j < 5) x[2] += lx[i - j] / 5;
                x[3] += lx[i - j] / 22;
            }
            if (pass) for (int j = 0; j < k; j++) p += x[j] * b[j];
            if (i == m - 1) { if (pass) sd = sqrt(exp(p) * mean_y / mean_p); }
            else if (pass) { mean_y += y2[i + 1]; mean_p += exp(p); }
            else for (int u = 0; u < k; u++) {
                for (int v = 0; v < k; v++) A[u][v] += x[u] * x[v];
                A[u][k] += x[u] * lx[i + 1];
            }
        }
        if (pass) break;
        for (int u = 0; u < k; u++) {
            int best = u;
            for (int v = u + 1; v < k; v++) if (fabs(A[v][u]) > fabs(A[best][u])) best = v;
            if (fabs(A[best][u]) < 1e-9) goto out;
            for (int w = 0; w <= k; w++) { double t = A[u][w]; A[u][w] = A[best][w]; A[best][w] = t; }
            for (int v = 0; v < k; v++) {
                if (v == u) continue;
                double q = A[v][u] / A[u][u];
                for (int w = u; w <= k; w++) A[v][w] -= q * A[u][w];
            }
        }
        for (int u = 0; u < k; u++) b[u] = A[u][k] / A[u][u];
    }
    if (!isfinite(sd)) sd = 0;
out:
    free(lx);
    return sd;
}

int outlook_make(const long long *day, const double *c, const double *hi, const double *lo, int n,
                 const long long *iv_day, const double *iv, int niv, int rival, Outlook *o)
{
    double *r = malloc((n + 1) * sizeof *r), *q = calloc(n + 1, sizeof *q);
    int *gap = malloc((n + 1) * sizeof *gap);
    Params p;
    State st;
    memset(o, 0, sizeof *o);
    if (!r || !q || !gap || n < MIN_DAYS) goto out;
    for (int i = 0; i < n; i++) {
        r[i] = i ? RET_SCALE * log(c[i] / c[i - 1]) : 0;
        gap[i] = i && fabs(r[i]) < JUMP ? 1 : 2;         /* weekends count as one step, as in the research */
    }
    if (!model_fit(r, gap, n, &p)) goto out;
    model_loglik(&p, r, gap, n, &st);
    Forecast f;
    model_forecast(&p, &st, c[n - 1], 1, &f);
    o->sd_garch = f.sd;
    o->past[0] = f.lo80; o->past[1] = f.hi80; o->past[2] = f.lo95; o->past[3] = f.hi95;
    double all = 0;
    int cnt = 0;
    for (int i = 1; i < n; i++) if (gap[i] == 1) { all += r[i] * r[i]; cnt++; }
    o->usual = sqrt(all / cnt);

    /* Implied volatility runs above what follows on average, so rescale it by the past ratio. */
    double yy = 0, vv = 0, now = 0;
    int m = 0, k = -1;
    for (int i = 0; i < n; i++) {
        while (k + 1 < niv && iv_day[k + 1] <= day[i]) k++;
        double v = k >= 0 && day[i] - iv_day[k] <= STALE ? 100 * iv[k] / sqrt(252) : 0;
        q[i] = v;
        if (i == n - 1) now = v;
        else if (v > 0 && gap[i + 1] == 1) { yy += r[i + 1] * r[i + 1]; vv += v * v; m++; }
    }
    if (m >= MIN_DAYS && now > 0) {
        o->sd_options = now * sqrt(yy / vv);
        o->used_options = 1;
        f.sd = sqrt((f.sd * f.sd + o->sd_options * o->sd_options) / 2);
    }
    double unit = sqrt((p.nu - 2) / p.nu);
    model_widths(&f, c[n - 1], t_quantile(0.90, p.nu) * unit, t_quantile(0.975, p.nu) * unit);
    o->lo80 = f.lo80; o->hi80 = f.hi80;
    o->lo95 = f.lo95; o->hi95 = f.hi95;
    o->sd = f.sd;
    o->last = c[n - 1];
    o->day = day[n - 1];
    o->ok = 1;

    double har = rival && hi && lo ? har_sd(r, gap, c, hi, lo, rival == DM_HAR_OPTIONS ? q : NULL, n) : 0;
    if (har > 0) {
        f.sd = o->sd_rival = rival == DM_BLEND ? sqrt((f.sd * f.sd + har * har) / 2) : har;
        model_widths(&f, c[n - 1], t_quantile(0.90, p.nu) * unit, t_quantile(0.975, p.nu) * unit);
        o->rival = rival;
        o->riv[0] = f.lo80; o->riv[1] = f.hi80; o->riv[2] = f.lo95; o->riv[3] = f.hi95;
    }
out:
    free(q);
    free(r);
    free(gap);
    return o->ok;
}

/* Daily bars are stamped with the start of their New York day. Today's is still forming. */
static int completed(const Chart *ch, long long today, long long *day, double *c, double *hi, double *lo)
{
    int n = 0;
    for (int i = 0; i < ch->n; i++) {
        long long d = et_day(ch->t[i]);
        if (d >= today || (n && d <= day[n - 1])) continue;
        day[n] = d;
        if (hi) { hi[n] = ch->h[i]; lo[n] = ch->l[i]; }
        c[n++] = ch->c[i];
    }
    return n;
}

int outlook_fetch(Feed *f, Chart *ch, const char *symbol, long long now, Outlook *out,
                  const DailyEntry *e, int ne, DailyCard *card)
{
    const char *ix = options_index(symbol);
    long long *day = malloc(2 * MAX_BARS * sizeof *day);
    double *c = malloc(4 * MAX_BARS * sizeof *c), *hi = c + 2 * MAX_BARS, *lo = c + 3 * MAX_BARS;
    int n = 0, niv = 0, full = ch->full;
    memset(out, 0, sizeof *out);
    ch->full = 1;
    if (day && c && !feed_chart(f, symbol, "10y", "1d", ch, NULL, NULL)) {
        n = completed(ch, et_day(now), day, c, hi, lo);
        if (card) daily_score(e, ne, day, c, n, card);
        ch->full = 0;
        if (ix && !feed_chart(f, ix, "10y", "1d", ch, NULL, NULL))
            niv = completed(ch, et_day(now), day + MAX_BARS, c + MAX_BARS, NULL, NULL);
        outlook_make(day, c, hi, lo, n, day + MAX_BARS, c + MAX_BARS, niv, daily_rival(symbol), out);
    }
    ch->full = full;
    free(day);
    free(c);
    return out->ok;
}

/* ---- live record ---- */

const char *const DAILY_IDS[NDAILY] = { "garch-d-1", "options-d-1", "har-options-d-1", "har-blend-d-1" };
#define DAILY_HEADER "made,day,model,last,sd_bps,usual_bps,lo80,hi80,lo95,hi95\n"

static int weekday(long long day) { int w = (int)((day + 4) % 7); return w >= 1 && w <= 5; }

int us_holiday(long long day)
{
    /* Year, month and day of the month (Howard Hinnant's civil_from_days) */
    long long z = day + 719468, era = z / 146097, doe = z - era * 146097;
    long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int doy = (int)(doe - (365 * yoe + yoe / 4 - yoe / 100)), mp = (5 * doy + 2) / 153;
    int d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9, y = (int)(yoe + era * 400) + (m <= 2);
    int w = (int)((day + 4) % 7), mon = w == 1, fri = w == 5;

    /* Fixed dates: a Sunday moves to Monday, and a Saturday to Friday, except New Year's Day */
    if (m == 1 && (d == 1 || (d == 2 && mon))) return 1;
    if (m == 6 && y >= 2022 && (d == 19 || (d == 20 && mon) || (d == 18 && fri))) return 1;
    if (m == 7 && (d == 4 || (d == 5 && mon) || (d == 3 && fri))) return 1;
    if (m == 12 && (d == 25 || (d == 26 && mon) || (d == 24 && fri))) return 1;
    /* Martin Luther King Day, Presidents' Day, Memorial Day, Labor Day, Thanksgiving */
    if (mon && ((m <= 2 && d >= 15 && d <= 21) || (m == 5 && d >= 25) || (m == 9 && d <= 7))) return 1;
    if (m == 11 && w == 4 && d >= 22 && d <= 28) return 1;
    /* Good Friday, two days before Easter (Gregorian computus) */
    if (!fri || m < 3 || m > 4) return 0;
    int a = y % 19, b = y / 100, c = y % 100, h = (19 * a + b - b / 4 - (b - (b + 8) / 25 + 1) / 3 + 15) % 30;
    int l = (32 + 2 * (b % 4) + 2 * (c / 4) - h - c % 4) % 7, k = (a + 11 * h + 22 * l) / 451, e = h + l - 7 * k + 114;
    int easter = (e / 31 - 3) * 31 + e % 31 + 1;         /* counted from 1 March */
    return (m - 3) * 31 + d == easter - 2;
}

long long daily_base(long long now)
{
    long long d = et_day(now);
    if (weekday(d) && et_hour(now) >= 12) return 0;
    do d--; while (!weekday(d) || us_holiday(d));
    return d;
}

int daily_base_ok(long long day, long long now)
{
    long long base = daily_base(now);
    return base && day >= base && day < et_day(now) && weekday(day);
}

int daily_load(const char *path, DailyEntry **e, int n)
{
    char line[256], id[24], end;
    FILE *f = fopen(path, "r");
    if (!f) return n;
    while (fgets(line, sizeof line, f)) {
        DailyEntry x;
        if (sscanf(line, "%lld,%lld,%23[^,],%lf,%lf,%lf,%lf,%lf,%lf,%lf%c", &x.made, &x.day, id, &x.last, &x.sd,
                   &x.usual, &x.lo80, &x.hi80, &x.lo95, &x.hi95, &end) != 11 || end != '\n' || x.last <= 0 ||
            x.sd <= 0 || x.usual <= 0 || x.lo95 <= 0 || x.lo95 > x.hi95 || !daily_base_ok(x.day, x.made)) continue;
        for (x.model = 0; x.model < NDAILY && strcmp(id, DAILY_IDS[x.model]); x.model++) ;
        int seen = x.model == NDAILY;
        for (int i = 0; i < n && !seen; i++) seen = (*e)[i].day == x.day && (*e)[i].model == x.model;
        if (seen) continue;
        DailyEntry *ne = realloc(*e, (n + 1) * sizeof *ne);
        if (!ne) break;
        *e = ne;
        ne[n++] = x;
    }
    fclose(f);
    return n;
}

int daily_append(const char *path, const Outlook *o, long long now)
{
    char buf[1024];
    int len = 0, torn = 0;
    if (!o->ok || !daily_base_ok(o->day, now)) return 0;
    for (int m = 0; m < NDAILY; m++) {
        if (m == DM_OPTIONS ? !o->used_options : m > DM_OPTIONS && m != o->rival) continue;
        const double now4[4] = { o->lo80, o->hi80, o->lo95, o->hi95 };
        const double *p = m == DM_PAST ? o->past : m == DM_OPTIONS ? now4 : o->riv;
        double sd = m == DM_PAST ? o->sd_garch : m == DM_OPTIONS ? o->sd : o->sd_rival;
        len += snprintf(buf + len, sizeof buf - len, "%lld,%lld,%s,%.9g,%.6g,%.6g,%.9g,%.9g,%.9g,%.9g\n", now, o->day,
                        DAILY_IDS[m], o->last, sd, o->usual, p[0], p[1], p[2], p[3]);
    }
    FILE *f = fopen(path, "rb");
    if (f) {
        if (!fseek(f, -1, SEEK_END)) torn = fgetc(f) != '\n';
        fclose(f);
    }
    f = fopen(path, "a");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    int ok = ftell(f) || fputs(DAILY_HEADER, f) >= 0;
    if (torn) ok = ok && fputc('\n', f) != EOF;
    ok = ok && fputs(buf, f) >= 0;
    return fclose(f) || !ok ? -1 : 1;
}

static double daily_loss(double y, const DailyEntry *e)
{
    double lo = 1e4 * log(e->lo95 / e->last), hi = 1e4 * log(e->hi95 / e->last);
    return (hi - lo) + (y < lo ? 40 * (lo - y) : y > hi ? 40 * (y - hi) : 0);
}

void daily_score(const DailyEntry *e, int n, const long long *day, const double *c, int nc, DailyCard *k)
{
    double past = 0, opt = 0, sq_f = 0, sq_s = 0, base = 0, sum = 0, sum2 = 0;
    memset(k, 0, sizeof *k);
    for (int i = 0; i < n; i++) {
        int j = nc;
        while (j > 0 && day[j - 1] > e[i].day) j--;
        if (j == nc) { k->pending++; continue; }
        double p = c[j], y = 1e4 * log(p / e[i].last);
        const DailyEntry *o = NULL, *rv = NULL;
        k->n[e[i].model]++;
        k->in80[e[i].model] += p >= e[i].lo80 && p <= e[i].hi80;
        k->in95[e[i].model] += p >= e[i].lo95 && p <= e[i].hi95;
        for (int m = 0; m < n; m++) {
            if (e[m].day != e[i].day) continue;
            if (e[m].model == DM_OPTIONS) o = &e[m];
            if (e[m].model > DM_OPTIONS) rv = &e[m];
        }
        if (e[i].model != DM_PAST) continue;
        if (o) { k->pairs++; past += daily_loss(y, &e[i]); opt += daily_loss(y, o); }
        if (rv && rv->made == e[i].made) {               /* logged together, so on the same information */
            double b = daily_loss(y, o ? o : &e[i]), d = b - daily_loss(y, rv);
            k->rival = rv->model;
            k->rival_n++;
            base += b; sum += d; sum2 += d * d;
        }
        /* Paper portfolio: one row a day, sized with the best range there is for this market. */
        double sd = o ? o->sd : e[i].sd, size = e[i].usual / sd;
        if (size > SIZE_CAP) size = SIZE_CAP;
        double fixed = 100 * (p / e[i].last - 1), sized = size * fixed;
        k->days++;
        sq_f += fixed * fixed;
        sq_s += sized * sized;
        if (fixed < k->worst_fixed) k->worst_fixed = fixed;
        if (sized < k->worst_sized) k->worst_sized = sized;
    }
    k->gain = past > 0 ? 1 - opt / past : 0;
    if (k->rival_n > 1) {
        int m = k->rival_n;
        double var = (sum2 - sum * sum / m) / (m - 1);
        k->rival_gain = sum / base;
        k->rival_t = var > 0 ? sum / m / sqrt(var / m) : 0;      /* one forecast a day, so no overlap */
        k->rival_verdict = m < 100 ? D_EARLY : k->rival_t > 2.8 ? D_BETTER : k->rival_t < -2.8 ? D_WORSE : D_EVEN;
    }
    if (k->days) { k->big_fixed = sqrt(sq_f / k->days); k->big_sized = sqrt(sq_s / k->days); }
}
