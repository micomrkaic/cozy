#!/usr/bin/env python3
"""Independent reference for ode.cz (0.1.79): scipy.integrate.solve_ivp. Not
run by `make test` (it needs scipy).

  1. ode45 against scipy's RK45 at the same tolerances. The two are the same
     formula with the same step control, so they must take the SAME steps:
     the same number of them, at the same times (to rounding), with the same
     values; and at requested output times the same interpolated values.
     Six problems, forwards and backwards, at three tolerances. (At rtol
     1e-10 the error estimate that sets the next step is a difference of
     nearly equal numbers and is itself good to about six digits, so the
     step TIMES of two correct programs agree to six or seven digits (measured:
     step sizes differ by up to 1e-5 of themselves from the second step on);
     the values at requested times, which do not depend on where the steps
     fell, still agree to rounding.)
  2. ode45's error against a solution to 1e-13 (DOP853): it must shrink with
     the tolerance asked for.
  3. ode23s on stiff problems against Radau to 1e-12: a fast linear decay
     onto a slow curve, van der Pol with mu = 1000, Robertson's kinetics.
     Its error must be of the size of the tolerance and shrink with it, on
     the exact (dual) Jacobian and on one supplied as opts.jac.
  4. the derivative of an ode45 solution with respect to a parameter (one
     dual pass) against a central difference of reference solutions.

    python3 tests/ref_ode.py
"""
import os
import subprocess
import sys
import tempfile

import numpy as np
from scipy.integrate import solve_ivp

COZY = os.environ.get("COZY", "./cozy")
TMP = tempfile.mkdtemp(prefix="ref-ode-")
bad = 0


def cozy(script):
    path = os.path.join(TMP, "s.cz")
    with open(path, "w") as f:
        f.write(script)
    r = subprocess.run([COZY, "-q", path], capture_output=True, text=True, timeout=1800)
    if r.returncode != 0 or r.stderr.strip():
        sys.exit("ref_ode: cozy failed\n" + script[:600] + "\n" + r.stderr[:2000])


def load(name):
    return np.loadtxt(os.path.join(TMP, name), delimiter=",", ndmin=2)


def worst(*xs):
    w = 0.0
    for x in xs:
        x = float(x)
        w = float("inf") if x != x else max(w, x)
    return w


def report(name, w, tol):
    global bad
    ok = w <= tol
    bad += not ok
    print(f"  {'ok ' if ok else 'BAD'} {name:58s} worst {w:.3g}  (tolerance {tol:g})")


def vec(a):
    return "[" + "; ".join(repr(float(v)) for v in a) + "]"


# name, python f, cozy f, t0, t1, y0
NONSTIFF = [
    ("decay", lambda t, y: -y, "fn t, y -> -y", 0.0, 5.0, [1.0]),
    ("oscillator", lambda t, y: [y[1], -y[0]], "fn t, y -> [y[2]; -y[1]]", 0.0, 20.0, [0.0, 1.0]),
    ("Lotka-Volterra", lambda t, y: [1.5 * y[0] - y[0] * y[1], -3 * y[1] + y[0] * y[1]],
     "fn t, y -> [1.5 * y[1] - y[1] * y[2]; -3 * y[2] + y[1] * y[2]]", 0.0, 15.0, [10.0, 5.0]),
    ("van der Pol, mu = 1", lambda t, y: [y[1], (1 - y[0] ** 2) * y[1] - y[0]],
     "fn t, y -> [y[2]; (1 - y[1]^2) * y[2] - y[1]]", 0.0, 20.0, [2.0, 0.0]),
    ("Lorenz", lambda t, y: [10 * (y[1] - y[0]), y[0] * (28 - y[2]) - y[1], y[0] * y[1] - 8 / 3 * y[2]],
     "fn t, y -> [10 * (y[2] - y[1]); y[1] * (28 - y[3]) - y[2]; y[1] * y[2] - 8 / 3 * y[3]]", 0.0, 2.0, [1.0, 1.0, 1.0]),
    ("forced, backwards", lambda t, y: [y[1], -y[0] + np.sin(2 * t)],
     "fn t, y -> [y[2]; -y[1] + sin(2 * t)]", 6.0, 0.0, [0.3, -0.2]),
]
TOLS = [(1e-3, 1e-6), (1e-6, 1e-9), (1e-10, 1e-12)]

