# Market Volatility Forecasting: From Notebook to Live System

[![Tests](https://github.com/ssilva9912/Time_Series_Analysis/actions/workflows/test.yml/badge.svg)](https://github.com/ssilva9912/Time_Series_Analysis/actions/workflows/test.yml)

This project forecasts how far **gold**, the **US dollar index** and **oil** prices are likely to move. It began as a research notebook on time series models and grew into a live system in C, with a dashboard that shows price ranges for the current minute and keeps a track record of its own forecasts.

![Dashboard showing the gold price, with forecast ranges widening to the right](docs/images/dashboard.png)

## What it found

- **Volatility can be forecast.** In a walk-forward test on about 3,400 minutes per market, the 95% range caught the one-minute price 94.6% to 96.0% of the time.
- **Direction mostly cannot.** One-minute direction was right about 52% of the time, and the price forecast was no more accurate than assuming no change.
- **Simple held up.** GARCH with Student-t errors clearly beat constant volatility on daily data. GJR-GARCH, EGARCH and a HAR-type model gave no significant gain, and MCMC changed the forecast ranges by 2% or less on the full history.
- **New information helps more than new models.** Adding the volatility implied by options prices clearly improved the next-day range for gold and oil. Fed decisions and jobs reports make gold and the dollar index far more volatile in the hour they come out.
- **Sizing by the range steadies risk, not returns.** In a paper test since 2012, holding less when the range is wide made risk much more even, but did not clearly earn more.
- **Data matters more than code speed.** An update takes about 0.03 ms to compute, but Yahoo's quotes for these markets are about 10 minutes old.

The minute results cover only 7 days, so treat them as indicative. The [overview](docs/OVERVIEW.md) has the executive summary, system diagram and full results.

## What's in the repository

| Path | What it is |
|---|---|
| [`Time_Series_Analysis.ipynb`](Time_Series_Analysis.ipynb) | The original research: stationarity tests, VAR and GARCH on daily prices since 2015 |
| [`live/`](live/README.md) | The live system in C: dashboard, data recorder, forecast log, backtest and tests |
| [`research/market_tests.py`](research/market_tests.py) | Out-of-sample comparisons of volatility models, direction tests and an MCMC check |
| [`research/new_information.py`](research/new_information.py) | Tests of options prices and scheduled releases |
| [`research/next_day_models.py`](research/next_day_models.py) | HAR, Bayesian and conformal methods compared for the next daily close |
| [`research/paper_portfolio.py`](research/paper_portfolio.py) | A paper test of sizing positions by the forecast range |
| [`docs/OVERVIEW.md`](docs/OVERVIEW.md) | Executive summary, system diagram and results |

## Run the live system

You need Windows and the Visual Studio Build Tools with the C++ workload. From the repository root:

```
live\build.bat
live\build\tsa.exe
```

The dashboard opens in your browser. The [usage guide](live/README.md) covers other tickers, the backtest, and how to schedule the recorder and forecast log.

## How the forecasts are checked

- **Walk-forward backtest:** every forecast uses only data available at the time, and is compared with two simple rivals: no change in price, and ranges of a fixed width.
- **Forecast log:** forecasts are written down before their outcome exists, at most once per quarter hour, and scored later. Verdicts wait for about 100 independent forecasts.
- **Model competition:** three rival models forecast at the same moments, and live results show whether any beats the main one.
- **Public record:** GitHub also logs a few sets of forecasts a day. The [live scorecard](https://github.com/ssilva9912/Time_Series_Analysis/tree/track-record) shows the results, and its commit times show when each forecast was made.
- **Automatic tests:** GitHub builds every change and checks that the C model matches Python's `arch` package.

## Run the notebook

```bash
pip install pandas numpy matplotlib seaborn scipy scikit-learn streamlit statsmodels plotly yfinance arch
jupyter notebook Time_Series_Analysis.ipynb
```

It downloads daily prices from January 2015 to 2 July 2025 from Yahoo Finance. Change `END` near the top to use newer data. Yahoo sometimes revises old prices, so results can differ slightly.

---

# The research notebook

The notebook extends foundational econometrics (AR, MA, ARIMA, ARCH) into VAR and GARCH, using real market data.

## Data

| Ticker | Description |
|--------|-------------|
| `GC=F` | Gold Futures (daily close) |
| `DX-Y.NYB` | USD Index (daily close) |
| `CL=F` | Crude Oil Futures (daily close) |

- **Source:** Yahoo Finance via `yfinance`
- **Period:** January 1, 2015 to July 2, 2025
- Negative oil values are dropped (artifact of the 2020 negative price event)

---

## Methodology
### 1. Price history

<img width="1189" height="789" alt="Daily gold, dollar index and oil prices since 2015" src="https://github.com/user-attachments/assets/cc84370f-97d0-440f-ae45-022bf94ccdf1" />


### 2. Missing Data — Cubic Spline Interpolation
Missing values are filled using cubic spline interpolation (`order=3`). Four interpolation assumptions are verified programmatically:
- Spline passes through all known data points
- First and second derivatives are continuous at interior knots
- Natural boundary conditions hold at endpoints

### 3. Stationarity — ADF Test
Augmented Dickey-Fuller tests confirm that all three raw series are **non-stationary**. First differencing is applied, after which all series pass the ADF test at the 5% significance level.

<img width="1534" height="795" alt="image" src="https://github.com/user-attachments/assets/cbcee0bc-573d-4ef1-8765-8b21ba0f8c99" />

<img width="2172" height="1189" alt="image" src="https://github.com/user-attachments/assets/e4bba3eb-063f-419b-83ab-38c0c62d4359" />


### 4. ACF / PACF Analysis
Autocorrelation and partial autocorrelation plots on the differenced series indicate that a **first-order lag** (p=1) is appropriate for modeling.

<img width="1489" height="390" alt="image" src="https://github.com/user-attachments/assets/24b14ba2-fd6c-4dff-8a48-1af7b505ec52" />


### 5. VAR(1) — Vector Autoregression
A VAR model is fitted to capture **cross-series dynamics** (e.g., how USD Index movements might influence Gold prices). Lag order is selected via AIC/BIC criteria from a grid search up to 15 lags, with lag 1 chosen.

<img width="2149" height="967" alt="image" src="https://github.com/user-attachments/assets/7bd32f48-aa7f-4ba6-98f6-3e0cdca2ee9e" />


**Residual diagnostics:**
- **Durbin-Watson:** Values close to 2 for all series — no residual autocorrelation
- **Breusch-Pagan test:** Heteroskedasticity detected in Gold and Oil (but not USD Index)
- **Q-Q plots:** Fat tails in all three residual distributions — normality violated

### 6. GARCH(1,1) — Volatility Modeling

<img width="2049" height="571" alt="image" src="https://github.com/user-attachments/assets/2fb9c146-eaf6-4f1c-a8b1-9e4a63cb35fa" />

Given the non-normality and observed volatility clustering, a **GARCH(1,1)** model with:
- AR(1) mean equation
- Student's *t*-distributed errors (to handle fat tails)

is fitted to each series. The model captures time-varying conditional variance:

$$\sigma_t^2 = \omega + \alpha_1 \varepsilon_{t-1}^2 + \beta_1 \sigma_{t-1}^2$$

Outputs include parameter estimates, AIC scores, ACF/PACF of squared residuals, a backtest, and 5-day price and volatility forecasts.

The walk-forward backtest compares 2,137 forecasts per market with simply assuming no change:

| Asset | Model error, 1 day | No-change error, 1 day | Model error, 5 days | No-change error, 5 days | 95% range caught (1 / 5 days) |
|---|---|---|---|---|---|
| Gold | 12.68 | 12.71 | 28.87 | 29.02 | 93.5% / 93.9% |
| USD Index | 0.315 | 0.315 | 0.699 | 0.696 | 95.0% / 95.2% |
| Oil | 1.142 | 1.144 | 2.554 | 2.563 | 94.2% / 93.8% |

Errors are mean absolute errors in price units. The price forecast adds nothing useful over "no change"; the ranges are the useful part.

---

## Notebook results

| Asset | Model | Key Finding |
|-------|-------|-------------|
| Gold | GARCH(1,1) | High volatility persistence; strong upward trend since 2020 |
| USD Index | GARCH(1,1) | Relatively stable; homoskedastic residuals in VAR |
| Oil | GARCH(1,1) | Highest volatility; significant heteroskedasticity |

**Gold price forecast**
<img width="1009" height="374" alt="Gold price since 2015 with forecast" src="https://github.com/user-attachments/assets/b6623c62-46ad-4c6b-8e0f-b5be6c62c810" />

**Gold, last 5 days and 5-day forecast**

<img width="844" height="374" alt="Gold price, last 5 days and 5-day forecast" src="https://github.com/user-attachments/assets/3113106d-13e0-4390-8ed6-a7d39b13a7c7" />

**Gold volatility, last 30 days and 5-day forecast**


<img width="993" height="374" alt="Gold volatility, last 30 days and 5-day forecast" src="https://github.com/user-attachments/assets/ed449de1-86f5-44e5-af86-688a83492a66" />

**US dollar index**

<img width="1000" height="374" alt="Dollar index since 2015 with forecast" src="https://github.com/user-attachments/assets/71902415-02a7-4e0a-b584-e3e99a69e7df" />

<img width="840" height="374" alt="Dollar index, last 5 days and 5-day forecast" src="https://github.com/user-attachments/assets/3ff005f9-9c00-4479-bebe-636c00a9f4e2" />

**Oil price forecast**

<img width="1000" height="374" alt="Oil price since 2015 with forecast" src="https://github.com/user-attachments/assets/8d8d6c24-9609-4df5-9b90-dee3da0e640b" />

<img width="840" height="374" alt="Oil price, last 5 days and 5-day forecast" src="https://github.com/user-attachments/assets/176ecc0c-6374-446a-a533-e9691fd335b5" />

**Oil volatility**

<img width="997" height="374" alt="Oil volatility, last 30 days and 5-day forecast" src="https://github.com/user-attachments/assets/9ba411b6-87c2-4e74-9cb3-3073fe74d509" />

- VAR(1) captures cross-asset dynamics but is limited by non-normal, heteroskedastic residuals
- GARCH(1,1) with Student-*t* errors is the preferred model for volatility forecasting given fat tails

---

This is a research project, not investment advice.
