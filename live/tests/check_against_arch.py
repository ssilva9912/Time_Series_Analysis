"""Fits the same simulated series with the C code and with Python, and compares: GARCH with arch, HAR with numpy.

    pip install arch
    python live/tests/check_against_arch.py
"""
import pathlib
import subprocess
import sys
import tempfile

import numpy as np
from arch import arch_model

EXE = pathlib.Path(__file__).resolve().parents[1] / "build" / "test.exe"
NAMES = ["mu", "phi", "omega", "alpha", "beta", "nu"]
#        mu    phi   omega alpha  beta  nu
CASES = [(0.0, 0.05, 2.0, 0.05, 0.93, 5.0),
         (0.5, -0.10, 20.0, 0.12, 0.80, 8.0),
         (0.0, 0.00, 0.1, 0.08, 0.90, 4.5)]


def simulate(rng, n, mu, phi, omega, alpha, beta, nu):
    z = rng.standard_t(nu, n) * np.sqrt((nu - 2) / nu)
    r, h, last = np.empty(n), omega / (1 - alpha - beta), 0.0
    for i in range(n):
        e = np.sqrt(h) * z[i]
        r[i] = last = mu + phi * last + e
        h = omega + alpha * e * e + beta * h
    return r


def har(c, h, l, v=None):
    """The HAR forecast of live/src/outlook.c, written separately with numpy."""
    y, prev = 1e4 * np.diff(np.log(c)), c[:-1]
    width = 1e4 * np.log(np.maximum(h[1:], prev) / np.minimum(l[1:], prev))
    x = np.log(np.maximum(width, 0.1 * np.median(width)) ** 2 / (4 * np.log(2)))
    rows = np.arange(21, len(x))
    X = [np.ones(len(rows)), x[rows]] + [np.array([x[i - k + 1:i + 1].mean() for i in rows]) for k in (5, 22)]
    if v is not None:
        X.append(np.log(v[1:][rows] ** 2))
    X = np.column_stack(X)
    b = np.linalg.lstsq(X[:-1], x[22:], rcond=None)[0]
    p = np.exp(X @ b)
    return np.sqrt(p[-1] * np.mean(y[22:] ** 2) / np.mean(p[:-1]))


def check_har():
    rng = np.random.default_rng(9)
    n = 2500
    lv = np.zeros(n)
    for i in range(1, n):
        lv[i] = 0.97 * lv[i - 1] + 0.15 * rng.standard_normal()
    steps = 0.01 * np.exp(lv / 2)[:, None] * rng.standard_normal((n, 50)) / np.sqrt(50)
    path = np.cumsum(steps.ravel()).reshape(n, 50)
    c, h, l = 100 * np.exp(path[:, -1]), 100 * np.exp(path.max(1)), 100 * np.exp(path.min(1))
    v = 110 * np.exp(lv / 2 + 0.1 * rng.standard_normal(n))
    bad = False
    with tempfile.TemporaryDirectory() as d:
        for end in (900, 1700, 2500):
            for options in (0, 1):
                f = pathlib.Path(d) / "h.txt"
                np.savetxt(f, np.column_stack([c, h, l, v])[:end], fmt="%.15g")
                ours = float(subprocess.run([str(EXE), "har", str(f), str(options)], check=True, capture_output=True, text=True).stdout)
                theirs = har(c[:end], h[:end], l[:end], v[:end] if options else None)
                ok = abs(ours / theirs - 1) < 1e-6
                bad |= not ok
                print(f"HAR {end} days, options {options}: C {ours:.6f}   numpy {theirs:.6f}   {'ok' if ok else 'DIFFERENT'}")
    return bad


def main():
    failed = check_har()
    for seed, case in enumerate(CASES):
        r = simulate(np.random.default_rng(seed), 8000, *case)
        fit = arch_model(r, mean="AR", lags=1, vol="GARCH", p=1, q=1, dist="t", rescale=False).fit(disp="off")
        with tempfile.TemporaryDirectory() as d:
            path = pathlib.Path(d) / "r.txt"
            np.savetxt(path, r, fmt="%.12g")
            out = subprocess.run([str(EXE), "fit", str(path)], check=True, capture_output=True, text=True).stdout
        ours = np.array([float(x) for x in out.split()[:6]])
        # The two start the variance differently, so allow a third of a standard error.
        gap = np.abs(ours - fit.params.values) / fit.std_err.values
        ok = bool(np.all(gap < 0.34))
        failed |= not ok
        print(f"case {seed}: {'ok' if ok else 'DIFFERENT'}")
        for name, a, b, g in zip(NAMES, ours, fit.params.values, gap):
            print(f"  {name:6s} C {a:10.5f}   arch {b:10.5f}   gap {g:.3f} standard errors")
    sys.exit(failed)


if __name__ == "__main__":
    main()
