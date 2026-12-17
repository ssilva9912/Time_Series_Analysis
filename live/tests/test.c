/* Offline tests: no network. Also "test fit FILE" to compare fits with Python's arch. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/feed.h"
#include "../src/model.h"
#include "../src/score.h"
#include "../src/store.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
#define NEAR(a, b, e) CHECK(fabs((a) - (b)) < (e))

static double r[60000];
static int gap[60000];

static int fit_file(const char *path)
{
    FILE *f = fopen(path, "r");
    int n = 0;
    Params p;
    if (!f) return 1;
    while (n < 60000 && fscanf(f, "%lf", &r[n]) == 1) gap[n++] = 1;
    fclose(f);
    if (!model_fit(r, gap, n, &p)) return 1;
    printf("%.6g %.6g %.6g %.6g %.6g %.6g %.4f\n", p.mu, p.phi, p.omega, p.alpha, p.beta, p.nu, p.loglik);
    return 0;
}

/* Outcomes for the scoring test: 100 at most times, 110 at t = 5000, no trade at t = 6000 */
static double fake_price(const void *ctx, long long t)
{
    (void)ctx;
    return t == 5000 ? 110 : t == 6000 ? 0 : 100;
}

static Entry entry(long long made, long long target, int kind)
{
    Entry e = { made, made - 60, target, kind, "m", 100, 100, 99, 101, 98, 102, 0.5, 95, 105 };
    return e;
}

