/* Yahoo chart feed over a kept-alive WinHTTP connection. */
#ifndef FEED_H
#define FEED_H
#include <stddef.h>

#define MAX_BARS 20000

typedef struct {
    char   name[64];
    double price, change_pct;
    long long price_time;          /* exchange time of the quote, unix seconds */
    int    n;
    long long t[MAX_BARS];         /* bar open time  */
    double c[MAX_BARS];            /* bar close      */
    int    full;                   /* set before the call to fill the next four too */
    double o[MAX_BARS], h[MAX_BARS], l[MAX_BARS], v[MAX_BARS];
} Chart;

typedef struct Feed Feed;
Feed *feed_open(void);
void  feed_close(Feed *f);

/* Returns 0 on success, an HTTP status, or -1 for a network/parse failure.
 * Only completed, non-missing bars are kept in out. */
int feed_chart(Feed *f, const char *symbol, const char *range, const char *interval,
               Chart *out, double *net_ms, double *parse_ms);

/* Fetches a small public text file. The caller frees *out. Returns 0, an HTTP status, or -1. */
int feed_download(const char *host, const char *path, char **out, size_t *len);

int chart_parse(const char *json, int bar_seconds, Chart *out);
double now_ms(void);
#endif
