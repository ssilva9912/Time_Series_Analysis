"""Which modelling upgrades earn their place? Out-of-sample tests on Yahoo data.

    pip install arch numpy pandas
    python research/market_tests.py
"""
import json
import pathlib
import time
import urllib.request
import warnings

import numpy as np
import pandas as pd
from arch import arch_model
from scipy import stats
from scipy.signal import lfilter
from scipy.special import gammaln
import statsmodels.api as sm
from statsmodels.stats.diagnostic import acorr_ljungbox, het_arch

warnings.filterwarnings("ignore")
DATA = pathlib.Path(__file__).resolve().parents[1] / "live" / "data"   # written by: tsa record
SYMBOLS = {"Gold": "GC=F", "USD Index": "DX-Y.NYB", "Oil": "CL=F"}


def closes(symbol, query):
    url = f"https://query1.finance.yahoo.com/v8/finance/chart/{symbol}?{query}"
    req = urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0"})
    res = json.load(urllib.request.urlopen(req, timeout=30))["chart"]["result"][0]
    s = pd.Series(res["indicators"]["quote"][0]["close"], index=res["timestamp"], dtype=float)
    s = s[s > 0]
    return s[~s.index.duplicated()]


def minute_returns(symbol):
    s = closes(symbol, "interval=1m&range=7d")
    s = s[s.index % 60 == 0]
    recorded = DATA / f"{symbol}_1m.csv"
    if recorded.exists():
        s = pd.read_csv(recorded, index_col="time")["close"].combine_first(s).sort_index()
    r = 1e4 * np.log(s).diff()
    return r[np.diff(s.index, prepend=0) == 60]


def daily_returns(symbol):
    s = closes(symbol, f"interval=1d&period1=1420070400&period2={int(time.time()) - 86400}")
    return 100 * np.log(s).diff().dropna()


def hac_t(x, lags=10):
    """t-statistic of a mean, robust to autocorrelation: the Diebold-Mariano test."""
    return sm.OLS(x, np.ones(len(x))).fit(cov_type="HAC", cov_kwds={"maxlags": lags}).tvalues[0]


def t_logpdf(e, h, nu):
    return (gammaln((nu + 1) / 2) - gammaln(nu / 2) - 0.5 * np.log(np.pi * (nu - 2) * h)
            - (nu + 1) / 2 * np.log1p(e * e / (h * (nu - 2))))


def oos(r, split, **spec):
    """Fit on r[:split], then filter one step ahead through the rest. Returns e, h, nu."""
    dist = spec.pop("dist", "t")
    m = arch_model(r, mean="Constant", dist=dist, rescale=False, **spec)
    fit = m.fit(disp="off", last_obs=split)
    fixed = m.fix(fit.params)
    nu = fit.params.get("nu", 1e6)
    return (r.values - fit.params["mu"])[split:], (fixed.conditional_volatility.values ** 2)[split:], nu


def score(e, h, nu):
    return stats.norm.logpdf(e, scale=np.sqrt(h)) if nu > 1e5 else t_logpdf(e, h, nu)


def kupiec(miss, p=0.05):
    n, x = len(miss), miss.sum()
    ll = lambda q: x * np.log(q) + (n - x) * np.log(1 - q)
    return 1 - x / n, stats.chi2.sf(2 * (ll(x / n) - ll(p)), 1)


def direction_tests(mins):
    print("\n1. CAN DIRECTION BE PREDICTED? (one-minute returns)")
    for name, r in mins.items():
        lb = acorr_ljungbox(r / r.rolling(60, min_periods=10).std().shift(1).bfill(), lags=[10])["lb_pvalue"].iloc[0]
        x, y = r.values[:-1], r.values[1:]
        keep = np.diff(r.index) == 60
        x, y = x[keep], y[keep]
        k = len(x) // 2
        b, a = np.polyfit(x[:k], y[:k], 1)
        gain = y[k:] ** 2 - (y[k:] - a - b * x[k:]) ** 2
        print(f"  {name:10s} Ljung-Box p={lb:.3f}   AR(1) slope {b:+.3f}   "
              f"out-of-sample vs naive: {100 * gain.sum() / (y[k:] ** 2).sum():+.2f}% R2, DM t={hac_t(gain):+.2f}")
    df = pd.DataFrame(mins).dropna()
    df = df[np.diff(df.index, prepend=0) == 60]
    print("  Does one market lead another? HAC t-stat of last minute's return, own lag controlled:")
    for y in df:
        X = sm.add_constant(df.shift(1))
        fit = sm.OLS(df[y].iloc[1:], X.iloc[1:]).fit(cov_type="HAC", cov_kwds={"maxlags": 10})
        print(f"    {y:10s} <- " + "  ".join(f"{c} {fit.tvalues[c]:+.1f}" for c in df if c != y))


