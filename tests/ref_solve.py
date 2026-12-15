#!/usr/bin/env python3
"""Independent reference for fsolve (0.1.79): the nonlinear systems of Moré,
Garbow and Hillstrom ("Testing unconstrained optimization software", 1981),
the set MINPACK is tested on, each from its standard start and from ten
times it; scipy.optimize.root (MINPACK's hybrd and lmder) beside it. Not run
by `make test` (it needs scipy).

For each problem the system is written twice, here and in Cozy, and Cozy's
answer is judged by THIS file's version of the system:

  1. where fsolve says converged, max |F(x)| computed here is <= 1e-9;
  2. where fsolve says not converged, x is not a root (max |F| > 1e-9), and
     neither MINPACK routine found a root from that start either, or it is a
     case listed below as known;
  3. fsolve's Jacobian (dual numbers) agrees with scipy's finite differences
     at the start, and fdjac with both.

    python3 tests/ref_solve.py
"""
import os
import subprocess
import sys
import tempfile

import numpy as np
from scipy.optimize import approx_fprime, root

COZY = os.environ.get("COZY", "./cozy")
TMP = tempfile.mkdtemp(prefix="ref-solve-")
bad = 0


def rosen(x):
    return np.array([10 * (x[1] - x[0] ** 2), 1 - x[0]])


def powell_singular(x):
    return np.array([x[0] + 10 * x[1], np.sqrt(5) * (x[2] - x[3]), (x[1] - 2 * x[2]) ** 2, np.sqrt(10) * (x[0] - x[3]) ** 2])


def powell_badly(x):
    return np.array([1e4 * x[0] * x[1] - 1, np.exp(-x[0]) + np.exp(-x[1]) - 1.0001])


def helical(x):
    th = np.arctan2(x[1], x[0]) / (2 * np.pi)
    return np.array([10 * (x[2] - 10 * th), 10 * (np.hypot(x[0], x[1]) - 1), x[2]])


def freudenstein(x):
    return np.array([-13 + x[0] + ((5 - x[1]) * x[1] - 2) * x[1], -29 + x[0] + ((x[1] + 1) * x[1] - 14) * x[1]])


def broyden_tri(x):
    lo = np.concatenate([[0], x[:-1]])
    hi = np.concatenate([x[1:], [0]])
    return (3 - 2 * x) * x - lo - 2 * hi + 1


def discrete_bv(x):
    n = len(x)
    h = 1 / (n + 1)
    t = h * np.arange(1, n + 1)
    lo = np.concatenate([[0], x[:-1]])
    hi = np.concatenate([x[1:], [0]])
    return 2 * x - lo - hi + h * h * (x + t + 1) ** 3 / 2


def trig(x):
    n = len(x)
    i = np.arange(1, n + 1)
    return n - np.sum(np.cos(x)) + i * (1 - np.cos(x)) - np.sin(x)


def brown(x):
    n = len(x)
    f = x + np.sum(x) - (n + 1)
    f[-1] = np.prod(x) - 1
    return f


SHIFT = "let lo = fn x -> [0; x[1 : numel(x) - 1, 1]]; let hi = fn x -> [x[2 : numel(x), 1]; 0];"
PROBLEMS = [
    ("Rosenbrock", rosen, "fn x -> [10 * (x[2] - x[1]^2); 1 - x[1]]", [-1.2, 1.0]),
    ("Powell singular", powell_singular,
     "fn x -> [x[1] + 10 * x[2]; sqrt(5) * (x[3] - x[4]); (x[2] - 2 * x[3])^2; sqrt(10) * (x[1] - x[4])^2]", [3.0, -1, 0, 1]),
    ("Powell badly scaled", powell_badly, "fn x -> [1e4 * x[1] * x[2] - 1; exp(-x[1]) + exp(-x[2]) - 1.0001]", [0.0, 1.0]),
    ("Helical valley", helical,
     "fn x -> [10 * (x[3] - 10 * atan2(x[2], x[1]) / (2 * pi)); 10 * (sqrt(x[1]^2 + x[2]^2) - 1); x[3]]", [-1.0, 0, 0]),
    ("Freudenstein-Roth", freudenstein,
     "fn x -> [-13 + x[1] + ((5 - x[2]) * x[2] - 2) * x[2]; -29 + x[1] + ((x[2] + 1) * x[2] - 14) * x[2]]", [0.5, -2.0]),
    ("Broyden tridiagonal, n = 10", broyden_tri, "fn x -> (3 - 2 * x) .* x - lo(x) - 2 * hi(x) + 1", [-1.0] * 10),
    ("Discrete boundary value, n = 10", discrete_bv,
     "fn x -> 2 * x - lo(x) - hi(x) + (1 / 11)^2 * (x + (1 : 10)' / 11 + 1) .^ 3 / 2",
     [t * (t - 1) for t in np.arange(1, 11) / 11]),
    ("Trigonometric, n = 10", trig, "fn x -> 10 - sum(cos(x)) + (1 : 10)' .* (1 - cos(x)) - sin(x)", [0.1] * 10),
    ("Brown almost-linear, n = 5", brown, "fn x -> [x[1 : 4, 1] + sum(x) - 6; prod(x) - 1]", [0.5] * 5),
    # the same system on a Jacobian by differences (opts.jac = fdjac(f)), as an f that duals cannot enter needs
    ("Broyden tridiagonal on fdjac", broyden_tri, "fn x -> (3 - 2 * x) .* x - lo(x) - 2 * hi(x) + 1", [-1.0] * 10, "fd"),
    ("Powell badly scaled on fdjac", powell_badly, "fn x -> [1e4 * x[1] * x[2] - 1; exp(-x[1]) + exp(-x[2]) - 1.0001]", [0.0, 1.0], "fd"),
]
# Not a failure of fsolve: starts from which the iteration ends at a local
# minimum of |F| that is not a root. MINPACK's own documentation lists the
# first; the others are the same thing in other problems.
KNOWN = set()


