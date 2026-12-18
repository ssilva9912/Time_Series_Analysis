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
    double sd_garch, sd_options;   /* daily, bps; sd_options is rescaled to match past moves */
} Outlook;

const char *options_index(const char *symbol);   /* NULL if there is none */

/* daily: closes before today. iv: the options index, percent a year, or n = 0.
 * Both are sorted by day. Returns 0 if there is too little history. */
int outlook_make(const long long *day, const double *c, int n,
                 const long long *iv_day, const double *iv, int niv, Outlook *out);

/* Fetches what it needs into ch, which is overwritten. */
int outlook_fetch(Feed *f, Chart *ch, const char *symbol, long long now, Outlook *out);
#endif
