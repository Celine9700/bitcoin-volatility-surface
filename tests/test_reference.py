"""Check the C++ against the definition of an option price, integrated numerically.

The price is the discounted average payoff over the lognormal distribution of the final
price. This uses none of the closed formulas in the C++.
"""
import itertools
import math
from pathlib import Path
import subprocess

import numpy as np
import pytest

BUILD = Path(__file__).resolve().parent.parent / "build"
CASES = list(itertools.product(["call", "put"], [95000.0], [30000.0, 80000.0, 95000.0, 105000.0, 200000.0],
                               [0.97], [2 / 365, 0.25, 2.0], [0.15, 0.6, 1.2]))


def pricer(mode, rows):
    program = next(p for p in (BUILD / "pricer.exe", BUILD / "pricer") if p.exists())
    text = "\n".join(" ".join(map(str, r)) for r in rows)
    done = subprocess.run([program, mode], input=text, capture_output=True, text=True, check=True)
    return done.stdout.splitlines()


def integrate(kind, forward, strike, discount, years, vol):
    s = vol * math.sqrt(years)
    kink = (math.log(strike / forward) + s * s / 2) / s
    low, high = (max(kink, -14.0), 14.0 + s) if kind == "call" else (-14.0, min(kink, 14.0 + s))
    if low >= high:
        return 0.0
    nodes, weights = np.polynomial.legendre.leggauss(40)
    edges = np.linspace(low, high, 41)
    half = np.diff(edges)[:, None] / 2
    z = edges[:-1, None] + half * (nodes + 1)
    payoff = np.abs(forward * np.exp(s * z - s * s / 2) - strike)
    return discount * float((half * weights * payoff * np.exp(-z * z / 2)).sum()) / math.sqrt(2 * math.pi)


def test_prices_match_the_integral():
    for case, line in zip(CASES, pricer("value", CASES), strict=True):
        assert float(line.split()[0]) == pytest.approx(integrate(*case), rel=1e-9, abs=1e-8), case


def test_volatility_survives_the_round_trip_through_text():
    priced = [(c, *map(float, line.split())) for c, line in zip(CASES, pricer("value", CASES), strict=True)]
    known = [(c, price) for c, price, _, vega in priced if vega > 1]
    assert len(known) > 50
    for (c, _), line in zip(known, pricer("implied", [(*c[:5], p) for c, p in known]), strict=True):
        assert float(line) == pytest.approx(c[5], abs=1e-9), c


def test_a_bad_line_is_reported_and_the_rest_still_run():
    out = pricer("value", [("call", 100, 100, 1, 1, 0.2), ("call", -1, 100, 1, 1, 0.2), ("swap", 1, 1, 1, 1, 1),
                           ("call", 100, 100, 1, 1), ("put", 100, 100, 1, 1, 0.2)])
    assert [line.startswith("error") for line in out] == [False, True, True, True, False]