def volatility_tests(mins):
    print("\n2. TIME-OF-DAY VOLATILITY (one-minute, out of sample)")
    for name, r in mins.items():
        split = len(r) // 2
        hour = pd.Series((np.asarray(r.index) // 3600) % 24, index=r.index)
        raw = (r.iloc[:split] ** 2).groupby(hour.iloc[:split]).mean()
        f = np.sqrt(hour.map(raw).fillna(raw.mean()) / raw.mean())
        e, h, nu = oos(r, split, vol="GARCH", p=1, q=1)
        e2, h2, nu2 = oos(r / f, split, vol="GARCH", p=1, q=1)
        fs = f.values[split:]
        d = score(e2, h2, nu2) - np.log(fs) - score(e, h, nu)
        z = e / np.sqrt(h)
        print(f"  {name:10s} busiest/quietest hour {np.sqrt(raw.max() / raw.min()):.1f}x   "
              f"log-score gain {1000 * d.mean():+.1f} per 1000 min, DM t={hac_t(d):+.2f}   "
              f"leftover ARCH p={het_arch(z, nlags=10)[1]:.3f}")


def daily_models(days):
    print("\n3. VOLATILITY MODELS (daily since 2015, last 30% out of sample)")
    specs = {
        "constant vol, t": dict(vol="Constant"),
        "GARCH normal": dict(vol="GARCH", p=1, q=1, dist="normal"),
        "GARCH-t (yours)": dict(vol="GARCH", p=1, q=1),
        "GJR-GARCH-t": dict(vol="GARCH", p=1, o=1, q=1),
        "EGARCH-t": dict(vol="EGARCH", p=1, o=1, q=1),
        "HAR-type-t": dict(vol="HARCH", p=[1, 5, 22]),
    }
    for name, r in days.items():
        split = int(len(r) * 0.7)
        res = {k: oos(r, split, **dict(v)) for k, v in specs.items()}
        base = score(*res["GARCH-t (yours)"])
        print(f"  {name}")
        for k, (e, h, nu) in res.items():
            q = stats.norm.ppf(0.975) if nu > 1e5 else stats.t.ppf(0.975, nu) * np.sqrt((nu - 2) / nu)
            cov, p = kupiec(np.abs(e) > q * np.sqrt(h))
            d = score(e, h, nu) - base
            dm = "   --" if k == "GARCH-t (yours)" else f"{hac_t(d):+5.2f}"
            print(f"    {k:16s} log-score vs yours {1000 * d.mean():+7.1f}/1000  DM t={dm}  "
                  f"95% range caught {100 * cov:.1f}% (Kupiec p={p:.2f})")


def garch_loglik(x, r, v0):
    mu, lo, la, lb, ln = x
    omega, alpha, beta, nu = np.exp(lo), np.exp(la), np.exp(lb), 2 + np.exp(ln)
    if alpha + beta >= 1 or nu > 200:
        return -np.inf, None, nu
    e = r - mu
    drive = omega + alpha * np.r_[v0, e[:-1] ** 2]
    h = lfilter([1], [1, -beta], drive, zi=[beta * v0])[0]
    return t_logpdf(e, h, nu).sum(), h, nu


def mcmc(days, draws=20000, burn=5000, seed=1):
    print("\n4. DOES MCMC CHANGE THE ANSWER? (GARCH-t, daily; weakly informative priors)")
    rng = np.random.default_rng(seed)
    for name, s in days.items():
        for label, r in (("all data", s.values), ("last 250 days", s.values[-250:])):
            p = arch_model(r, mean="Constant", dist="t", rescale=False).fit(disp="off").params
            v0 = r.var()
            x = np.array([p["mu"], np.log(max(p["omega"], 1e-5)), np.log(max(p["alpha[1]"], 1e-3)),
                          np.log(min(p["beta[1]"], 0.998 - max(p["alpha[1]"], 1e-3))), np.log(p["nu"] - 2)])
            prior = lambda z: stats.norm.logpdf(z[1:], [np.log(0.02 * v0), np.log(0.05), np.log(0.9), np.log(5)],
                                                [2, 1, 0.3, 1]).sum()
            ll, h, nu = garch_loglik(x, r, v0)
            lp = ll + prior(x)
            cov, hist, keep, acc = np.diag([0.02, 0.3, 0.2, 0.02, 0.2]) ** 2, [], [], 0
            t0 = time.time()
            for i in range(draws):
                if i and i % 500 == 0 and i <= burn:      # adapt during burn-in only
                    cov = np.cov(np.array(hist[i // 2:]).T) * 2.38 ** 2 / 5 + 1e-9 * np.eye(5)
                if i % 500 == 0:
                    step = np.linalg.cholesky(cov)
                z = x + step @ rng.standard_normal(5)
                ll2, h2, nu2 = garch_loglik(z, r, v0)
                lp2 = ll2 + prior(z) if np.isfinite(ll2) else -np.inf
                if np.log(rng.random()) < lp2 - lp:
                    x, lp, h, nu = z, lp2, h2, nu2
                    acc += i >= burn
                hist.append(x)
                if i >= burn:
                    hn = np.exp(x[1]) + np.exp(x[2]) * (r[-1] - x[0]) ** 2 + np.exp(x[3]) * h[-1]
                    keep.append((x[0], hn, nu, np.exp(x[2]) + np.exp(x[3])))
            sec = time.time() - t0
            k = np.array(keep)
            pred = k[:, 0] + np.sqrt(k[:, 1] * (k[:, 2] - 2) / k[:, 2]) * rng.standard_t(k[:, 2])
            w_mcmc = np.subtract(*np.percentile(pred, [97.5, 2.5]))
            fit = arch_model(r, mean="Constant", dist="t", rescale=False).fit(disp="off")
            n = fit.params["nu"]
            hm = fit.forecast(horizon=1).variance.values[-1, 0]
            w_mle = 2 * stats.t.ppf(0.975, n) * np.sqrt((n - 2) / n * hm)
            print(f"  {name:10s} {label:14s} tomorrow's 95% range width: MLE {w_mle:.2f}%  MCMC {w_mcmc:.2f}% "
                  f"({100 * (w_mcmc / w_mle - 1):+.0f}%)   persistence 95% CI "
                  f"[{np.percentile(k[:, 3], 2.5):.3f}, {np.percentile(k[:, 3], 97.5):.3f}]   "
                  f"accept {acc / (draws - burn):.0%}, {sec:.0f}s")


if __name__ == "__main__":
    mins = {k: minute_returns(v) for k, v in SYMBOLS.items()}
    days = {k: daily_returns(v) for k, v in SYMBOLS.items()}
    direction_tests(mins)
    volatility_tests(mins)
    daily_models(days)
    mcmc(days)
