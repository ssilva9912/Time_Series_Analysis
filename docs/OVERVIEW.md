# Live market forecaster: overview

## Executive summary

**What it is.** A small C program with a browser dashboard that shows live prices for gold, the US dollar index, oil or any Yahoo ticker, with a forecast for the current minute and 15 minutes later. It can also save every minute bar to disk and keep a track record of its own forecasts. It runs the notebook's model, AR(1)-GARCH(1,1) with Student-t errors, on one-minute returns.

**What it is good at: how far the price might move.** In a walk-forward test on about 3,400 minutes per market, the 95% range caught the one-minute price 96.0% of the time for gold, 95.2% for the dollar index and 94.6% for oil. By interval score, the ranges were 8% to 12% better than fixed-width ranges.

**What it cannot do: say which way the price will go.** One-minute direction was right 52.0% to 52.6% of the time. That is just above the margin of error (about 1.8 points), but the price forecast was no more accurate than assuming no change, and the lean disappears at longer horizons. Bouncing between buy and sell prices could explain it. P(up) should not be read as a trading signal.

**Speed.** Processing an update takes about 0.03 ms. A request to Yahoo takes about 20 to 80 ms. Yahoo's quotes for these three markets are about **10 minutes old**, so the data source limits freshness, not the code. The program forecasts across that delay and shows it on screen.

**Next steps.**
1. Use a real-time feed if minute-level freshness matters.
2. Let the recorder and the forecast log build up. Yahoo only serves the last 7 days of minute bars, which is too little to test minute-level ideas well. Rerun the tests once a few weeks are saved.
3. Keep GARCH-t as the main minute model until live results show a rival is better. For the next daily close, options prices already improve it.

## System diagram

```mermaid
flowchart LR
    Y[Yahoo chart feed<br/>about 10 min delayed] -->|HTTPS, one kept-alive<br/>connection per symbol| F
    subgraph W[Worker thread, one per symbol]
        F[Fetch and parse<br/>feed.c] --> S[Minute returns<br/>gaps marked]
        S --> U[Update GARCH state<br/>model.c]
        U --> P[Forecast price, ranges, P up]
        S -.->|at start, then every 30 min| R[Refit by maximum likelihood]
        R -.->|new parameters| U
    end
    P --> T[(Latest rows)]
    T --> D[Browser dashboard<br/>ui.c, ui.html]
    T --> V[Terminal table<br/>main.c]
    P -.->|when the bar arrives| C[Score past forecasts]
    C -.-> T
    Y -->|tsa record, once a day| K[(Minute bars on disk<br/>store.c)]
    K --> B[Backtest and<br/>market tests]
    Y -->|tsa log, every 15 min| L[(Forecast log<br/>score.c)]
    L --> M[Compare rival models<br/>rivals.c]
    M --> D
    O[Options indexes and<br/>daily prices] --> N[Next-day range<br/>outlook.c]
    N --> D
    E[Release calendar<br/>events.c] --> D
    E --> L
    H[GitHub, a few short<br/>runs a day] -->|track-record branch| J[(Public forecast log<br/>and scorecard)]
    J -->|fills gaps| G
    N -->|once a day| L
    L --> G[Score against<br/>what happened]
    K --> G
    G --> D
```

Refits happen after a forecast is published, so the display never waits for one. The dashboard is served on `127.0.0.1`, so only this computer can open it.

## Test results

Measured 17 December 2026. Minute results cover 7 days, so treat them as indicative. Rerun them with `tsa backtest`, `python research/market_tests.py`, `python research/new_information.py`, `python research/next_day_models.py` and `python research/paper_portfolio.py`. The first two include recorded bars, so the numbers will change as data builds up.

| Question | Test | Result |
|---|---|---|
| Does the C model match Python? | Same daily data fitted in `arch` | Yes: AR terms agree to 4 decimals, other parameters closely |
| Can minute direction be predicted? | Out-of-sample R², Diebold-Mariano | No significant gain in any market |
| Does one market lead another? | Lagged cross-returns, robust errors | Not convincing: the strongest of 6 pairs is gold to dollar, t = -2.1 |
| Is changing volatility real? | GARCH-t versus constant volatility, daily | Yes, in all three markets (t = 2.7 to 5.4) |
| Do fat tails matter? | Student-t versus normal errors, daily | Better in all three, significant for the dollar index only |
| Do GJR, EGARCH or HAR-type models help? | Same, daily | No significant gain; GJR and EGARCH were worse for oil |
| Does a time-of-day adjustment help? | Hourly volatility factor, minute data | No significant gain yet, though the busiest hour is 3 to 12 times as volatile as the quietest |
| Do options prices help the next-day range? | Walk-forward since 2012, options quotes a day late | Yes for gold and oil (t = 7.2 and 6.4, in both halves). VIX does not help the dollar index |
| Do scheduled releases matter? | Two years of hourly bars | Yes for gold and the dollar index: a Fed decision or jobs report adds 9 to 25 average hours of variance. CPI is clear for the dollar index only. No clear effect on oil |
| Do advanced methods improve the next-day range? | Walk-forward since 2012: HAR on daily highs and lows, Bayesian stochastic volatility, Bayesian model weights, conformal ranges | HAR with options prices is about 2% better for oil, and averaging HAR with GARCH-t about 1% better for the dollar index. Nothing clearly beats the current model for gold. Bayesian stochastic volatility was worse for gold and oil |
| Are the ranges useful for sizing a position? | Paper test since 2012, same overall risk | They make risk steadier: oil's 60-day volatility stayed within 32% to 51%, against 17% to 68% at a fixed size. They do not clearly improve returns in any market, and gold's and oil's deepest falls were slightly worse |
| Does MCMC change the forecast? | Bayesian GARCH-t versus maximum likelihood | Range width within 2% on full daily history |

## Track record

A backtest can be tuned until it looks good. The forecast log cannot: each forecast is saved before its outcome exists, at most once per quarter hour, and is scored later against recorded prices. The dashboard shows how often prices landed in the 80% and 95% ranges, by day and by how far ahead the forecast was, with a verdict once there is enough evidence.

Every change is built and tested on GitHub, including a check that the C model still matches Python's `arch`.

## Corrections to the notebook's backtest

Fixed on 17 December 2026. The original version had three problems:

- **Wrong day.** It compared the one-day-ahead forecast with the change five rows later. Forecasts 1 and 5 days ahead are now each compared with the right day.
- **No baseline.** The errors did not show whether the model added anything. Against "no change", it adds nothing useful. The dollar index was called "very accurate", but its errors are small because it moves little.
- **Ranges were not checked.** The 95% range catches 93.5% to 95.2% of outcomes.

One difference remains: the notebook models dollar changes, so gold's volatility rises with its price, which probably contributes to its persistence of 1.0000. The C version uses log returns.
