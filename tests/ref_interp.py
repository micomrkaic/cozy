#!/usr/bin/env python3
"""Independent reference for interp1 (0.1.79): numpy and scipy.interpolate.
Not run by `make test` (it needs scipy).

  linear     numpy.interp inside the range; interp1d(..., "extrapolate") outside
  nearest    interp1d kind "nearest-up" (a tie goes to the later knot)
  previous, next   interp1d kinds of the same name
  pchip      PchipInterpolator
  spline     CubicSpline with bc_type "not-a-knot"

Each over knot counts from 2 to 200 with uneven gaps (ratios to 1000), data
that are random, monotone, flat in stretches and stepped, and queries inside,
outside, at the knots and nan; with nan outside the range (the default), a
number outside, and "extrap". Then a matrix y (a series per column), and
ties of "nearest" on whole-number knots.

    python3 tests/ref_interp.py

Data goes to Cozy in files with every digit and comes back the same way.
The verdict is the exit code; a nan where the reference has a number, or a
number where it has nan, is a failure.
"""
import os
import subprocess
import sys
import tempfile

import numpy as np
from scipy.interpolate import CubicSpline, PchipInterpolator, interp1d

COZY = os.environ.get("COZY", "./cozy")
TMP = tempfile.mkdtemp(prefix="ref-interp-")
rng = np.random.default_rng(20261215)
bad = 0
METHODS = ["linear", "nearest", "previous", "next", "pchip", "spline"]


def cozy(script):
    path = os.path.join(TMP, "s.cz")
    with open(path, "w") as f:
        f.write(script)
    r = subprocess.run([COZY, "-q", path], capture_output=True, text=True, timeout=900)
    if r.returncode != 0 or r.stderr.strip():
        sys.exit("ref_interp: cozy failed\n" + script[:400] + "\n" + r.stderr[:2000])


def put(name, a):
    p = os.path.join(TMP, name)
    np.savetxt(p, np.atleast_2d(a), delimiter=",", fmt="%.17g")
    return p


def reference(x, y, q, method, outside):
    """outside: None (nan), a number, or "extrap"."""
    ex = outside == "extrap"
    if method == "pchip":
        r = PchipInterpolator(x, y, extrapolate=ex)(q)
    elif method == "spline":
        r = CubicSpline(x, y, bc_type="not-a-knot", extrapolate=ex)(q)
    else:
        kind = "nearest-up" if method == "nearest" else method
        r = interp1d(x, y, kind=kind, bounds_error=False,
                     fill_value="extrapolate" if ex else np.nan, assume_sorted=True)(q)
        if method == "linear" and not ex:
            inside = (q >= x[0]) & (q <= x[-1])
            r = np.where(inside, np.interp(q, x, y), np.nan)
    if not ex and outside is not None:
        r = np.where((q < x[0]) | (q > x[-1]), outside, r)
    r = np.where(np.isnan(q), np.nan, r)
    return r


def differ(got, ref, scale):
    """Worst difference relative to scale; inf if one has nan where the other has not."""
    g, r = np.ravel(got), np.ravel(ref)
    if g.shape != r.shape or np.any(np.isnan(g) != np.isnan(r)):
        return float("inf")
    live = ~np.isnan(r)
    return float(np.max(np.abs(g[live] - r[live]), initial=0.0) / scale)


def knots(n, kind):
    if kind == "even":
        gaps = np.ones(n - 1)
    elif kind == "uneven":
        gaps = 10.0 ** rng.uniform(-1.5, 1.5, n - 1)
    else:
        gaps = rng.uniform(0.5, 1.5, n - 1)
    return rng.normal() * 3 + np.concatenate([[0.0], np.cumsum(gaps)])


