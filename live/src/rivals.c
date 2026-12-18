#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "events.h"
#include "rivals.h"

#define MAX_AHEAD  240
#define CAL_BARS   5000
#define LEVEL_HOURS 480

const char *const MODEL_IDS[NMODEL] = { "garch-t-1", "garch-emp-1", "garch-day-1", "garch-news-1" };

void profile_build(const long long *t, const double *c, int n, long long until, Profile *o)
{
    double sum[24] = {0}, tot = 0, recent = 0, ring[LEVEL_HOURS];
    int cnt[24] = {0}, m = 0;
    memset(o, 0, sizeof *o);
    for (int i = 1; i < n && t[i] + 3600 <= until; i++) {
        if (t[i] - t[i - 1] != 3600) continue;
        double r = RET_SCALE * log(c[i] / c[i - 1]), v = r * r;
        if (event_in_hour(t[i])) continue;               /* counted separately */
        int h = et_hour(t[i]);
        sum[h] += v;
        cnt[h]++;
        tot += v;
        ring[m++ % LEVEL_HOURS] = v;
    }
    if (m < LEVEL_HOURS || tot <= 0) return;
    double mean = tot / m;
    for (int h = 0; h < 24; h++) {
        /* Pull hours with little data towards the average, and keep quiet hours above zero. */
        double x = (sum[h] + 20 * mean) / (cnt[h] + 20) / mean;
        o->hour[h] = x > 0.1 ? x : 0.1;
    }
    for (int k = 0; k < LEVEL_HOURS; k++) recent += ring[k];
    o->level = recent / LEVEL_HOURS;
    o->ok = 1;
}

void profile_flatten(const Profile *pr, const long long *t, const double *r, int n, double *out)
{
    for (int i = 0; i < n; i++) out[i] = r[i] / sqrt(pr->hour[et_hour(t[i])]);
}

static int cmp(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

void calibrate(const Params *p, const long long *t, const double *c, const double *r, const int *gap, int n,
               int steps, double *z80, double *z95)
{
    double unit = sqrt((p->nu - 2) / p->nu);
    int from = n > CAL_BARS ? n - CAL_BARS : 0, m = 0, e = 0;
    double *z = malloc(CAL_BARS * sizeof *z);
    State s = model_start(p);
    *z80 = t_quantile(0.90, p->nu) * unit;
    *z95 = t_quantile(0.975, p->nu) * unit;
    if (!z) return;
    for (int i = from; i < n; i++) {
        Forecast f;
        model_update(p, &s, r[i], gap[i]);
        long long want = t[i] + 60LL * steps;
        if (e < i) e = i;
        while (e < n && t[e] < want) e++;
        if (e == n) break;
        if (t[e] != want || i - from < 100) continue;    /* let the volatility settle first */
        model_forecast(p, &s, 1, steps, &f);
        z[m++] = fabs(RET_SCALE * log(c[e] / c[i]) - f.mean) / f.sd;
    }
    if (m >= 500) {
        qsort(z, m, sizeof *z, cmp);
        *z80 = z[(int)(0.80 * (m - 1))];
        *z95 = z[(int)(0.95 * (m - 1))];
    }
    free(z);
}

void day_forecast(const Profile *pr, const Params *p, const State *s, double last, long long from, int steps,
                  const char *symbol, Forecast *f)
{
    double mult[MAX_AHEAD];
    if (steps > MAX_AHEAD) steps = MAX_AHEAD;
    for (int j = 0; j < steps; j++) mult[j] = pr->hour[et_hour(from + 60LL * j)];
    double extra = symbol ? pr->level * event_extra(symbol, from, from + 60LL * steps) : 0;
    model_forecast_ex(p, s, last, steps, mult, extra, f);
}
