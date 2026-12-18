/* AR(1)-GARCH(1,1) with Student-t errors, the notebook's model, on log returns.
 * Returns are in basis points (1e4 * log return) to keep the optimiser well scaled. */
#ifndef MODEL_H
#define MODEL_H

#define RET_SCALE 1e4

typedef struct {
    double mu, phi;             /* r_t = mu + phi * r_{t-1} + e_t            */
    double omega, alpha, beta;  /* h_t = omega + alpha*e_{t-1}^2 + beta*h_{t-1} */
    double nu;                  /* degrees of freedom, > 2                   */
    double loglik;
    int nobs;
} Params;

/* Everything needed to forecast from the last completed bar. */
typedef struct {
    double h_next;   /* variance of the next one-bar return */
    double r_last;   /* last one-bar return                 */
} State;

typedef struct {
    double mean, sd;        /* cumulative return over the horizon, bps */
    double price;           /* median price                            */
    double lo80, hi80, lo95, hi95;
    double p_up;
} Forecast;

/* A return series with breaks. gap[i] is the number of bar intervals between
 * observation i-1 and i: 1 = contiguous, larger = missing bars or a closed
 * market. Returns with gap != 1 are never used as one-bar returns. */
int    model_fit(const double *r, const int *gap, int n, Params *out);
double model_loglik(const Params *p, const double *r, const int *gap, int n, State *end);
State  model_start(const Params *p);
void   model_update(const Params *p, State *s, double r, int gap);
void   model_forecast(const Params *p, const State *s, double last_price, int steps, Forecast *f);
/* The same, when minute j's variance is scaled by mult[j-1] and extra variance (bps^2) is added. */
void   model_forecast_ex(const Params *p, const State *s, double last_price, int steps,
                         const double *mult, double extra, Forecast *f);
/* Replaces the ranges with mean +/- z80 and z95 standard deviations. */
void   model_widths(Forecast *f, double last_price, double z80, double z95);

double t_cdf(double x, double nu);
double t_quantile(double q, double nu);
#endif