# --- 1 and 2: ode45 and RK45 ------------------------------------------------------
lines = ['load("ode");']
for k, (name, pf, cf, t0, t1, y0) in enumerate(NONSTIFF):
    lines.append(f"let f = {cf}; let y0 = {vec(y0) if len(y0) > 1 else repr(y0[0])};")
    for j, (rt, at) in enumerate(TOLS):
        o = f"{{rtol = {rt!r}, atol = {at!r}}}"
        lines.append(f'let s = ode45(f, [{t0!r}, {t1!r}], y0, {o}); writecsv("{TMP}/t{k}_{j}.csv", s.t); '
                     f'writecsv("{TMP}/y{k}_{j}.csv", s.y); writecsv("{TMP}/c{k}_{j}.csv", [s.steps, s.rejected, s.evals]);')
        lines.append(f'let s = ode45(f, linspace({t0!r}, {t1!r}, 41), y0, {o}); writecsv("{TMP}/d{k}_{j}.csv", s.y);')
cozy("\n".join(lines))

print("ode45 against scipy's RK45 (same steps expected) and against DOP853 to 1e-13:")
for j, (rt, at) in enumerate(TOLS):
    wt = wy = wd = 0.0
    same = True
    err = 0.0
    for k, (name, pf, cf, t0, t1, y0) in enumerate(NONSTIFF):
        ref = solve_ivp(pf, (t0, t1), y0, method="RK45", rtol=rt, atol=at)
        te = np.linspace(t0, t1, 41)
        refd = solve_ivp(pf, (t0, t1), y0, method="RK45", rtol=rt, atol=at, t_eval=te)
        exact = solve_ivp(pf, (t0, t1), y0, method="DOP853", rtol=1e-13, atol=1e-13, t_eval=te)
        t, y, d = load(f"t{k}_{j}.csv").ravel(), load(f"y{k}_{j}.csv"), load(f"d{k}_{j}.csv")
        counts = load(f"c{k}_{j}.csv").ravel()
        if len(t) != len(ref.t) or counts[2] != ref.nfev:
            same = False
            print(f"      {name}: {len(t) - 1} steps and {int(counts[2])} evaluations here, {len(ref.t) - 1} and {ref.nfev} in scipy")
            continue
        sc = 1 + np.max(np.abs(ref.y))
        wt = worst(wt, np.max(np.abs(t - ref.t)) / (1 + abs(t1 - t0)))
        wy = worst(wy, np.max(np.abs(y - ref.y.T)) / sc)
        wd = worst(wd, np.max(np.abs(d - refd.y.T)) / sc)
        if name != "Lorenz":                       # chaotic: its error is not a multiple of the tolerance
            err = worst(err, np.max(np.abs(d - exact.y.T)) / sc)
    tag = f"rtol {rt:g}"
    report(f"{tag}: the same number of steps and evaluations", 0.0 if same else float("inf"), 0)
    slack = max(1.0, 1e-7 / rt)
    report(f"{tag}: step times", wt, 1e-9 * slack)
    report(f"{tag}: values at the steps", wy, 1e-8 * slack)
    report(f"{tag}: values at 41 requested times", wd, 1e-8)
    report(f"{tag}: error against the 1e-13 solution", err, 300 * rt)

# --- 3: ode23s ------------------------------------------------------------------------
def rober(t, y):
    return [-0.04 * y[0] + 1e4 * y[1] * y[2], 0.04 * y[0] - 1e4 * y[1] * y[2] - 3e7 * y[1] ** 2, 3e7 * y[1] ** 2]


