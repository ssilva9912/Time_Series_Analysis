"""Are the next-day ranges useful, not just accurate? A paper test, with no money involved.

Hold one unit of a market every day, or hold less when the forecast range is wide and more when
it is narrow (at most twice the usual size). Both use the same average risk. If the forecasts are
useful, the sized version should have steadier risk and milder bad spells. It is not expected to
earn more: nothing here predicts direction.

    pip install numpy pandas arch yfinance
    python research/paper_portfolio.py
"""
import warnings
from concurrent.futures import ProcessPoolExecutor

import numpy as np
import pandas as pd

from new_information import MARKETS, STEP, TRAIN, closes

warnings.filterwarnings("ignore")
COST = 0.02     # percent of whatever is traded
CAP = 2.0


def forecasts(name):
    """Daily returns in percent, and the volatility forecast made the day before each."""
    from arch import arch_model
    symbol, index = MARKETS[name]
    p = closes(symbol, start="2008-06-01")
    r = 100 * p[p > 0].pct_change().dropna()
    r = r[r.abs() < 35]
    y, n = r.values, len(r)
    sd, usual = np.full(n, np.nan), np.full(n, np.nan)
    iv = None
    if name != "Dollar index":      # options volatility did not help there
        q = closes(index, start="2008-06-01").reindex(r.index).ffill(limit=5) / np.sqrt(252)
        r, y = r[q.notna()], y[q.notna().values]
        q, n = q[q.notna()].values, int(q.notna().sum())
        iv = np.r_[q[0], q[0], q[:-2]]                               # a day late, to be safe
        sd, usual = sd[:n], usual[:n]
    model = arch_model(r, mean="AR", lags=1, dist="t")
    for e in range(TRAIN, n, STEP):
        k = slice(e, min(e + STEP, n))
        f = model.fit(last_obs=e, disp="off").forecast(horizon=1, start=e - 1)
        v = f.variance.values[: k.stop - e, 0]
        if iv is not None:
            v = (v + iv[k] ** 2 * np.mean(y[:e] ** 2) / np.mean(iv[:e] ** 2)) / 2
        sd[k], usual[k] = np.sqrt(v), np.sqrt(np.mean(y[:e] ** 2))
    return r.index[TRAIN:], y[TRAIN:], sd[TRAIN:], usual[TRAIN:]


def study(name):
    dates, y, sd, usual = forecasts(name)
    size = np.minimum(CAP, usual / sd)
    sized = size * y - COST * np.abs(np.diff(size, prepend=size[0]))
    sized *= y.std() / sized.std()                                    # same risk overall, to compare fairly
    out = [f"\n{name}, {len(y)} days since {dates[0].date()}"]
    for label, x in (("fixed size", y), ("sized by range", sized)):
        s = pd.Series(x, index=dates)
        vol = s.rolling(60).std().dropna() * np.sqrt(252)
        wealth = (1 + s / 100).cumprod()
        fall = 100 * (wealth / wealth.cummax() - 1).min()
        ratio = s.mean() / s.std() * np.sqrt(252)
        out.append(f"  {label:15s} volatility over 60 days: {vol.quantile(.05):4.1f}% to {vol.quantile(.95):4.1f}%   "
                   f"worst day {s.min():6.1f}%   worst month {s.rolling(21).sum().min():6.1f}%   "
                   f"deepest fall {fall:6.1f}%   return/risk {ratio:5.2f}")
    # Is the return/risk gap more than luck? Resample 60-day blocks.
    rng, n = np.random.default_rng(0), len(y)
    gaps = []
    for _ in range(2000):
        i = (rng.integers(0, n - 60, n // 60 + 1)[:, None] + np.arange(60)).ravel()[:n]
        gaps.append(sized[i].mean() / sized[i].std() - y[i].mean() / y[i].std())
    lo, hi = np.percentile(gaps, [2.5, 97.5]) * np.sqrt(252)
    out.append(f"  return/risk gap, 95% interval: {lo:+.2f} to {hi:+.2f}")
    return "\n".join(out)


if __name__ == "__main__":
    with ProcessPoolExecutor(3) as pool:
        print(*pool.map(study, MARKETS))