def cozy(script):
    path = os.path.join(TMP, "s.cz")
    with open(path, "w") as f:
        f.write(script)
    r = subprocess.run([COZY, "-q", path], capture_output=True, text=True, timeout=900)
    if r.returncode != 0 or r.stderr.strip():
        sys.exit("ref_solve: cozy failed\n" + script[:600] + "\n" + r.stderr[:2000])


def vec(a):
    return "[" + "; ".join(repr(float(v)) for v in a) + "]"


lines = ['load("optim");', SHIFT]
runs = []
for k, (name, F, cz, x0, *how) in enumerate(PROBLEMS):
    fd = bool(how)                       # atan2 does not flow duals: this one runs on fdjac
    for factor in (1, 10):
        start = np.array(x0, float) * factor
        tag = f"{k}_{factor}"
        runs.append((name, F, start, factor, tag))
        lines.append(f"let f = {cz}; let x0 = {vec(start)};")
        lines.append(f'let r = fsolve(f, x0{", {jac = fdjac(f)}" if fd else ""}); writecsv("{TMP}/x{tag}.csv", r.x); '
                     f'writecsv("{TMP}/m{tag}.csv", [r.iters, if r.converged then 1 else 0 end]);')
        lines.append(f'writecsv("{TMP}/j{tag}.csv", {"fdjac" if fd else "jacobian"}(f)(x0)); writecsv("{TMP}/d{tag}.csv", fdjac(f)(x0));')
cozy("\n".join(lines))

print(f"{'problem':34s} {'start':>5s}  {'fsolve':>24s}   {'hybrd':>18s}   {'lmder':>10s}")
wj = wd = 0.0
for name, F, start, factor, tag in runs:
    x = np.loadtxt(f"{TMP}/x{tag}.csv", delimiter=",", ndmin=1).ravel()
    iters, conv = np.loadtxt(f"{TMP}/m{tag}.csv", delimiter=",").ravel()
    res = float(np.max(np.abs(F(x))))
    hy = root(F, start, method="hybr", tol=1e-12)
    lm = root(F, start, method="lm", tol=1e-12)
    rh, rl = float(np.max(np.abs(F(hy.x)))), float(np.max(np.abs(F(lm.x))))
    verdict = "ok "
    if conv and not res <= 1e-9:
        verdict = "BAD"                                   # claims a root that is not one
    if not conv and res <= 1e-9:
        verdict = "BAD"                                   # found a root and denied it
    if not conv and res > 1e-9 and (rh <= 1e-9 or rl <= 1e-9) and (name, factor) not in KNOWN:
        verdict = "BAD"                                   # MINPACK finds a root from here and fsolve does not
    bad += verdict == "BAD"
    print(f"{verdict} {name:30s} {'x' + str(factor):>5s}  {'converged' if conv else 'no root  '} {res:8.1e} in {int(iters):3d}"
          f"   {rh:8.1e} in {hy.nfev:4d}   {rl:8.1e}")
    J = np.loadtxt(f"{TMP}/j{tag}.csv", delimiter=",", ndmin=2)
    D = np.loadtxt(f"{TMP}/d{tag}.csv", delimiter=",", ndmin=2)
    Jr = np.array([approx_fprime(start, lambda v, i=i: F(v)[i], 1e-7) for i in range(len(start))])
    sc = 1 + np.max(np.abs(Jr))
    wj = max(wj, float(np.max(np.abs(J - Jr)) / sc))
    if not name.startswith("Helical"):       # its starts lie ON atan2's cut: a central difference straddles the jump
        wd = max(wd, float(np.max(np.abs(D - J)) / sc))
for label, w, tol in [("jacobian (dual numbers) against scipy's differences", wj, 1e-5),
                      ("fdjac against jacobian", wd, 1e-8)]:
    ok = w <= tol
    bad += not ok
    print(f"  {'ok ' if ok else 'BAD'} {label:52s} worst {w:.3g}  (tolerance {tol:g})")

print("ref_solve:", "all agree" if not bad else f"{bad} line(s) DISAGREE")
sys.exit(1 if bad else 0)
