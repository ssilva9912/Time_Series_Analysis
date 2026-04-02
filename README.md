# Commodity Price Forecasting with Time Series Models

A data science project applying advanced time series techniques to forecast prices for **Gold**, **USD Index**, and **Oil** using real market data from Yahoo Finance.

---

## Project Overview

This project extends foundational econometrics knowledge (AR, MA, ARIMA, ARCH) into more advanced territory — including VAR and GARCH — with a focus on building practical forecasting skills using live financial data.

---

## Dependencies

```
pandas
numpy
matplotlib
seaborn
scipy
streamlit
statsmodels
plotly
yfinance
arch
```

Install with:
```bash
pip install pandas numpy matplotlib seaborn scipy streamlit statsmodels plotly yfinance arch
```

---

## Running the Notebook

```bash
jupyter notebook "Time_Series_Analysis_1_.ipynb"
```

> **Note:** Cells that call `yfinance` require an internet connection and will pull the latest available market data. Results may differ slightly from the analysis in the notebook depending on when it is run.

---

## File Structure

```
Time_Series_Analysis_1_.ipynb   # Main analysis notebook
README.md                        # This file
```

---

## Data

| Ticker | Description |
|--------|-------------|
| `GC=F` | Gold Futures (daily close) |
| `DX-Y.NYB` | USD Index (daily close) |
| `CL=F` | Crude Oil Futures (daily close) |

- **Source:** Yahoo Finance via `yfinance`
- **Start date:** January 1, 2015
- Negative oil values are dropped (artifact of the 2020 negative price event)

---

## Methodology

### 1. Missing Data — Cubic Spline Interpolation
Missing values are filled using cubic spline interpolation (`order=3`). Four interpolation assumptions are verified programmatically:
- Spline passes through all known data points
- First and second derivatives are continuous at interior knots
- Natural boundary conditions hold at endpoints

### 2. Stationarity — ADF Test
Augmented Dickey-Fuller tests confirm that all three raw series are **non-stationary**. First differencing is applied, after which all series pass the ADF test at the 5% significance level.

### 3. ACF / PACF Analysis
Autocorrelation and partial autocorrelation plots on the differenced series indicate that a **first-order lag** (p=1) is appropriate for modeling.

### 4. VAR(1) — Vector Autoregression
A VAR model is fitted to capture **cross-series dynamics** (e.g., how USD Index movements might influence Gold prices). Lag order is selected via AIC/BIC criteria from a grid search up to 15 lags, with lag 1 chosen.

**Residual diagnostics:**
- **Durbin-Watson:** Values close to 2 for all series — no residual autocorrelation
- **Breusch-Pagan test:** Heteroskedasticity detected in Gold and Oil (but not USD Index)
- **Q-Q plots:** Fat tails in all three residual distributions — normality violated

### 5. GARCH(1,1) — Volatility Modeling
Given the non-normality and observed volatility clustering, a **GARCH(1,1)** model with:
- AR(1) mean equation
- Student's *t*-distributed errors (to handle fat tails)

is fitted to each series. The model captures time-varying conditional variance:

$$\sigma_t^2 = \omega + \alpha_1 \varepsilon_{t-1}^2 + \beta_1 \sigma_{t-1}^2$$

Outputs include parameter estimates, AIC scores, ACF/PACF of squared residuals, backtesting, and a 5-day price forecast with confidence intervals.

---

## Results Summary

| Asset | Model | Key Finding |
|-------|-------|-------------|
| Gold | GARCH(1,1) | High volatility persistence; strong upward trend since 2020 |
| USD Index | GARCH(1,1) | Relatively stable; homoskedastic residuals in VAR |
| Oil | GARCH(1,1) | Highest volatility; significant heteroskedasticity |

- VAR(1) captures cross-asset dynamics but is limited by non-normal, heteroskedastic residuals
- GARCH(1,1) with Student-*t* errors is the preferred model for volatility forecasting given fat tails
