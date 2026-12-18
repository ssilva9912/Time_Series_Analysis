"""Do two free sources of new information improve the ranges?

1. Volatility implied by options prices (GVZ, OVX, VIX), for the next daily close.
   Walk-forward since 2012, against the GARCH-t forecast. Options quotes are used a full day
   late, because the indexes are published after the futures close.
2. Scheduled releases, for the hour they fall in. Two years of hourly bars, because Yahoo
   keeps only 7 days of minute bars. Dates come from live/src/events.inc.

    pip install numpy pandas scipy arch yfinance
    python research/new_information.py
"""
import re
import warnings
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
import pandas as pd

warnings.filterwarnings("ignore")
MARKETS = {"Gold": ("GC=F", "^GVZ"), "Dollar index": ("DX-Y.NYB", "^VIX"), "Oil": ("CL=F", "^OVX")}
EVENTS = Path(__file__).resolve().parents[1] / "live/src/events.inc"
TRAIN, STEP = 1000, 60


def closes(symbol, **kw):
    import yfinance as yf
    return yf.download(symbol, auto_adjust=True, progress=False, **kw)["Close"].iloc[:, 0].dropna()


def t_stat(x, lags=10):
    """t-statistic of the mean with Newey-West errors."""
    u = x - x.mean()
    v = (u @ u + 2 * sum((1 - j / (lags + 1)) * (u[j:] @ u[:-j]) for j in range(1, lags + 1))) / len(u)
    return x.mean() / np.sqrt(v / len(u))


def options(name):
    from arch import arch_model
    from scipy import stats
    symbol, index = MARKETS[name]
    p = closes(symbol, start="2008-06-01")
    r = 100 * np.log(p[p > 0]).diff().dropna()
    r = r[r.abs() < 35]
    iv = closes(index, start="2008-06-01").reindex(r.index).ffill(limit=5) / np.sqrt(252)
    r, iv = r[iv.notna()], iv[iv.notna()]
    y, n = r.values, len(r)
    known = np.r_[iv.values[0], iv.values[0], iv.values[:-2]]        # a day later than it was published
    garch, opt = np.full(n, np.nan), np.full(n, np.nan)
    model = arch_model(r, mean="AR", lags=1, dist="t")
    for e in range(TRAIN, n, STEP):
        k = slice(e, min(e + STEP, n))
        f = model.fit(last_obs=e, disp="off").forecast(horizon=1, start=e - 1)
        garch[k] = np.sqrt(f.variance.values[: k.stop - e, 0])
        opt[k] = known[k] * np.sqrt(np.mean(y[:e] ** 2) / np.mean(known[:e] ** 2))
    y, garch, opt = y[TRAIN:], garch[TRAIN:], opt[TRAIN:]

    def judge(sd, nu=5):
        unit = np.sqrt((nu - 2) / nu) * sd
        q = stats.t.ppf(0.975, nu) * unit
        return stats.t.logpdf(y / unit, nu) - np.log(unit), 2 * q + 40 * np.maximum(abs(y) - q, 0), abs(y) <= q

    ll0, s0, hit0 = judge(garch)
    out = [f"\n{name}: {len(y)} days since {r.index[TRAIN].date()}. GARCH-t alone caught {100 * hit0.mean():.1f}%"]
    for label, sd in (("options only", opt), ("average of both", np.sqrt((garch**2 + opt**2) / 2))):
        ll, s, hit = judge(sd)
        h = len(y) // 2
        out.append(f"  {label:16s} caught {100 * hit.mean():.1f}%, interval score {100 * (s.mean() / s0.mean() - 1):+.1f}% "
                   f"(negative is better), likelihood gain t = {t_stat(ll - ll0):.1f} "
                   f"(halves {t_stat((ll - ll0)[:h]):.1f}, {t_stat((ll - ll0)[h:]):.1f})")
    return "\n".join(out)


def releases(name):
    dates = {}
    for y, m, d, kind in re.findall(r"^EVENT\((\d+), (\d+), (\d+), \d+, \d+, (\w+)\)", EVENTS.read_text(), re.M):
        dates.setdefault(kind, set()).add(f"{y}-{int(m):02d}-{int(d):02d}")
    c = closes(MARKETS[name][0], period="730d", interval="1h")
    c.index = pd.to_datetime(c.index, utc=True).tz_convert("America/New_York")
    r = 1e4 * np.log(c).diff()[c.index.to_series().diff() == pd.Timedelta("1h")]
    v = r**2
    z = (v / v.clip(upper=v.quantile(0.999)).rolling(480).mean().shift(1)).dropna()    # 1 = an average hour
    hour, day = z.index.hour, z.index.strftime("%Y-%m-%d")
    busy = set().union(*(dates[k] for k in ("JOBS", "CPI", "FED")))
    rng = np.random.default_rng(0)
    out = [f"\n{name}: extra variance in the release hour, in average hours"]
    for kind, label, h in (("JOBS", "Jobs report", 8), ("CPI", "CPI", 8), ("FED", "Fed decision", 14)):
        x = z[(hour == h) & day.isin(dates[kind])].values - z[(hour == h) & ~day.isin(busy)].mean()
        lo, hi = np.percentile([rng.choice(x, len(x)).mean() for _ in range(4000)], [2.5, 97.5])
        out.append(f"  {label:13s} {x.mean():6.1f}  (95% interval {lo:.1f} to {hi:.1f}, {len(x)} releases)")
    return "\n".join(out)


if __name__ == "__main__":
    with ProcessPoolExecutor(3) as pool:
        print("OPTIONS PRICES, next daily close", *pool.map(options, MARKETS))
        print("\nSCHEDULED RELEASES", *pool.map(releases, MARKETS))
