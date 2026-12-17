# Commodity Price Forecasting with Time Series Models

A data science project applying advanced time series techniques to forecast prices for **Gold**, **USD Index**, and **Oil** using real market data from Yahoo Finance API.

---

## Project Overview

This project extends foundational econometrics knowledge (AR, MA, ARIMA, ARCH) into more advanced territory — including VAR and GARCH — with a focus on building practical forecasting skills using live financial data.

---

## Live forecaster

`live/` holds a C program that shows live prices with per-minute forecasts. See the [executive summary and system diagram](docs/OVERVIEW.md) and [how to run it](live/README.md).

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
### 1. Time Series Graph for Each commodity

<img width="1189" height="789" alt="image" src="https://github.com/user-attachments/assets/cc84370f-97d0-440f-ae45-022bf94ccdf1" />


### 2. Missing Data — Cubic Spline Interpolation
Missing values are filled using cubic spline interpolation (`order=3`). Four interpolation assumptions are verified programmatically:
- Spline passes through all known data points
- First and second derivatives are continuous at interior knots
- Natural boundary conditions hold at endpoints

### 2. Stationarity — ADF Test
Augmented Dickey-Fuller tests confirm that all three raw series are **non-stationary**. First differencing is applied, after which all series pass the ADF test at the 5% significance level.

<img width="1534" height="795" alt="image" src="https://github.com/user-attachments/assets/cbcee0bc-573d-4ef1-8765-8b21ba0f8c99" />

<img width="2172" height="1189" alt="image" src="https://github.com/user-attachments/assets/e4bba3eb-063f-419b-83ab-38c0c62d4359" />


### 3. ACF / PACF Analysis
Autocorrelation and partial autocorrelation plots on the differenced series indicate that a **first-order lag** (p=1) is appropriate for modeling.

<img width="1489" height="390" alt="image" src="https://github.com/user-attachments/assets/24b14ba2-fd6c-4dff-8a48-1af7b505ec52" />


### 4. VAR(1) — Vector Autoregression
A VAR model is fitted to capture **cross-series dynamics** (e.g., how USD Index movements might influence Gold prices). Lag order is selected via AIC/BIC criteria from a grid search up to 15 lags, with lag 1 chosen.

<img width="2149" height="967" alt="image" src="https://github.com/user-attachments/assets/7bd32f48-aa7f-4ba6-98f6-3e0cdca2ee9e" />


**Residual diagnostics:**
- **Durbin-Watson:** Values close to 2 for all series — no residual autocorrelation
- **Breusch-Pagan test:** Heteroskedasticity detected in Gold and Oil (but not USD Index)
- **Q-Q plots:** Fat tails in all three residual distributions — normality violated

### 5. GARCH(1,1) — Volatility Modeling

<img width="2049" height="571" alt="image" src="https://github.com/user-attachments/assets/2fb9c146-eaf6-4f1c-a8b1-9e4a63cb35fa" />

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

Gold:
<img width="1009" height="374" alt="image" src="https://github.com/user-attachments/assets/b6623c62-46ad-4c6b-8e0f-b5be6c62c810" />

Five day volatility forecast:

<img width="844" height="374" alt="image" src="https://github.com/user-attachments/assets/3113106d-13e0-4390-8ed6-a7d39b13a7c7" />

last 30 days + 5 day Forecast of gold volatility:


<img width="993" height="374" alt="image" src="https://github.com/user-attachments/assets/ed449de1-86f5-44e5-af86-688a83492a66" />

Us index:

<img width="1000" height="374" alt="image" src="https://github.com/user-attachments/assets/71902415-02a7-4e0a-b584-e3e99a69e7df" />

<img width="840" height="374" alt="image" src="https://github.com/user-attachments/assets/3ff005f9-9c00-4479-bebe-636c00a9f4e2" />

Oil Price Forecast:

<img width="1000" height="374" alt="image" src="https://github.com/user-attachments/assets/8d8d6c24-9609-4df5-9b90-dee3da0e640b" />

<img width="840" height="374" alt="image" src="https://github.com/user-attachments/assets/176ecc0c-6374-446a-a533-e9691fd335b5" />

Volatility of Oil:

<img width="997" height="374" alt="image" src="https://github.com/user-attachments/assets/9ba411b6-87c2-4e74-9cb3-3073fe74d509" />





- VAR(1) captures cross-asset dynamics but is limited by non-normal, heteroskedastic residuals
- GARCH(1,1) with Student-*t* errors is the preferred model for volatility forecasting given fat tails