def values(x, kind):
    n = len(x)
    if kind == "random":
        return rng.normal(size=n) * 10 ** rng.uniform(-2, 3)
    if kind == "monotone":
        return np.cumsum(rng.uniform(0, 1, n))
    if kind == "flats":
        return np.cumsum(rng.integers(0, 2, n) * rng.uniform(0, 1, n))
    if kind == "step":
        return (np.arange(n) >= n // 2).astype(float)
    return np.sin(x)


def report(name, worst, tol):
    global bad
    ok = worst <= tol
    bad += not ok
    print(f"  {'ok ' if ok else 'BAD'} {name:52s} worst {worst:.3g}  (tolerance {tol:g})")


# --- 1. vectors ---------------------------------------------------------------
cases, lines = [], []
for n in [2, 3, 4, 5, 7, 12, 40, 200]:
    for xk in ["even", "uneven", "mild"]:
        for yk in ["random", "monotone", "flats", "step", "smooth"]:
            x = knots(n, xk)
            y = values(x, yk)
            span = x[-1] - x[0]
            q = np.concatenate([rng.uniform(x[0] - 0.3 * span, x[-1] + 0.3 * span, 60),
                                rng.uniform(x[0], x[-1], 60), x, [np.nan]])
            rng.shuffle(q)
            i = len(cases)
            fx, fy, fq = put(f"x{i}.csv", x), put(f"y{i}.csv", y), put(f"q{i}.csv", q)
            lines.append(f'let x = readcsv("{fx}"); let y = readcsv("{fy}"); let q = readcsv("{fq}");')
            for m in METHODS:
                for tag, extra in [("nan", ""), ("num", ", -7.5"), ("ext", ', "extrap"')]:
                    o = os.path.join(TMP, f"o{i}_{m}_{tag}.csv")
                    lines.append(f'writecsv("{o}", interp1(x, y, q, "{m}"{extra}));')
            cases.append((x, y, q, i))
cozy("\n".join(lines))
worst = {(m, t): 0.0 for m in METHODS for t in ["nan", "num", "ext"]}
for x, y, q, i in cases:
    scale = 1 + np.max(np.abs(y))
    for m in METHODS:
        for tag, outside in [("nan", None), ("num", -7.5), ("ext", "extrap")]:
            got = np.loadtxt(os.path.join(TMP, f"o{i}_{m}_{tag}.csv"), delimiter=",", ndmin=2)
            ref = reference(x, y, q, m, outside)
            sc = scale
            if tag == "ext" and m in ("spline", "pchip", "linear"):
                sc = 1 + np.nanmax(np.abs(ref))          # a cubic continued 30% beyond the data is large
            d = differ(got, ref, sc)
            if d > worst[(m, tag)]:
                worst[(m, tag)] = d
print(f"{len(cases)} sets of knots, 6 methods, 3 treatments of the outside:")
for m in METHODS:
    exact = m in ("nearest", "previous", "next")
    for tag, what in [("nan", "nan outside"), ("num", "a number outside"), ("ext", '"extrap"')]:
        report(f"{m}, {what}", worst[(m, tag)], 0 if exact else 1e-11)

# --- 2. a matrix y: a series per column; shapes ---------------------------------
x = knots(30, "uneven")
Y = rng.normal(size=(30, 4))
q = rng.uniform(x[0], x[-1], 25)
fx, fy, fq = put("mx.csv", x), put("my.csv", Y), put("mq.csv", q)
lines = [f'let x = readcsv("{fx}"); let Y = readcsv("{fy}"); let q = readcsv("{fq}");']
for m in METHODS:
    o = os.path.join(TMP, f"m_{m}.csv")
    lines.append(f'writecsv("{o}", interp1(x\', Y, q, "{m}"));')
cozy("\n".join(lines))
w = 0.0
for m in METHODS:
    got = np.loadtxt(os.path.join(TMP, f"m_{m}.csv"), delimiter=",", ndmin=2)
    ref = np.column_stack([reference(x, Y[:, c], q, m, None) for c in range(4)])
    w = max(w, float("inf") if got.shape != ref.shape else differ(got, ref, 1 + np.max(np.abs(Y))))
report("a matrix y, a series per column, every method", w, 1e-11)

# --- 3. ties of "nearest" -------------------------------------------------------
x = np.arange(0.0, 12.0)
y = rng.normal(size=12)
q = np.arange(0.5, 11.0, 1.0)
o = os.path.join(TMP, "tie.csv")
cozy(f'writecsv("{o}", interp1(readcsv("{put("tx.csv", x)}"), readcsv("{put("ty.csv", y)}"), readcsv("{put("tq.csv", q)}"), "nearest"));')
report("nearest: a tie goes to the later knot", differ(np.loadtxt(o, delimiter=",", ndmin=2), y[1:], 1.0), 0)

print("ref_interp:", "all agree" if not bad else f"{bad} group(s) DISAGREE")
sys.exit(1 if bad else 0)
