#include "model.h"
#include <math.h>
#include <string.h>

#define PI 3.14159265358979323846
#define NP 6

static double uncond_var(const Params *p)
{
    return p->omega / (1.0 - p->alpha - p->beta);
}

State model_start(const Params *p)
{
    State s = { uncond_var(p), p->mu / (1.0 - p->phi) };
    return s;
}

void model_update(const Params *p, State *s, double r, int gap)
{
    if (gap != 1) {
        /* No one-bar return here: let variance decay towards its long-run level. */
        double lr = uncond_var(p);
        s->h_next = lr + pow(p->alpha + p->beta, gap) * (s->h_next - lr);
        s->r_last = p->mu / (1.0 - p->phi);
        return;
    }
    double e = r - p->mu - p->phi * s->r_last;
    s->h_next = p->omega + p->alpha * e * e + p->beta * s->h_next;
    s->r_last = r;
}

double model_loglik(const Params *p, const double *r, const int *gap, int n, State *end)
{
    State s = model_start(p);
    double nu = p->nu, ll = 0;
    double c = lgamma((nu + 1) / 2) - lgamma(nu / 2) - 0.5 * log(PI * (nu - 2));
    for (int i = 0; i < n; i++) {
        if (gap[i] == 1) {
            double e = r[i] - p->mu - p->phi * s.r_last;
            ll += c - 0.5 * log(s.h_next)
                - 0.5 * (nu + 1) * log(1 + e * e / (s.h_next * (nu - 2)));
        }
        model_update(p, &s, r[i], gap[i]);
    }
    if (end) *end = s;
    return ll;
}

/* ---- maximum likelihood by Nelder-Mead on unconstrained parameters ---- */

typedef struct { const double *r; const int *gap; int n; double sd; } FitData;

static double logistic(double x) { return 1 / (1 + exp(-x)); }

static Params unpack(const double *x, double sd)
{
    Params p = {0};
    double persist = 0.9999 * logistic(x[3]);
    p.mu = x[0] * sd;
    p.phi = 0.99 * tanh(x[1]);
    p.alpha = persist * logistic(x[4]);
    p.beta = persist - p.alpha;
    p.omega = sd * sd * exp(x[2]) * (1 - persist);  /* x[2]: log long-run variance ratio */
    p.nu = 2.1 + exp(x[5]);
    return p;
}

static double cost(const double *x, const FitData *d)
{
    if (fabs(x[2]) > 8 || x[5] > 5.3 || x[5] < -6 || fabs(x[3]) > 14 || fabs(x[4]) > 14)
        return 1e300;
    Params p = unpack(x, d->sd);
    double v = -model_loglik(&p, d->r, d->gap, d->n, 0);
    return isfinite(v) ? v : 1e300;
}

static double nelder_mead(double *x, const FitData *d)
{
    double s[NP + 1][NP], f[NP + 1];
    for (int i = 0; i <= NP; i++) {
        memcpy(s[i], x, sizeof s[i]);
        if (i) s[i][i - 1] += (i <= 2) ? 0.05 : 0.5;
        f[i] = cost(s[i], d);
    }
    for (int it = 0; it < 1500; it++) {
        int lo = 0, hi = 0, nh;
        for (int i = 1; i <= NP; i++) {
            if (f[i] < f[lo]) lo = i;
            if (f[i] > f[hi]) hi = i;
        }
        nh = lo;
        for (int i = 0; i <= NP; i++) if (i != hi && f[i] > f[nh]) nh = i;
        if (f[hi] - f[lo] < 1e-7) break;

        double c[NP] = {0}, a[NP], b[NP];
        for (int i = 0; i <= NP; i++)
            if (i != hi) for (int j = 0; j < NP; j++) c[j] += s[i][j] / NP;
        for (int j = 0; j < NP; j++) a[j] = 2 * c[j] - s[hi][j];
        double fa = cost(a, d);
        if (fa < f[lo]) {
            for (int j = 0; j < NP; j++) b[j] = 3 * c[j] - 2 * s[hi][j];
            double fb = cost(b, d);
            if (fb < fa) { memcpy(s[hi], b, sizeof b); f[hi] = fb; }
            else         { memcpy(s[hi], a, sizeof a); f[hi] = fa; }
        } else if (fa < f[nh]) {
            memcpy(s[hi], a, sizeof a); f[hi] = fa;
        } else {
            const double *w = fa < f[hi] ? a : s[hi];
            double fw = fa < f[hi] ? fa : f[hi];
            for (int j = 0; j < NP; j++) b[j] = 0.5 * (c[j] + w[j]);
            double fb = cost(b, d);
            if (fb < fw) { memcpy(s[hi], b, sizeof b); f[hi] = fb; }
            else for (int i = 0; i <= NP; i++) if (i != lo) {
                for (int j = 0; j < NP; j++) s[i][j] = 0.5 * (s[i][j] + s[lo][j]);
                f[i] = cost(s[i], d);
            }
        }
    }
    int lo = 0;
    for (int i = 1; i <= NP; i++) if (f[i] < f[lo]) lo = i;
    memcpy(x, s[lo], sizeof s[lo]);
    return f[lo];
}

