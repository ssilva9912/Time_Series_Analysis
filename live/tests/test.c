/* Offline tests: no network. Also "test fit FILE" to compare fits with Python's arch. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/events.h"
#include "../src/feed.h"
#include "../src/model.h"
#include "../src/outlook.h"
#include "../src/rivals.h"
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

/* Prints the HAR volatility for the day after the last row of "close high low options" lines (0: none). */
static int har_file(const char *path, int options)
{
    static double c[MAX_BARS], h[MAX_BARS], l[MAX_BARS], v[MAX_BARS], ret[MAX_BARS];
    static int ok[MAX_BARS];
    int n = 0;
    FILE *f = fopen(path, "r");
    if (!f) return 1;
    while (n < MAX_BARS && fscanf(f, "%lf %lf %lf %lf", &c[n], &h[n], &l[n], &v[n]) == 4) n++;
    fclose(f);
    for (int i = 1; i < n; i++) { ret[i] = RET_SCALE * log(c[i] / c[i - 1]); ok[i] = 1; }
    printf("%.10g\n", har_sd(ret, ok, c, h, l, options ? v : NULL, n));
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 4 && !strcmp(argv[1], "har")) return har_file(argv[2], atoi(argv[3]));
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
    score_card(se, 4, "m", fake_price, NULL, 7000, &card);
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
        score_card(many, 1000, "m", fake_price, NULL, 1LL << 40, &card);
        CHECK(card.k[0].in95 == hits[v] && card.k[0].verdict == want[v]);
    }
    CHECK(card.ndays == CARD_DAYS && card.day[0].day > card.day[1].day);

    /* Duel: the rival's narrower range wins when both hold, and other models are left out */
    static Entry pair[1200];
    Duel du[NKIND];
    for (int i = 0; i < 400; i++)
        for (int v = 0; v < 3; v++) {
            Entry y = entry(10000 + i * 900LL, 10060 + i * 900LL, 0);
            strcpy(y.model, v == 0 ? "m" : v == 1 ? "rival" : "other");
            if (v == 1) { y.lo95 = 98.5 + 0.2 * (i % 2); y.hi95 = 101.5; }
            pair[3 * i + v] = y;
        }
    CHECK(duel(pair, 1200, "m", "rival", fake_price, NULL, 1LL << 40, du));
    CHECK(du[0].n == 400 && du[0].in95 == 400 && du[0].gain > 0.2 && du[0].verdict == D_BETTER && du[1].n == 0);
    duel(pair, 1200, "rival", "m", fake_price, NULL, 1LL << 40, du);
    CHECK(du[0].n == 0);                              /* the main model is always written first */
    duel(pair, 60, "m", "rival", fake_price, NULL, 1LL << 40, du);
    CHECK(du[0].n == 20 && du[0].verdict == D_EARLY);
    score_card(pair, 1200, "rival", fake_price, NULL, 1LL << 40, &card);
    CHECK(card.sets == 400 && card.k[0].n == 400);

    /* Surprise: 110 against a range that ends at 102 is five times too far */
    Surprise su;
    find_surprise(se, 4, "m", fake_price, NULL, 0, &su);
    NEAR(su.ratio, 5, 1e-9);
    CHECK(su.target == 5000 && su.price == 110);
    find_surprise(se, 4, "m", fake_price, NULL, 5001, &su);
    CHECK(su.ratio == 0);

    /* New York time, across both clock changes in 2026 */
    CHECK(et_offset(1772953199) == -18000 && et_offset(1772953200) == -14400);
    CHECK(et_offset(1793512799) == -14400 && et_offset(1793512800) == -18000);
    CHECK(et_hour(1767276000) == 9);                   /* 2026-01-01 14:00 UTC */

    /* Events: jobs report on 8 January 2027 at 8:30 in New York, 13:30 UTC */
    const Event *ev = event_next("GC=F", 1798700000);
    CHECK(ev && ev->type == EV_JOBS && ev->t == 1799415000);
    CHECK(event_next("CL=F", 1798700000)->type == EV_OIL);
    CHECK(event_extra("GC=F", 1799415000 - 60, 1799415000) > 0 && event_extra("GC=F", 1799415000, 1799415060) == 0);
    CHECK(event_extra("CL=F", 1799415000 - 60, 1799415000) == 0 && event_extra("AAPL", 1799415000 - 60, 1799415000) == 0);
    CHECK(event_next("GC=F", events_end()) == NULL);

    /* Per-minute weights: a constant 4 doubles the deviation, and extra variance is added once */
    double mult[7] = { 4, 4, 4, 4, 4, 4, 4 };
    Forecast fa, fb;
    model_forecast(&p, &s, 100, 7, &fa);
    model_forecast_ex(&p, &s, 100, 7, mult, 0, &fb);
    NEAR(fb.sd, 2 * fa.sd, 1e-9);
    NEAR(fb.mean, 2 * fa.mean, 1e-9);
    model_forecast_ex(&p, &s, 100, 7, NULL, 50, &fb);
    NEAR(fb.sd * fb.sd, fa.sd * fa.sd + 50, 1e-9);

    /* Profile: one busy hour is found; calibrate: correct ranges need no correction */
    static long long ht[3000], mt[8000];
    static double hc[3000], mc[8000];
    static int mg[8000];
    Profile pr;
    for (int i = 0; i < 3000; i++) {
        ht[i] = 1735689600 + i * 3600LL;
        double step = et_hour(ht[i]) == 10 ? 30 : 10;
        hc[i] = i ? hc[i - 1] * exp((i % 2 ? step : -step) / RET_SCALE) : 100;
    }
    profile_build(ht, hc, 3000, ht[2999], &pr);
    CHECK(pr.ok && pr.hour[10] > 5 && pr.hour[10] < 8 && pr.hour[3] < 1);
    profile_build(ht, hc, 3000, ht[300], &pr);
    CHECK(!pr.ok);
    for (int i = 0; i < 8000; i++) {
        mt[i] = i * 60LL;
        mc[i] = i ? mc[i - 1] * exp(r[i] / RET_SCALE) : 100;
        mg[i] = 1;
    }
    double z80, z95;
    calibrate(&p, mt, mc, r, mg, 8000, 5, &z80, &z95);
    NEAR(z80, 1.28, 0.12);
    NEAR(z95, 1.96, 0.2);

    /* Next-day range: options volatility is rescaled to past moves and averaged in */
    static long long dd[1500];
    static double dc[1500], di[1500];
    Outlook ou;
    for (int i = 0; i < 1500; i++) {
        dd[i] = i;
        dc[i] = i ? dc[i - 1] * exp(20 * r[i] / RET_SCALE) : 100;
        di[i] = 40;
    }
    CHECK(outlook_make(dd, dc, NULL, NULL, 1500, dd, di, 0, 0, &ou) && !ou.used_options && ou.lo95 < ou.lo80 && ou.hi80 < ou.hi95);
    CHECK(outlook_make(dd, dc, NULL, NULL, 1500, dd, di, 1500, 0, &ou) && ou.used_options);
    double rms = 0;
    for (int i = 1; i < 1500; i++) rms += 400 * r[i] * r[i] / 1499;
    NEAR(ou.sd_options, sqrt(rms), 0.01);               /* constant quotes say only "the usual" */
    CHECK(outlook_make(dd, dc, NULL, NULL, 1500, dd, di, 1400, 0, &ou) && !ou.used_options);   /* stale quotes ignored */
    CHECK(!outlook_make(dd, dc, NULL, NULL, 100, dd, di, 100, 0, &ou));

    /* Rivals: highs and lows twice as far out say nothing new once rescaled; missing ones fall back to closes */
    static double dh[1500], dl[1500], dz[1500], d2h[1500], d2l[1500];
    for (int i = 0; i < 1500; i++) {
        double top = i ? fmax(dc[i], dc[i - 1]) : dc[i], low = i ? fmin(dc[i], dc[i - 1]) : dc[i];
        dh[i] = top * 1.004; dl[i] = low / 1.004;
        d2h[i] = low * pow(dh[i] / dl[i], 2); d2l[i] = low;
    }
    Outlook rv;
    CHECK(outlook_make(dd, dc, dh, dl, 1500, dd, di, 1500, DM_BLEND, &rv) && rv.rival == DM_BLEND);
    CHECK(rv.riv[2] < rv.riv[0] && rv.riv[1] < rv.riv[3] && rv.sd_rival > 0.3 * sqrt(rms) && rv.sd_rival < 3 * sqrt(rms));
    double narrow = rv.sd_rival;
    CHECK(outlook_make(dd, dc, d2h, d2l, 1500, dd, di, 1500, DM_BLEND, &rv));
    NEAR(rv.sd_rival / narrow, 1, 1e-6);
    CHECK(outlook_make(dd, dc, dz, dz, 1500, dd, di, 1500, DM_BLEND, &rv) && rv.rival == DM_BLEND);
    CHECK(outlook_make(dd, dc, dh, dl, 1500, dd, di, 1400, DM_HAR_OPTIONS, &rv) && !rv.rival);   /* no fresh quote */

    /* Merging logs: b fills the quarter hours a does not have, in time order */
    Entry ma[3] = { entry(900, 960, 0), entry(900, 1860, 15), entry(3600, 3660, 0) };
    Entry mb[4] = { entry(1000, 1060, 0), entry(1900, 1960, 0), entry(1900, 2860, 15), entry(5400, 5460, 0) };
    Entry *mm = malloc(sizeof ma);
    memcpy(mm, ma, sizeof ma);
    CHECK(log_merge(&mm, 3, mb, 4) == 6);
    CHECK(mm[0].made == 900 && mm[2].made == 1900 && mm[3].kind == 15 && mm[4].made == 3600 && mm[5].made == 5400);
    CHECK(log_merge(&mm, 6, mb, 0) == 6);
    free(mm);

    /* Next-day log. 2027-01-08 is a Friday; New York is 5 hours behind UTC */
    long long fri = 20826, noon = fri * 86400 + 17 * 3600;
    CHECK(daily_base(noon - 60) == fri - 1);             /* Friday morning starts from Thursday */
    CHECK(daily_base(noon) == 0);                        /* too late: the day is half over */
    CHECK(daily_base(noon + 86400) == fri && daily_base(noon + 2 * 86400) == fri);   /* weekend */
    CHECK(daily_base(noon + 3 * 86400 - 60) == fri);     /* Monday morning */
    /* Holidays. Days since 1970: 20811 is Thursday 24 December 2026, 20818 Thursday 31 December */
    long long xmas = 20812 * 86400LL + 15 * 3600;        /* Friday 25 December, 10:00 in New York */
    for (int i = 0; i <= 3; i++) CHECK(daily_base(xmas + i * 86400) == 20811);       /* Friday to Monday */
    CHECK(daily_base(xmas + 4 * 86400) == 20815);
    for (int i = 7; i <= 10; i++) CHECK(daily_base(xmas + i * 86400) == 20818);      /* New Year */
    CHECK(daily_base_ok(20811, xmas + 3 * 86400) && daily_base_ok(20812, xmas + 3 * 86400));
    CHECK(!daily_base_ok(20810, xmas + 3 * 86400) && !daily_base_ok(20815, xmas + 3 * 86400));
    CHECK(!daily_base_ok(20813, xmas + 3 * 86400) && !daily_base_ok(20811, xmas + 3 * 86400 + 2 * 3600));
    const char *dp = "build\\daily_test.csv";
    remove(dp);
    Outlook good = { .ok = 1, .used_options = 1, .day = fri, .last = 100, .lo80 = 98.8, .hi80 = 101.2, .lo95 = 98, .hi95 = 102,
                     .past = { 98, 102, 97, 103 }, .sd = 100, .sd_garch = 150, .usual = 300 };
    CHECK(daily_append(dp, &good, noon) == 0);           /* wrong day for this close */
    CHECK(daily_append(dp, &good, noon + 86400) == 1);
    DailyEntry *de = NULL;
    int nd = daily_load(dp, &de, 0);
    CHECK(nd == 2 && de[0].model == DM_PAST && de[0].hi95 == 103 && de[1].model == DM_OPTIONS && de[1].sd == 100);
    CHECK(daily_load(dp, &de, nd) == 2);                 /* the same day from a second log is skipped */
    long long cd[2] = { fri, fri + 3 };
    double cc[2] = { 100, 97.5 };
    DailyCard dk;
    daily_score(de, nd, cd, cc, 1, &dk);
    CHECK(dk.pending == 2 && dk.days == 0);
    daily_score(de, nd, cd, cc, 2, &dk);
    CHECK(dk.in95[DM_PAST] == 1 && dk.n[DM_OPTIONS] == 1 && dk.in95[DM_OPTIONS] == 0 && dk.pairs == 1 && dk.gain < 0);
    NEAR(dk.worst_fixed, -2.5, 1e-9);
    NEAR(dk.worst_sized, -5, 1e-9);                      /* 300 / 100 is capped at twice the size */
    CHECK(dk.rival == 0);
    free(de);
    remove(dp);
    good.rival = DM_HAR_OPTIONS;
    good.sd_rival = 120;
    good.riv[0] = 98.5; good.riv[1] = 101.5; good.riv[2] = 97.4; good.riv[3] = 102.6;
    CHECK(daily_append(dp, &good, noon + 86400) == 1);
    de = NULL;
    nd = daily_load(dp, &de, 0);
    CHECK(nd == 3 && de[2].model == DM_HAR_OPTIONS && de[2].sd == 120 && de[2].lo95 == 97.4);
    daily_score(de, nd, cd, cc, 2, &dk);
    CHECK(dk.rival == DM_HAR_OPTIONS && dk.rival_n == 1 && dk.in95[DM_HAR_OPTIONS] == 1 && dk.rival_verdict == 0);
    free(de);
    remove(dp);

    puts(fails ? "FAILED" : "all tests passed");
    return fails != 0;
}
