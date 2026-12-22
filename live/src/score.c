#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "score.h"

#define HEADER "made,data_to,target,kind,model,last,forecast,lo80,hi80,lo95,hi95,p_up,fixed_lo95,fixed_hi95\n"
#define MIN_EFFECTIVE 100     /* independent forecasts needed before giving a verdict */

const int KIND_MIN[NKIND] = { 0, 15, 60 };

static int parse(const char *s, Entry *e)
{
    char end;
    return sscanf(s, "%lld,%lld,%lld,%d,%23[^,],%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf%c", &e->made, &e->data_to,
                  &e->target, &e->kind, e->model, &e->last, &e->price, &e->lo80, &e->hi80, &e->lo95, &e->hi95,
                  &e->p_up, &e->fix_lo, &e->fix_hi, &end) == 15 && end == '\n' &&
           e->last > 0 && e->lo95 > 0 && e->lo95 <= e->lo80 && e->lo80 <= e->hi80 && e->hi80 <= e->hi95 &&
           e->target > e->made && e->made >= e->data_to;
}

int log_load(const char *path, Entry **out, int *bad)
{
    char line[512];
    int n = 0, cap = 0;
    Entry *e = NULL;
    *out = NULL;
    *bad = 0;
    FILE *f = fopen(path, "r");
    if (!f) return errno == ENOENT ? 0 : -1;
    while (fgets(line, sizeof line, f)) {
        if (!strcmp(line, HEADER)) continue;
        if (n == cap) {
            cap = cap ? cap * 2 : 4096;
            Entry *ne = realloc(e, cap * sizeof *e);
            if (!ne) { free(e); fclose(f); return -1; }
            e = ne;
        }
        if (parse(line, &e[n])) n++;
        else ++*bad;
    }
    int err = ferror(f);
    fclose(f);
    if (err) { free(e); return -1; }
    *out = e;
    return n;
}

int log_append(const char *path, const Entry *e, int n)
{
    char buf[16384];
    size_t len = 0;
    Entry *old;
    int bad, m = log_load(path, &old, &bad), seen = 0, torn = 0;
    if (m < 0) return -1;
    for (int i = m - 1; i >= 0 && i >= m - 32; i--) seen |= old[i].made / LOG_SLOT == e->made / LOG_SLOT;
    free(old);
    if (seen) return 0;
    for (int i = 0; i < n; i++) {
        const Entry *x = &e[i];
        if (x->target <= x->made || x->made < x->data_to) return -1;
        int k = snprintf(buf + len, sizeof buf - len,
                         "%lld,%lld,%lld,%d,%s,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.4f,%.9g,%.9g\n", x->made, x->data_to,
                         x->target, x->kind, x->model, x->last, x->price, x->lo80, x->hi80, x->lo95, x->hi95,
                         x->p_up, x->fix_lo, x->fix_hi);
        if (k < 0 || len + k >= sizeof buf) return -1;
        len += k;
    }
    /* If a crash cut the last line short, start a new line so only that one is lost. */
    FILE *f = fopen(path, "rb");
    if (f) {
        if (!fseek(f, -1, SEEK_END)) torn = fgetc(f) != '\n';
        fclose(f);
    }
    f = fopen(path, "a");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    int ok = 1;
    if (ftell(f) == 0) ok = fputs(HEADER, f) >= 0;
    if (torn) ok = ok && fputc('\n', f) != EOF;
    ok = ok && fwrite(buf, 1, len, f) == len;
    return fclose(f) || !ok ? -1 : 1;
}

double interval_score(double y, double lo, double hi)
{
    return (hi - lo) + (y < lo ? 40 * (lo - y) : y > hi ? 40 * (y - hi) : 0);
}

static long long local_day(long long t)
{
    time_t tt = (time_t)t;
    struct tm tm;
    localtime_s(&tm, &tt);
    tm.tm_hour = 12;                  /* noon, so clock changes cannot move the day */
    tm.tm_min = tm.tm_sec = 0;
    tm.tm_isdst = -1;
    return (long long)mktime(&tm);
}

static double effective(double n, double overlap)
{
    /* Overlapping forecasts share the same moves, so count them as fewer. */
    return overlap > 0 ? n * (n / overlap) : 0;
}

static int verdict(const KindScore *k)
{
    double eff = effective(k->n, k->overlap);
    if (eff < MIN_EFFECTIVE) return V_EARLY;
    double gap = (double)k->in95 / k->n - 0.95, margin = 1.96 * sqrt(0.95 * 0.05 / eff);
    return gap < -margin ? V_NARROW : gap > margin ? V_WIDE : V_GOOD;
}

const char *verdict_text(int v)
{
    static const char *const t[] = { "too early to judge", "on target", "ranges too narrow", "ranges too wide" };
    return t[v];
}

