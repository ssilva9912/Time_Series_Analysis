/* Scheduled releases that move markets, and New York time. Dates are in events.inc. */
#ifndef EVENTS_H
#define EVENTS_H

enum { EV_JOBS, EV_CPI, EV_FED, EV_OIL, NEVENT };
typedef struct { long long t; int type; } Event;         /* t: unix seconds */

const char *event_name(int type);
int  event_concerns(int type, const char *symbol);

/* First event after t that concerns the symbol, or NULL. */
const Event *event_next(const char *symbol, long long t);

/* Extra variance from events in (from, to], in multiples of an average hour's variance.
 * Only effects measured in research/new_information.py are counted. */
double event_extra(const char *symbol, long long from, long long to);

int event_in_hour(long long hour_start);                 /* jobs, CPI or Fed; for any symbol */
long long events_end(void);                              /* time of the last event listed */

int  et_offset(long long t);                             /* seconds to add to UTC: -14400 or -18000 */
int  et_hour(long long t);
long long et_day(long long t);                           /* days since 1970 on New York's calendar */
#endif