int model_fit(const double *r, const int *gap, int n, Params *out)
{
    double m = 0, v = 0;
    int k = 0;
    for (int i = 0; i < n; i++) if (gap[i] == 1) { m += r[i]; k++; }
    if (k < 100) return 0;
    m /= k;
    for (int i = 0; i < n; i++) if (gap[i] == 1) v += (r[i] - m) * (r[i] - m);
    v /= k;
    if (!(v > 0)) return 0;

    FitData d = { r, gap, n, sqrt(v) };
    /* Two starting points: calm/persistent and reactive volatility. */
    static const double starts[2][2] = { { 4.0, -2.7 }, { 2.0, -1.0 } };
    double best = 1e300, bx[NP] = {0};
    for (int i = 0; i < 2; i++) {
        double x[NP] = { m / d.sd, 0, 0, starts[i][0], starts[i][1], 1.0 };
        double f = nelder_mead(x, &d);
        if (f < best) { best = f; memcpy(bx, x, sizeof bx); }
    }
    for (int i = 0; i < 4; i++) {   /* restart: a stalled simplex is the usual failure */
        double f = nelder_mead(bx, &d), gain = best - f;
        best = f;
        if (gain < 1e-4) break;
    }
    if (best >= 1e299) return 0;
    *out = unpack(bx, d.sd);
    out->loglik = -best;
    out->nobs = k;
    return 1;
}

/* ---- Student t ---- */

static double betacf(double a, double b, double x)
{
    const double tiny = 1e-300;
    double c = 1, d = 1 - (a + b) * x / (a + 1);
    if (fabs(d) < tiny) d = tiny;
    d = 1 / d;
    double h = d;
    for (int m = 1; m <= 300; m++) {
        double aa = m * (b - m) * x / ((a + 2 * m - 1) * (a + 2 * m));
        d = 1 + aa * d; if (fabs(d) < tiny) d = tiny;
        c = 1 + aa / c; if (fabs(c) < tiny) c = tiny;
        d = 1 / d; h *= d * c;
        aa = -(a + m) * (a + b + m) * x / ((a + 2 * m) * (a + 2 * m + 1));
        d = 1 + aa * d; if (fabs(d) < tiny) d = tiny;
        c = 1 + aa / c; if (fabs(c) < tiny) c = tiny;
        d = 1 / d;
        double del = d * c;
        h *= del;
        if (fabs(del - 1) < 1e-14) break;
    }
    return h;
}

static double betainc(double a, double b, double x)
{
    if (x <= 0) return 0;
    if (x >= 1) return 1;
    double bt = exp(lgamma(a + b) - lgamma(a) - lgamma(b) + a * log(x) + b * log(1 - x));
    return x < (a + 1) / (a + b + 2) ? bt * betacf(a, b, x) / a
                                     : 1 - bt * betacf(b, a, 1 - x) / b;
}

double t_cdf(double x, double nu)
{
    double tail = 0.5 * betainc(nu / 2, 0.5, nu / (nu + x * x));
    return x > 0 ? 1 - tail : tail;
}

double t_quantile(double q, double nu)
{
    double lo = -1, hi = 1;
    while (t_cdf(lo, nu) > q) lo *= 2;
    while (t_cdf(hi, nu) < q) hi *= 2;
    for (int i = 0; i < 80 && hi - lo > 1e-12 * (1 + fabs(lo)); i++) {
        double m = 0.5 * (lo + hi);
        if (t_cdf(m, nu) < q) lo = m; else hi = m;
    }
    return 0.5 * (lo + hi);
}

/* Quantiles only change when nu does (i.e. on a refit), so cache them per thread. */
static void unit_quantiles(double nu, double *q80, double *q95)
{
    static _Thread_local double c_nu, c80, c95;
    if (c_nu != nu) {
        double unit = sqrt((nu - 2) / nu);   /* rescale t to unit variance */
        c80 = t_quantile(0.90, nu) * unit;
        c95 = t_quantile(0.975, nu) * unit;
        c_nu = nu;
    }
    *q80 = c80; *q95 = c95;
}

void model_widths(Forecast *f, double last, double z80, double z95)
{
    f->lo80 = last * exp((f->mean - z80 * f->sd) / RET_SCALE);
    f->hi80 = last * exp((f->mean + z80 * f->sd) / RET_SCALE);
    f->lo95 = last * exp((f->mean - z95 * f->sd) / RET_SCALE);
    f->hi95 = last * exp((f->mean + z95 * f->sd) / RET_SCALE);
}

void model_forecast_ex(const Params *p, const State *s, double last, int steps,
                       const double *mult, double extra, Forecast *f)
{
    double mean = 0, r = s->r_last, var = extra;
    double lr = uncond_var(p), k = p->alpha + p->beta;
    double decay = pow(k, steps - 1), w = 0;
    /* Walk back from the last step: shock j echoes through the AR term for the
     * remaining steps-j bars, so its weight is 1 + phi + ... + phi^(steps-j). */
    for (int j = steps; j >= 1; j--) {
        r = p->mu + p->phi * r;
        mean += mult ? sqrt(mult[steps - j]) * r : r;
        w = (mult ? sqrt(mult[j - 1]) : 1) + p->phi * w;
        var += w * w * (lr + decay * (s->h_next - lr));
        decay /= k;
    }
    double q80, q95;
    unit_quantiles(p->nu, &q80, &q95);
    f->mean = mean;
    f->sd = sqrt(var);
    f->price = last * exp(mean / RET_SCALE);
    model_widths(f, last, q80, q95);
    f->p_up = t_cdf(mean / f->sd * sqrt(p->nu / (p->nu - 2)), p->nu);
}

void model_forecast(const Params *p, const State *s, double last, int steps, Forecast *f)
{
    model_forecast_ex(p, s, last, steps, NULL, 0, f);
}
