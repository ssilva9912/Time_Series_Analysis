#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "events.h"
#include "model.h"
#include "outlook.h"

#define MIN_DAYS  500
#define JUMP      3500.0        /* a daily move above 35% is a bad print or a roll, not a return */
#define STALE     5             /* days an options quote may be carried forward */

const char *options_index(const char *s)
{
    return !strcmp(s, "GC=F") ? "^GVZ" : !strcmp(s, "CL=F") ? "^OVX" : NULL;
}

int outlook_make(const long long *day, const double *c, int n,
                 const long long *iv_day, const double *iv, int niv, Outlook *o)
{
    double *r = malloc((n + 1) * sizeof *r);
    int *gap = malloc((n + 1) * sizeof *gap);
    Params p;
    State st;
    memset(o, 0, sizeof *o);
    if (!r || !gap || n < MIN_DAYS) goto out;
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
out:
    free(r);
    free(gap);
    return o->ok;
}

/* Daily bars are stamped with the start of their New York day. Today's is still forming. */
static int completed(const Chart *ch, long long today, long long *day, double *c)
{
    int n = 0;
    for (int i = 0; i < ch->n; i++) {
        long long d = et_day(ch->t[i]);
        if (d >= today || (n && d <= day[n - 1])) continue;
        day[n] = d;
        c[n++] = ch->c[i];
    }
    return n;
}

int outlook_fetch(Feed *f, Chart *ch, const char *symbol, long long now, Outlook *out,
                  const DailyEntry *e, int ne, DailyCard *card)
{
    const char *ix = options_index(symbol);
    long long *day = malloc(2 * MAX_BARS * sizeof *day);
    double *c = malloc(2 * MAX_BARS * sizeof *c);
    int n = 0, niv = 0;
    memset(out, 0, sizeof *out);
    if (day && c && !feed_chart(f, symbol, "10y", "1d", ch, NULL, NULL)) {
        n = completed(ch, et_day(now), day, c);
        if (card) daily_score(e, ne, day, c, n, card);
        if (ix && !feed_chart(f, ix, "10y", "1d", ch, NULL, NULL))
            niv = completed(ch, et_day(now), day + MAX_BARS, c + MAX_BARS);
        outlook_make(day, c, n, day + MAX_BARS, c + MAX_BARS, niv, out);
    }
    free(day);
    free(c);
    return out->ok;
}

/* ---- live record ---- */

const char *const DAILY_IDS[NDAILY] = { "garch-d-1", "options-d-1" };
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
    char buf[512];
    int len = 0, torn = 0;
    if (!o->ok || !daily_base_ok(o->day, now)) return 0;
    for (int m = 0; m <= (o->used_options ? DM_OPTIONS : DM_PAST); m++) {
        const double *p = o->past;
        double lo80 = m ? o->lo80 : p[0], hi80 = m ? o->hi80 : p[1], lo95 = m ? o->lo95 : p[2], hi95 = m ? o->hi95 : p[3];
        len += snprintf(buf + len, sizeof buf - len, "%lld,%lld,%s,%.9g,%.6g,%.6g,%.9g,%.9g,%.9g,%.9g\n", now, o->day,
                        DAILY_IDS[m], o->last, m ? o->sd : o->sd_garch, o->usual, lo80, hi80, lo95, hi95);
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
    double past = 0, opt = 0, sq_f = 0, sq_s = 0;
    memset(k, 0, sizeof *k);
    for (int i = 0; i < n; i++) {
        int j = nc;
        while (j > 0 && day[j - 1] > e[i].day) j--;
        if (j == nc) { k->pending++; continue; }
        double p = c[j], y = 1e4 * log(p / e[i].last);
        const DailyEntry *o = NULL;
        k->n[e[i].model]++;
        k->in80[e[i].model] += p >= e[i].lo80 && p <= e[i].hi80;
        k->in95[e[i].model] += p >= e[i].lo95 && p <= e[i].hi95;
        for (int m = 0; m < n; m++) if (e[m].day == e[i].day && e[m].model == DM_OPTIONS) o = &e[m];
        if (e[i].model != DM_PAST) continue;
        if (o) { k->pairs++; past += daily_loss(y, &e[i]); opt += daily_loss(y, o); }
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
    if (k->days) { k->big_fixed = sqrt(sq_f / k->days); k->big_sized = sqrt(sq_s / k->days); }
}
