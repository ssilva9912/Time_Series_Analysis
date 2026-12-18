#include <string.h>
#include "events.h"

/* Days since 1970-01-01 (proleptic Gregorian). */
static long long days(int y, int m, int d)
{
    y -= m <= 2;
    int era = y / 400, yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097LL + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

static long long nth_sunday(int y, int m, int n)
{
    long long d = days(y, m, 1);
    int wd = (int)((d + 4) % 7);                         /* 0 = Sunday */
    return d + (7 - wd) % 7 + 7 * (n - 1);
}

/* Daylight time runs from 2:00 on the second Sunday of March to 2:00 on the first of November. */
int et_offset(long long t)
{
    int y = 1970 + (int)(t / 31556952);
    if (t < days(y, 1, 1) * 86400) y--;
    else if (t >= days(y + 1, 1, 1) * 86400) y++;
    return t >= nth_sunday(y, 3, 2) * 86400 + 7 * 3600 && t < nth_sunday(y, 11, 1) * 86400 + 6 * 3600 ? -14400 : -18000;
}

int et_hour(long long t) { return (int)((t + et_offset(t)) % 86400 / 3600); }
long long et_day(long long t) { return (t + et_offset(t)) / 86400; }

typedef struct { short y; signed char mo, d, h, mi, type; } Row;
static const Row table[] = {
#define EVENT(y, mo, d, h, mi, type) { y, mo, d, h, mi, EV_##type },
#include "events.inc"
#undef EVENT
};
enum { N = sizeof table / sizeof *table };

static const Event *all(void)
{
    /* Built on first use. Threads that race write the same values. */
    static Event e[N];
    static volatile int done;
    if (!done) {
        for (int i = 0; i < N; i++) {
            const Row *r = &table[i];
            long long t = days(r->y, r->mo, r->d) * 86400 + r->h * 3600 + r->mi * 60;
            e[i].type = r->type;
            e[i].t = t - et_offset(t + 18000);           /* releases are never near the clock change */
        }
        done = 1;
    }
    return e;
}

const char *event_name(int type)
{
    static const char *const names[NEVENT] = { "US jobs report", "US inflation report (CPI)", "Fed decision",
                                               "US oil inventories" };
    return names[type];
}

int event_concerns(int type, const char *s)
{
    return type != EV_OIL || !strcmp(s, "CL=F") || !strcmp(s, "BZ=F");
}

const Event *event_next(const char *symbol, long long t)
{
    const Event *e = all(), *best = NULL;
    for (int i = 0; i < N; i++)
        if (e[i].t > t && event_concerns(e[i].type, symbol) && (!best || e[i].t < best->t)) best = &e[i];
    return best;
}

double event_extra(const char *symbol, long long from, long long to)
{
    /* Gold's response to CPI and oil's response to all four were not distinguishable from zero. */
    static const struct { const char *sym; double x[NEVENT]; } effect[] = {
        { "GC=F",     {  9, 0, 12, 0 } },
        { "DX-Y.NYB", { 20, 7, 25, 0 } },
    };
    const Event *e = all();
    double sum = 0;
    for (int k = 0; k < (int)(sizeof effect / sizeof *effect); k++)
        if (!strcmp(symbol, effect[k].sym))
            for (int i = 0; i < N; i++)
                if (e[i].t > from && e[i].t <= to) sum += effect[k].x[e[i].type];
    return sum;
}

int event_in_hour(long long start)
{
    const Event *e = all();
    for (int i = 0; i < N; i++)
        if (e[i].type != EV_OIL && e[i].t >= start && e[i].t < start + 3600) return 1;
    return 0;
}

long long events_end(void)
{
    const Event *e = all();
    long long t = 0;
    for (int i = 0; i < N; i++) if (e[i].t > t) t = e[i].t;
    return t;
}