STIFF = [
    ("fast decay onto cos t", lambda t, y: [-1000 * (y[0] - np.cos(t))], "fn t, y -> -1000 * (y - cos(t))",
     "fn t, y -> -1000", 0.0, 3.0, [0.0], np.linspace(0, 3, 31)),
    ("van der Pol, mu = 1000", lambda t, y: [y[1], 1000 * (1 - y[0] ** 2) * y[1] - y[0]],
     "fn t, y -> [y[2]; 1000 * (1 - y[1]^2) * y[2] - y[1]]",
     "fn t, y -> [0, 1; -2000 * y[1] * y[2] - 1, 1000 * (1 - y[1]^2)]", 0.0, 3000.0, [2.0, 0.0],
     np.array([0, 100, 400, 700, 1200, 1500, 2000, 2200, 3000.0])),
    ("Robertson", rober,
     "fn t, y -> [-0.04 * y[1] + 1e4 * y[2] * y[3]; 0.04 * y[1] - 1e4 * y[2] * y[3] - 3e7 * y[2]^2; 3e7 * y[2]^2]",
     "fn t, y -> [-0.04, 1e4 * y[3], 1e4 * y[2]; 0.04, -1e4 * y[3] - 6e7 * y[2], -1e4 * y[2]; 0, 6e7 * y[2], 0]",
     0.0, 400.0, [1.0, 0.0, 0.0], np.array([0, 0.4, 4, 40, 400.0])),
]
STOLS = [(1e-3, 1e-8), (1e-5, 1e-10)]
lines = ['load("ode");']
for k, (name, pf, cf, cj, t0, t1, y0, te) in enumerate(STIFF):
    lines.append(f"let f = {cf}; let jf = {cj}; let y0 = {vec(y0) if len(y0) > 1 else repr(y0[0])}; let te = {vec(te)};")
    for j, (rt, at) in enumerate(STOLS):
        for tag, extra in [("d", ""), ("j", ", jac = jf")]:
            lines.append(f'let s = ode23s(f, te, y0, {{rtol = {rt!r}, atol = {at!r}{extra}}}); writecsv("{TMP}/s{k}_{j}{tag}.csv", s.y); '
                         f'writecsv("{TMP}/n{k}_{j}{tag}.csv", [s.steps, s.rejected, s.evals]);')
cozy("\n".join(lines))
print("ode23s against Radau to 1e-12 (error relative to the size of each unknown):")
for k, (name, pf, cf, cj, t0, t1, y0, te) in enumerate(STIFF):
    ref = solve_ivp(pf, (t0, t1), y0, method="Radau", rtol=1e-12, atol=1e-14, t_eval=te)
    sc = np.max(np.abs(ref.y), axis=1)
    prev = None
    for j, (rt, at) in enumerate(STOLS):
        e = {}
        for tag in ("d", "j"):
            y = load(f"s{k}_{j}{tag}.csv")
            e[tag] = worst(np.max(np.abs(y - ref.y.T) / sc))
        steps = int(load(f"n{k}_{j}d.csv").ravel()[0])
        report(f"{name}, rtol {rt:g} ({steps} steps), exact Jacobian", e["d"], 100 * rt)
        report(f"{name}, rtol {rt:g}, opts.jac", e["j"], 100 * rt)
        if prev is not None:
            report(f"{name}: the error shrinks with the tolerance (ratio)", e["d"] / prev, 0.2)
        prev = e["d"]

# --- 4: a derivative through ode45 ---------------------------------------------------
def lv(p):
    return lambda t, y: [p * y[0] - y[0] * y[1], -3 * y[1] + y[0] * y[1]]


def end(p):
    return solve_ivp(lv(p), (0, 4), [10.0, 5.0], method="DOP853", rtol=1e-13, atol=1e-13).y[:, -1]


cozy(f'''load("ode");
let g = fn p -> ( let s = ode45(fn t, y -> [p * y[1] - y[1] * y[2]; -3 * y[2] + y[1] * y[2]], [0, 4], [10.0; 5.0], {{rtol = 1e-10, atol = 1e-12}}); s.y[numel(s.t), :] );
writecsv("{TMP}/sens.csv", dualeps(g(dual(1.5, 1))));''')
fd = (end(1.5 + 1e-5) - end(1.5 - 1e-5)) / 2e-5
got = load("sens.csv").ravel()
print("the derivative of a solution by a parameter of f, through ode45 by dual numbers:")
report("d y(4) / d p against a central difference of DOP853", worst(np.max(np.abs(got - fd) / (1 + np.abs(fd)))), 1e-6)

print("ref_ode:", "all agree" if not bad else f"{bad} line(s) DISAGREE")
sys.exit(1 if bad else 0)
