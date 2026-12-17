"""Fits the same simulated series with the C code and with Python's arch, and compares.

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


def main():
    failed = False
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