static double uniform(void) { return (rand() + 0.5) / (RAND_MAX + 1.0); }

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "fit")) return fit_file(argv[2]);

    /* Student t against published table values */
    NEAR(t_quantile(0.975, 5), 2.570582, 1e-5);
    NEAR(t_quantile(0.90, 10), 1.372184, 1e-5);
    NEAR(t_quantile(0.025, 5), -2.570582, 1e-5);
    NEAR(t_cdf(0, 4), 0.5, 1e-12);

    /* Multi-step moments against the definition, computed the long way */
    Params p = { 0.1, -0.3, 0.5, 0.1, 0.85, 6, 0, 0 };
    State s = { 20, 3 };
    Forecast f;
    double h = 20, x = 3, mean = 0, var = 0;
    for (int j = 1; j <= 7; j++) {
        double w = 0;
        for (int i = 0; i <= 7 - j; i++) w += pow(p.phi, i);
        x = p.mu + p.phi * x;
        mean += x;
        var += w * w * h;
        h = p.omega + 0.95 * h;
    }
    model_forecast(&p, &s, 100, 7, &f);
    NEAR(f.mean, mean, 1e-9);
    NEAR(f.sd, sqrt(var), 1e-9);
    CHECK(f.lo95 < f.lo80 && f.lo80 < f.price && f.price < f.hi80 && f.hi80 < f.hi95);
    model_forecast(&p, &s, 100, 1, &f);
    NEAR(f.sd, sqrt(20), 1e-9);

    /* A gap relaxes variance towards its long-run level, and ignores the jump */
    State g = { 20, 3 };
    model_update(&p, &g, 5000, 1000);
    NEAR(g.h_next, 0.5 / 0.05, 1e-6);

    /* Recover known parameters from a simulated series */
    Params q;
    State z = model_start(&p);
    srand(7);
    for (int i = 0; i < 40000; i++) {
        double e = t_quantile(uniform(), p.nu) * sqrt((p.nu - 2) / p.nu) * sqrt(z.h_next);
        r[i] = p.mu + p.phi * z.r_last + e;
        gap[i] = 1;
        model_update(&p, &z, r[i], 1);
    }
    CHECK(model_fit(r, gap, 40000, &q));
    NEAR(q.phi, p.phi, 0.02);
    NEAR(q.alpha, p.alpha, 0.02);
    NEAR(q.beta, p.beta, 0.03);
    NEAR(q.nu, p.nu, 0.6);
    CHECK(q.loglik >= model_loglik(&p, r, gap, 40000, NULL) - 1e-6);
    CHECK(!model_fit(r, gap, 50, &q));

    /* Parser: drops nulls, the forming bar and the unaligned live quote */
    static Chart c;
    const char *js = "{\"meta\":{\"regularMarketTime\":1797493825,\"regularMarketPrice\":10.5,"
        "\"regularMarketChangePercent\":-1.25,\"shortName\":\"A\\u0026B \\\"Co\\\"\"},"
        "\"timestamp\":[1797493620,1797493680,1797493740,1797493800,1797493825],"
        "\"indicators\":{\"quote\":[{\"open\":[1,1,1,1,1],\"close\":[10.1,null,10.3,10.4,10.5]}]}}";
    CHECK(chart_parse(js, 60, &c) == 0);
    CHECK(c.n == 2 && c.t[1] == 1797493740 && c.c[1] == 10.3);
    CHECK(c.price == 10.5 && c.change_pct == -1.25 && !strcmp(c.name, "A&B \"Co\""));
    CHECK(chart_parse("{\"chart\":{\"result\":null}}", 60, &c) != 0);

    /* Full parse keeps columns aligned across nulls */
    const char *fj = "{\"meta\":{\"regularMarketTime\":1797493825,\"regularMarketPrice\":10.5},"
        "\"timestamp\":[1797493620,1797493680,1797493740],\"indicators\":{\"quote\":[{"
        "\"volume\":[5,null,7],\"open\":[1,null,3],\"high\":[11,null,13],\"low\":[0.5,null,2.5],"
        "\"close\":[10.1,null,10.3]}]}}";
    c.full = 1;
    CHECK(chart_parse(fj, 60, &c) == 0 && c.n == 2);
    CHECK(c.o[1] == 3 && c.h[1] == 13 && c.l[1] == 2.5 && c.v[1] == 7);

    /* Store: append, fill a hole, never alter stored bars, refuse damaged files */
    const char *path = "build\\store_test.csv";
    Bar a[] = { { 60, 1, 2, 0.5, 1.5, 10 }, { 180, 2, 3, 1, 2.123456, 0 } };
    Bar b[] = { { 120, 1, 1, 1, 1.7, 3 }, { 180, 9, 9, 9, 9, 9 }, { 240, 4, 4, 4, 4, 4 } };
    Bar *got;
    int total, differs;
    remove(path);
    CHECK(store_load(path, &got) == 0);
    CHECK(store_merge(path, a, 2, &total, &differs) == 2 && total == 2 && differs == 0);
    CHECK(store_merge(path, b, 3, &total, &differs) == 2 && total == 4 && differs == 1);
    CHECK(store_merge(path, b, 3, &total, &differs) == 0 && total == 4);
    CHECK(store_load(path, &got) == 4);
    CHECK(got[1].t == 120 && got[2].c == 2.123456 && got[3].v == 4);
    free(got);
    FILE *f2 = fopen(path, "a");
    fprintf(f2, "300,5,5,5");                         /* a half-written row */
    fclose(f2);
    CHECK(store_load(path, &got) == -1);
    CHECK(store_merge(path, b, 3, &total, &differs) == -1);
    f2 = fopen(path, "r");
    fseek(f2, -9, SEEK_END);
    char tail[16] = {0};
    CHECK(fread(tail, 1, 9, f2) == 9 && !strcmp(tail, "300,5,5,5"));  /* left untouched */
    fclose(f2);
    remove(path);

    /* Forecast log: one set per quarter hour, survives a torn line, never backdated */
    const char *lp = "build\\log_test.csv";
    Entry *le, one = entry(900, 960, 0), two = entry(1800, 1860, 0), late = entry(2700, 2700, 0);
    int bad;
    remove(lp);
    CHECK(log_load(lp, &le, &bad) == 0);
    CHECK(log_append(lp, &one, 1) == 1);
    one.made = 1700;
    one.target = 1760;
    CHECK(log_append(lp, &one, 1) == 0);
    CHECK(log_append(lp, &late, 1) == -1);              /* target already reached */
    f2 = fopen(lp, "a");
    fprintf(f2, "1790,1700,18");
    fclose(f2);
    CHECK(log_append(lp, &two, 1) == 1);
    CHECK(log_load(lp, &le, &bad) == 2 && bad == 1);
    CHECK(le[0].made == 900 && le[1].made == 1800 && le[1].hi95 == 102 && !strcmp(le[1].model, "m"));
    free(le);
    remove(lp);

    /* Scoring: hit, miss, no trade, not known yet */
    Entry se[4] = { entry(3000, 4000, 0), entry(4000, 5000, 0), entry(5000, 6000, 0), entry(8000, 9000, 0) };
    Card card = {0};
    score_card(se, 4, fake_price, NULL, 7000, &card);
    CHECK(card.sets == 4 && card.k[0].n == 2 && card.k[0].in80 == 1 && card.k[0].in95 == 1);
    CHECK(card.k[0].noprice == 1 && card.k[0].pending == 1 && card.k[0].verdict == V_EARLY);
    NEAR(card.k[0].err_naive, 1e4 * log(1.1), 1e-6);
    CHECK(card.k[0].width > card.k[0].width_fix);      /* the miss costs the narrower range more */

    /* Verdicts: perfect record is too wide, 80% is too narrow, 95% is on target */
    static Entry many[1000];
    static const int hits[3] = { 1000, 800, 950 }, want[3] = { V_WIDE, V_NARROW, V_GOOD };
    for (int v = 0; v < 3; v++) {
        for (int i = 0; i < 1000; i++) {
            many[i] = entry(10000 + i * 900LL, 10060 + i * 900LL, 0);
            if (i >= hits[v]) many[i].lo95 = many[i].lo80 = 100.5;
        }
        score_card(many, 1000, fake_price, NULL, 1LL << 40, &card);
        CHECK(card.k[0].in95 == hits[v] && card.k[0].verdict == want[v]);
    }
    CHECK(card.ndays == CARD_DAYS && card.day[0].day > card.day[1].day);

    puts(fails ? "FAILED" : "all tests passed");
    return fails != 0;
}
