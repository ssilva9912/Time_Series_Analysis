#include <math.h>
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

int outlook_fetch(Feed *f, Chart *ch, const char *symbol, long long now, Outlook *out)
{
    const char *ix = options_index(symbol);
    long long *day = malloc(2 * MAX_BARS * sizeof *day);
    double *c = malloc(2 * MAX_BARS * sizeof *c);
    int n = 0, niv = 0;
    memset(out, 0, sizeof *out);
    if (day && c && !feed_chart(f, symbol, "10y", "1d", ch, NULL, NULL)) {
        n = completed(ch, et_day(now), day, c);
        if (ix && !feed_chart(f, ix, "10y", "1d", ch, NULL, NULL))
            niv = completed(ch, et_day(now), day + MAX_BARS, c + MAX_BARS);
        outlook_make(day, c, n, day + MAX_BARS, c + MAX_BARS, niv, out);
    }
    free(day);
    free(c);
    return out->ok;
}
