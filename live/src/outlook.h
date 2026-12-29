/* The range for the next daily close: GARCH-t on daily returns, averaged with the volatility
 * implied by options prices where that is free and was shown to help (gold and oil). */
#ifndef OUTLOOK_H
#define OUTLOOK_H
#include "feed.h"

typedef struct {
    int    ok, used_options;
    long long day;              /* New York day of the close it starts from, days since 1970 */
    double last;                /* that close */
    double lo80, hi80, lo95, hi95;
    double past[4];             /* the same four from past prices only */
    double sd, usual;           /* bps: expected for the next day, and typical over the history */
    double sd_garch, sd_options;   /* daily, bps; sd_options is rescaled to match past moves */
} Outlook;

const char *options_index(const char *symbol);   /* NULL if there is none */

/* daily: closes before today. iv: the options index, percent a year, or n = 0.
 * Both are sorted by day. Returns 0 if there is too little history. */
int outlook_make(const long long *day, const double *c, int n,
                 const long long *iv_day, const double *iv, int niv, Outlook *out);

/* ---- live record of the next-day range ---- */

enum { DM_PAST, DM_OPTIONS, NDAILY };
extern const char *const DAILY_IDS[NDAILY];
typedef struct {
    long long made, day;        /* day: the close it starts from */
    int    model;
    double last, sd, usual, lo80, hi80, lo95, hi95;
} DailyEntry;

/* Paper positions are sized so that every day carries the usual risk: twice the usual size at most. */
#define SIZE_CAP 2.0
typedef struct {
    int n[NDAILY], in80[NDAILY], in95[NDAILY], pending;
    int pairs;                  /* days both models forecast */
    double gain;                /* how much lower the options model's interval score is, as a fraction */
    int days;                   /* paper portfolio: one unit held every day, against a sized one */
    double worst_fixed, worst_sized, big_fixed, big_sized;  /* percent; big: root mean square day */
} DailyCard;

/* Weekdays when US markets publish no daily price. One-off closures are not included. */
int us_holiday(long long day);
/* The close a forecast made now should start from: the last trading day before today in New York. After
 * noon that day's outcome is nearly known, so 0 is returned and nothing should be logged. */
long long daily_base(long long now);
/* Whether that close may be used. Also true if there turns out to be a price for a holiday since. */
int daily_base_ok(long long day, long long now);
int  daily_load(const char *path, DailyEntry **e, int n);   /* appends to *e; skips days already there */
int  daily_append(const char *path, const Outlook *o, long long now);   /* 1 written, 0 not due, -1 failed */
void daily_score(const DailyEntry *e, int n, const long long *day, const double *c, int nc, DailyCard *card);

/* Fetches what it needs into ch, which is overwritten. Also scores e if card is given. */
int outlook_fetch(Feed *f, Chart *ch, const char *symbol, long long now, Outlook *out,
                  const DailyEntry *e, int n, DailyCard *card);
#endif
