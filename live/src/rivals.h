/* Rival models that are logged next to the main one, so live results can pick the winner.
 *   garch-emp-1   same volatility, but range widths taken from the model's own recent misses
 *   garch-day-1   also knows that some hours of the day are busier than others
 *   garch-news-1  garch-day-1 plus extra width when a scheduled release falls in the window */
#ifndef RIVALS_H
#define RIVALS_H
#include "model.h"

enum { M_MAIN, M_EMP, M_DAY, M_NEWS, NMODEL };
extern const char *const MODEL_IDS[NMODEL];

typedef struct {
    int    ok;
    double hour[24];            /* variance by New York hour, relative to an average hour */
    double level;               /* variance of an average hour over the last month, bps^2 */
} Profile;

/* From hourly closes, using bars that start before `until` only. */
void profile_build(const long long *t, const double *c, int n, long long until, Profile *out);

/* One-minute returns with the time-of-day pattern taken out. */
void profile_flatten(const Profile *pr, const long long *t, const double *r, int n, double *out);

/* How many standard deviations held 80% and 95% of recent outcomes `steps` minutes ahead.
 * c, r and gap are the last n bars; every outcome used is already known at the last one. */
void calibrate(const Params *p, const long long *t, const double *c, const double *r, const int *gap, int n,
               int steps, double *z80, double *z95);

/* Forecast of garch-day-1, or garch-news-1 when symbol is given. from: close time of the last bar. */
void day_forecast(const Profile *pr, const Params *p, const State *s, double last, long long from, int steps,
                  const char *symbol, Forecast *f);
#endif
