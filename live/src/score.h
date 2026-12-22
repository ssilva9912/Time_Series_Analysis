/* The track record: forecasts written to disk before their outcome exists, scored later.
 * The log is append-only. Scores are always worked out from it, never stored in it. */
#ifndef SCORE_H
#define SCORE_H

#define LOG_SLOT   900      /* at most one set of forecasts per quarter hour */
#define NKIND      3
#define CARD_DAYS  10

/* Minutes after the end of the current minute. */
extern const int KIND_MIN[NKIND];

typedef struct {
    long long made, data_to, target;    /* unix seconds; data_to: newest price known when made */
    int    kind;                        /* one of KIND_MIN */
    char   model[24];
    double last;                        /* price at data_to */
    double price, lo80, hi80, lo95, hi95, p_up;
    double fix_lo, fix_hi;              /* 95% range of the fixed-width baseline */
} Entry;

/* Returns the number of entries, 0 if there is no log yet, -1 if it cannot be read.
 * Damaged lines are skipped and counted in *bad. The caller frees *out. */
int log_load(const char *path, Entry **out, int *bad);

/* Appends one set. Returns 1 if written, 0 if this quarter hour is already logged, -1 on
 * failure. Refuses entries whose target is not in the future of the time they were made. */
int log_append(const char *path, const Entry *e, int n);

/* Adds b's sets to *a in time order, except where *a already has that quarter hour.
 * Returns the new count, or -1 with *a unchanged. */
int log_merge(Entry **a, int na, const Entry *b, int nb);

enum { V_EARLY, V_GOOD, V_NARROW, V_WIDE };

typedef struct {
    int n, in80, in95;
    int pending, noprice;       /* outcome not known yet; no trade in the target minute */
    int verdict;
    double err, err_naive;      /* sums of absolute error, basis points */
    double width, width_fix;    /* sums of 95% interval scores */
    double overlap;
} KindScore;

typedef struct { long long day; int n[NKIND], in80[NKIND], in95[NKIND]; } DayScore;

typedef struct {
    long long first_made, last_made;
    int sets, bad, ndays;
    KindScore k[NKIND];
    DayScore day[CARD_DAYS];    /* newest first */
} Card;

/* price_at gives the close at a time, or 0 if no price was traded in that minute.
 * known_to is the newest time for which prices are known. Only the named model is scored. */
void score_card(const Entry *e, int n, const char *model, double (*price_at)(const void *, long long),
                const void *ctx, long long known_to, Card *card);

/* A rival against the main model, on the forecasts both made at the same moment. */
enum { D_EARLY, D_EVEN, D_BETTER, D_WORSE };
typedef struct {
    int n, in95, verdict;
    double gain;                /* how much lower the rival's interval score is, as a fraction */
    double t;                   /* its t-statistic, allowing for overlapping forecasts */
} Duel;
int duel(const Entry *e, int n, const char *main_model, const char *rival,
         double (*price_at)(const void *, long long), const void *ctx, long long known_to, Duel out[NKIND]);

/* The latest move since `since` that went far outside the 95% range of a logged forecast. */
#define ALERT_RATIO 2.0         /* times the distance from the forecast to the edge of the range */
typedef struct {
    long long from, target;
    int    kind;
    double last, price;         /* price when forecast, and what happened */
    double ratio;               /* 1 = exactly at the edge; 0 = nothing found */
} Surprise;
void find_surprise(const Entry *e, int n, const char *model, double (*price_at)(const void *, long long),
                   const void *ctx, long long since, Surprise *out);

/* Penalises both wide ranges and misses, so neither can be gamed. Lower is better. */
double interval_score(double y, double lo, double hi);
const char *verdict_text(int v);
#endif