void score_card(const Entry *e, int n, const char *model, double (*price_at)(const void *, long long),
                const void *ctx, long long known_to, Card *c)
{
    int bad = c->bad;
    long long last = 0;
    memset(c, 0, sizeof *c);
    c->bad = bad;
    for (int i = 0; i < n; i++, e++) {
        int k = 0;
        while (k < NKIND && KIND_MIN[k] != e->kind) k++;
        if (k == NKIND || strcmp(e->model, model)) continue;
        if (!c->first_made) c->first_made = e->made;
        if (e->made != last) { c->sets++; last = e->made; }
        c->last_made = e->made;

        KindScore *s = &c->k[k];
        if (e->target > known_to) { s->pending++; continue; }
        double p = price_at(ctx, e->target);
        if (p <= 0) { s->noprice++; continue; }

        double y = 1e4 * log(p / e->last), ahead = (double)(e->target - e->data_to) / LOG_SLOT;
        int in80 = p >= e->lo80 && p <= e->hi80, in95 = p >= e->lo95 && p <= e->hi95;
        s->n++;
        s->in80 += in80;
        s->in95 += in95;
        s->err += fabs(1e4 * log(p / e->price));
        s->err_naive += fabs(y);
        s->width += interval_score(y, 1e4 * log(e->lo95 / e->last), 1e4 * log(e->hi95 / e->last));
        s->width_fix += interval_score(y, 1e4 * log(e->fix_lo / e->last), 1e4 * log(e->fix_hi / e->last));
        s->overlap += ahead > 1 ? ceil(ahead) : 1;

        long long day = local_day(e->made);
        if (!c->ndays || c->day[0].day != day) {
            memmove(c->day + 1, c->day, (CARD_DAYS - 1) * sizeof *c->day);
            memset(c->day, 0, sizeof *c->day);
            c->day[0].day = day;
            if (c->ndays < CARD_DAYS) c->ndays++;
        }
        c->day[0].n[k]++;
        c->day[0].in80[k] += in80;
        c->day[0].in95[k] += in95;
    }
    for (int k = 0; k < NKIND; k++) c->k[k].verdict = verdict(&c->k[k]);
}

static double score_of(const Entry *e, double p)
{
    return interval_score(1e4 * log(p / e->last), 1e4 * log(e->lo95 / e->last), 1e4 * log(e->hi95 / e->last));
}

int duel(const Entry *e, int n, const char *main_model, const char *rival,
         double (*price_at)(const void *, long long), const void *ctx, long long known_to, Duel out[NKIND])
{
    double *d = malloc((n + 1) * sizeof *d);
    memset(out, 0, NKIND * sizeof *out);
    if (!d) return 0;
    for (int k = 0; k < NKIND; k++) {
        Duel *u = &out[k];
        double sum = 0, base = 0, overlap = 0;
        for (int i = 0; i < n; i++) {
            const Entry *a = &e[i], *b = NULL;
            if (a->kind != KIND_MIN[k] || a->target > known_to || strcmp(a->model, rival)) continue;
            for (int j = i - 1; j >= 0 && e[j].made == a->made && !b; j--)
                if (e[j].kind == a->kind && !strcmp(e[j].model, main_model)) b = &e[j];
            double p = b ? price_at(ctx, a->target) : 0;
            if (p <= 0) continue;
            double sb = score_of(b, p), ahead = (double)(a->target - a->data_to) / LOG_SLOT;
            d[u->n++] = sb - score_of(a, p);
            sum += d[u->n - 1];
            base += sb;
            overlap += ahead > 1 ? ceil(ahead) : 1;
            u->in95 += p >= a->lo95 && p <= a->hi95;
        }
        if (!u->n) continue;
        double m = sum / u->n, var = 0;
        int lags = (int)ceil(overlap / u->n);
        u->gain = base > 0 ? sum / base : 0;
        for (int L = 0; L <= lags && L < u->n; L++) {    /* Newey-West */
            double c = 0;
            for (int i = L; i < u->n; i++) c += (d[i] - m) * (d[i - L] - m);
            var += c * (L ? 2 * (1 - L / (lags + 1.0)) : 1);
        }
        u->t = var > 0 ? sum / sqrt(var) : 0;
        /* 2.8 rather than 2: nine comparisons are watched at once, and one would pass 2 by luck too often. */
        u->verdict = effective(u->n, overlap) < MIN_EFFECTIVE ? D_EARLY : u->t > 2.8 ? D_BETTER : u->t < -2.8 ? D_WORSE : D_EVEN;
    }
    free(d);
    return 1;
}

void find_surprise(const Entry *e, int n, const char *model, double (*price_at)(const void *, long long),
                   const void *ctx, long long since, Surprise *s)
{
    memset(s, 0, sizeof *s);
    for (int i = 0; i < n; i++) {
        if (e[i].target < since || strcmp(e[i].model, model)) continue;
        double p = price_at(ctx, e[i].target);
        if (p <= 0) continue;
        double edge = p > e[i].price ? e[i].hi95 - e[i].price : e[i].price - e[i].lo95;
        double ratio = edge > 0 ? fabs(p - e[i].price) / edge : 0;
        if (ratio < ALERT_RATIO || e[i].target < s->target || (e[i].target == s->target && ratio < s->ratio)) continue;
        Surprise x = { e[i].data_to, e[i].target, e[i].kind, e[i].last, p, ratio };
        *s = x;
    }
}

int log_merge(Entry **a, int na, const Entry *b, int nb)
{
    const Entry *x = *a;
    Entry *m = malloc((na + nb + 1) * sizeof *m);
    int i = 0, j = 0, n = 0;
    if (!m) return -1;
    while (i < na || j < nb) {
        if (j == nb || (i < na && x[i].made / LOG_SLOT <= b[j].made / LOG_SLOT)) {
            long long s = x[i].made / LOG_SLOT;
            while (i < na && x[i].made / LOG_SLOT == s) m[n++] = x[i++];
            while (j < nb && b[j].made / LOG_SLOT == s) j++;
        } else m[n++] = b[j++];
    }
    free(*a);
    *a = m;
    return n;
}
