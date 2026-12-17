#!/usr/bin/env python3
"""ref_optim.py: the minimizers of optim.cz reach the minimum, and say so.

0.2.2. The two searches in optim.cz judged every step by the fall of the
function. Within rounding of a minimum the function cannot show one, and
16 of the 300 likelihoods below ran out of iterations (500 and 100) with
the gradient just above the tolerance. This script holds the fix:

  1. 300 likelihoods (probit, logit, Poisson; 100 to 800 observations, 2 to
     5 parameters): both functions report converged, within an iteration
     count far below the limit, at the estimates statsmodels' Newton method
     finds with its tolerance at 1e-12.
  2. Functions that are not likelihoods, with known minima: Rosenbrock, a
     quadratic on top of a large constant (where a difference of function
     values is ALL noise), a badly scaled quadratic, a quartic with a flat
     bottom.

  3. minimize_box (0.2.8): 480 bounded quadratics with exact answers, at four
     scalings of f; 60 likelihoods with bounded coefficients, judged by the
     conditions of a minimum in a box; named cases.
  4. minimize_con (0.2.8): 360 quadratics under equalities and inequalities
     and 80 portfolios, against exact answers found by trying every active
     set; on the augmented Lagrangian or on SLSQP, whichever the build has.

Needs numpy, scipy and statsmodels. Exit 1 on any disagreement."""
import itertools
import os
import re
import subprocess
import sys
import tempfile
import warnings

import numpy as np
import statsmodels.api as sm
from scipy.optimize import lsq_linear

COZY = os.environ.get("COZY", "./cozy")
TMP = tempfile.mkdtemp(prefix="ref-optim-")
rng = np.random.default_rng(int(os.environ.get("REF_SEED", "20261218")))     # any seed must agree (PLAYBOOK, "one seed, one machine")
warnings.simplefilter("ignore")


def lit(M):
    M = np.atleast_2d(np.asarray(M, dtype=float))
    return "[" + "; ".join(", ".join(repr(float(z)) for z in row) for row in M) + "]"


def run(jobs):
    """jobs: list of (setup, {name: expression}). Returns a list of {name: array}; an error stops everything."""
    lines = ['load("optim"); load("dist");',
             'let ref_out = fn v -> if numel(v) == 1 then zeros(1, 1) + v else 1.0 * v end;']
    for i, (setup, outs) in enumerate(jobs):
        lines.append(setup + ";")
        for name, expr in outs.items():
            lines.append(f'writecsv("{TMP}/j{i}_{name}.csv", ref_out({expr}));')
        lines.append(f'print("@{i}");')
    path = os.path.join(TMP, "s.cz")
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")
    r = subprocess.run([COZY, "-q", path], capture_output=True, text=True, timeout=1800)
    done = set(int(m) for m in re.findall(r"@(\d+)", r.stdout))
    if r.returncode != 0 or r.stderr.strip() or len(done) != len(jobs):
        said = (r.stderr or r.stdout)
        sys.exit("ref_optim: cozy failed\n" + said[:600] + "\n...\n" + said[-300:])
    return [{name: np.genfromtxt(f"{TMP}/j{i}_{name}.csv", delimiter=",", ndmin=2) for name in outs}
            for i, (_, outs) in enumerate(jobs)]


bad = 0
made = {}
worst = {}


def complain(msg):
    global bad
    bad += 1
    if bad <= 25:
        print("  DISAGREE: " + msg)


def note(what, value):
    made[what] = made.get(what, 0) + 1
    worst[what] = max(worst.get(what, 0.0), float(value))


OUTS = {"bx": "a.x", "bc": "float(a.converged)", "bi": "a.iters", "bf": "a.fx",
        "nx": "c.x", "nc": "float(c.converged)", "ni": "c.iters", "nf": "c.fx"}
LIMIT = {"minimize": 40, "minimize_newton": 12}         # measured, seeds 1 to 12: 30 and 8; the functions' own limits are 500 and 100

# ---- 1. likelihoods ---------------------------------------------------------------
jobs, refs = [], []
for trial in range(300):
    kind = ("probit", "logit", "poisson")[trial % 3]
    n = int(rng.integers(100, 800))
    k = int(rng.integers(2, 6))
    X = np.column_stack([np.ones(n), rng.standard_normal((n, k - 1))])
    beta = 0.6 * rng.standard_normal(k)
    if kind == "poisson":
        y = rng.poisson(np.exp(X @ beta)).astype(float)
        nll = "-sum(y .* (X * th) - exp(X * th))"
    elif kind == "probit":
        y = (X @ beta + rng.standard_normal(n) > 0).astype(float)
        nll = "(let q = 2 * y - 1; -sum(log(norm.cdf(q .* (X * th), 0, 1))))"
    else:
        y = (rng.uniform(size=n) < 1 / (1 + np.exp(-X @ beta))).astype(float)
        nll = "(let xb = X * th; -sum(y .* xb - log(1 + exp(xb))))"
    setup = (f"let y = {lit(y[:, None])}; let X = {lit(X)}; let f = fn th -> {nll}; "
             f"let a = minimize(f, zeros({k}, 1)); let c = minimize_newton(f, zeros({k}, 1))")
    jobs.append((setup, OUTS))
    refs.append((kind, X, y))
for (kind, X, y), out in zip(refs, run(jobs)):
    model = {"probit": sm.Probit, "logit": sm.Logit, "poisson": sm.Poisson}[kind](y, X)
    m = model.fit(disp=0, method="newton", tol=1e-12, maxiter=200)
    truth = np.asarray(m.params)
    for name, x, conv, iters in (("minimize", out["bx"], out["bc"], out["bi"]),
                                 ("minimize_newton", out["nx"], out["nc"], out["ni"])):
        err = float(np.max(np.abs(x.ravel() - truth))) / (1 + float(np.max(np.abs(truth))))
        note(f"{name}: distance from the estimates ({kind})", err)
        note(f"{name}: iterations ({kind})", iters.item())
        if not conv.item() == 1:
            complain(f"{name} ({kind}, n = {len(y)}): not converged after {int(iters.item())} iterations")
        if not iters.item() <= LIMIT[name]:
            complain(f"{name} ({kind}, n = {len(y)}): {int(iters.item())} iterations; {LIMIT[name]} is the most expected")
        if not err <= 2e-6:
            complain(f"{name} ({kind}, n = {len(y)}): {err:.1e} from the estimates")

# ---- 2. other functions, known minima ------------------------------------------------
cases = [
    ("Rosenbrock", "fn x -> (1 - x[1])^2 + 100 * (x[2] - x[1]^2)^2", [-1.2, 1.0], [1.0, 1.0], 1e-6),
    ("a quadratic on 1e9", "fn x -> 1e9 + (x[1] - 3)^2 + 2 * (x[2] + 1)^2", [0.0, 0.0], [3.0, -1.0], 1e-6),
    ("a quadratic on -1e12", "fn x -> -1e12 + 5 * (x[1] - 0.25)^2 + (x[2] - 7)^2 + (x[1] - 0.25) * (x[2] - 7)",
     [10.0, -10.0], [0.25, 7.0], 1e-6),
    ("a badly scaled quadratic", "fn x -> 1e6 * (x[1] - 1)^2 + 1e-2 * (x[2] - 2)^2", [0.0, 0.0], [1.0, 2.0], 1e-4),
    ("a quartic with a flat bottom", "fn x -> (x[1] - 2)^4 + (x[2] + 1)^2", [0.0, 0.0], [2.0, -1.0], 3e-2),
    ("log-sum-exp", "fn x -> log(exp(x[1] - 1) + exp(1 - x[1]) + exp(x[2]) + exp(-x[2]))", [3.0, -2.0], [1.0, 0.0], 1e-6),
]
jobs = [(f"let f = {f}; let a = minimize(f, {lit(np.array(x0)[:, None])}); "
         f"let c = minimize_newton(f, {lit(np.array(x0)[:, None])})", OUTS) for _, f, x0, _, _ in cases]
for (name, _, _, xs, tol), out in zip(cases, run(jobs)):
    for who, x, conv, iters in (("minimize", out["bx"], out["bc"], out["bi"]),
                                ("minimize_newton", out["nx"], out["nc"], out["ni"])):
        err = float(np.max(np.abs(x.ravel() - np.array(xs))))
        note(f"{who}: distance from the minimum ({name})", err)
        if not conv.item() == 1:
            complain(f"{who} on {name}: not converged after {int(iters.item())} iterations")
        if not err <= tol:
            complain(f"{who} on {name}: {err:.1e} from the minimum (allowed {tol:.0e})")

# ---- 3. minimize_box (0.2.8) ------------------------------------------------------------
# Until 0.2.8 minimize_box was projected steepest descent, and with a bound active it stopped short: of the
# 120 plain quadratics below it converged on 11, and left the others up to 3.4e-2 from the minimum after
# 2000 iterations. The answers here are exact (bounded least squares, scipy's BVLS) or are judged by the
# conditions of a minimum in a box, evaluated in numpy: no gradient component may point into the box.
BOX = {"x": "a.x", "c": "float(a.converged)", "i": "a.iters"}
BOX_LIMIT = 80                                           # measured, seeds 1 to 12: 51; the function's own limit is 2000
BOX_BIG_LIMIT = 400                                      # 20 to 40 variables, a third of them on bounds: measured 180


def box_judge(what, out, truth, lb, ub, tol, limit=BOX_LIMIT):
    x = out["x"].ravel()
    err = float(np.max(np.abs(x - truth))) / (1 + float(np.max(np.abs(truth))))
    note(f"minimize_box: distance from the minimum ({what})", err)
    note(f"minimize_box: iterations ({what})", out["i"].item())
    if np.any(x < lb) or np.any(x > ub):
        complain(f"minimize_box ({what}): the answer is outside the box")
    if not out["c"].item() == 1:
        complain(f"minimize_box ({what}): not converged after {int(out['i'].item())} iterations, {err:.1e} from the minimum")
    if not out["i"].item() <= limit:
        complain(f"minimize_box ({what}): {int(out['i'].item())} iterations; {limit} is the most expected")
    if not err <= tol:
        complain(f"minimize_box ({what}): {err:.1e} from the minimum (allowed {tol:.0e})")


jobs, refs = [], []
for trial in range(120):
    n = int(rng.integers(2, 7)) if trial < 100 else int(rng.integers(20, 41))
    cond = 10.0 ** rng.uniform(0, 3)
    Q, _ = np.linalg.qr(rng.standard_normal((n, n)))
    A = Q @ np.diag(np.geomspace(1, cond, n)) @ Q.T
    A = (A + A.T) / 2
    xs = rng.standard_normal(n) * 2
    b = A @ xs
    lb = xs - rng.uniform(-1, 2, n)                      # about a third of the bounds cut the free minimum off
    ub = lb + rng.uniform(0.5, 3, n)
    if trial % 10 == 0:
        ub[0] = lb[0]                                    # a variable with no room
    if trial % 10 == 1:
        lb[:] = -np.inf                                  # one-sided
    if trial % 10 == 2:
        lb[:] = -np.inf
        ub[:] = np.inf                                   # no box at all
    x0 = np.clip(rng.standard_normal(n), lb, ub)
    L = np.linalg.cholesky(A)
    truth = lsq_linear(L.T, np.linalg.solve(L, b), bounds=(lb, np.maximum(ub, lb + 1e-300)), method="bvls", tol=1e-15).x \
        if trial % 10 != 0 else None
    if truth is None:                                    # BVLS wants room in every variable: solve the others
        keep = np.arange(1, n)
        rhs = b[keep] - A[keep, 0] * lb[0]
        Lk = np.linalg.cholesky(A[np.ix_(keep, keep)])
        sub = lsq_linear(Lk.T, np.linalg.solve(Lk, rhs), bounds=(lb[keep], ub[keep]), method="bvls", tol=1e-15).x
        truth = np.concatenate([[lb[0]], sub])
    for tag, scale, shift in (("plain", 1.0, 0.0), ("on 1e9", 1.0, 1e9), ("times 1e6", 1e6, 0.0), ("times 1e-6", 1e-6, 0.0)):
        f = f"fn x -> {shift!r} + {scale!r} * (0.5 * sum(x .* (A * x)) - sum(bb .* x))"
        cz = lambda v: lit(v[:, None])                                             # noqa: E731
        jobs.append((f"let A = {lit(A)}; let bb = {lit(b[:, None])}; "
                     f"let a = minimize_box({f}, {cz(x0)}, {cz(lb)}, {cz(ub)})", BOX))
        refs.append((tag if n < 20 else tag + ", 20 to 40 variables", truth, lb, ub))
for (tag, truth, lb, ub), out in zip(refs, run(jobs)):
    # times 1e-6: the tolerance's absolute part (1e-8) is what stops the search, 1e-2 of the gradient's scale.
    # 20 to 40 variables: the gradient at x0 is in the thousands, and the tolerance is relative to it
    big = "variables" in tag
    box_judge(f"quadratic, {tag}", out, truth, lb, ub, 5e-2 if "times 1e-6" in tag else 2e-5 if big else 1e-6,
              BOX_BIG_LIMIT if big else BOX_LIMIT)

# likelihoods with bounded coefficients: judged by the conditions of a minimum, in numpy
jobs, refs = [], []
for trial in range(60):
    kind = ("logit", "poisson")[trial % 2]
    n = int(rng.integers(100, 600))
    k = int(rng.integers(2, 6))
    X = np.column_stack([np.ones(n), rng.standard_normal((n, k - 1))])
    beta = 0.8 * rng.standard_normal(k)
    if kind == "poisson":
        y = rng.poisson(np.exp(X @ beta)).astype(float)
        nll = "-sum(y .* (X * th) - exp(X * th))"
        gradient = lambda th, X=X, y=y: -X.T @ (y - np.exp(X @ th))                # noqa: E731
    else:
        y = (rng.uniform(size=n) < 1 / (1 + np.exp(-X @ beta))).astype(float)
        nll = "(let xb = X * th; -sum(y .* xb - log(1 + exp(xb))))"
        gradient = lambda th, X=X, y=y: -X.T @ (y - 1 / (1 + np.exp(-X @ th)))     # noqa: E731
    lb = -rng.uniform(0.05, 1.0, k)
    ub = rng.uniform(0.05, 1.0, k)
    jobs.append((f"let y = {lit(y[:, None])}; let X = {lit(X)}; let f = fn th -> {nll}; "
                 f"let a = minimize_box(f, zeros({k}, 1), {lit(lb[:, None])}, {lit(ub[:, None])})", BOX))
    refs.append((kind, gradient, lb, ub, n))
active = 0
for (kind, gradient, lb, ub, n), out in zip(refs, run(jobs)):
    x = out["x"].ravel()
    g = gradient(x)
    inward = g * ~(((x <= lb) & (g > 0)) | ((x >= ub) & (g < 0)))                  # what may still lower f inside the box
    kkt = float(np.linalg.norm(inward)) / (1 + float(np.linalg.norm(gradient(np.zeros_like(x)))))
    active += int(np.sum((x <= lb) | (x >= ub)))
    note(f"minimize_box: gradient left pointing into the box ({kind})", kkt)
    note(f"minimize_box: iterations ({kind})", out["i"].item())
    if np.any(x < lb) or np.any(x > ub):
        complain(f"minimize_box ({kind}): the answer is outside the box")
    if not out["c"].item() == 1:
        complain(f"minimize_box ({kind}, n = {n}): not converged after {int(out['i'].item())} iterations")
    if not out["i"].item() <= BOX_LIMIT:
        complain(f"minimize_box ({kind}, n = {n}): {int(out['i'].item())} iterations; {BOX_LIMIT} is the most expected")
    # the test is 1e-8 and is met (measured, seeds 1 to 12: 1.0e-8 at worst). Without the step accepted on the
    # gradient when f cannot show a fall, the search ends on "no step, and f is flat" short of it: 5.2e-8 here
    if not kkt <= 3e-8:
        complain(f"minimize_box ({kind}, n = {n}): a gradient of {kkt:.1e} (relative) still points into the box")
note("minimize_box: bounds active at the answers (likelihoods)", active)
if active < 40:
    complain(f"only {active} bounds were active at the likelihoods' answers: the cases do not test the bounds")

# named cases
inf = np.inf
cases = [
    ("Rosenbrock, minimum inside", "fn x -> (1 - x[1])^2 + 100 * (x[2] - x[1]^2)^2", [-1.2, 1.0], [-2, -2], [2, 2], [1.0, 1.0], 1e-6, 80),
    ("Rosenbrock, minimum on a bound", "fn x -> (1 - x[1])^2 + 100 * (x[2] - x[1]^2)^2", [-1.2, 1.0], [-1.5, -1], [0.5, 2], [0.5, 0.25], 1e-6, 80),
    ("the minimum is the starting corner", "fn x -> sum(x) + sum(x .* x)", [0.0, 0.0, 0.0], [0, 0, 0], [1, 1, 1], [0.0, 0.0, 0.0], 1e-12, 0),
    ("the minimum is the far corner", "fn x -> -sum(x) + 0.1 * sum(x .* x)", [0.0, 0.0, 0.0], [0, 0, 0], [1, 2, 3], [1.0, 2.0, 3.0], 1e-12, 10),
    ("started at the minimum, inside", "fn x -> (x[1] - 0.5)^2 + (x[2] + 0.25)^2", [0.5, -0.25], [-1, -1], [1, 1], [0.5, -0.25], 1e-12, 0),
    ("a zero gradient on a bound", "fn x -> (x[1] - 1)^2 + (x[2] - 2)^2", [0.3, 0.3], [0, 0], [1, 5], [1.0, 2.0], 1e-7, 20),
    ("condition 1e6", "fn x -> 1e6 * (x[1] - 1)^2 + (x[2] - 2)^2 + (x[1] - 1) * (x[2] - 2)", [0.0, 0.0], [-5, -5], [5, 1.5], [1 + 0.25e-6, 1.5], 1e-6, 40),
    ("no bounds: Rosenbrock", "fn x -> (1 - x[1])^2 + 100 * (x[2] - x[1]^2)^2", [-1.2, 1.0], [-inf, -inf], [inf, inf], [1.0, 1.0], 1e-6, 80),
    ("a quartic with a flat bottom on a bound", "fn x -> (x[1] - 2)^4 + (x[2] + 1)^2", [0.0, 0.0], [-3, 0], [3, 3], [2.0, 0.0], 3e-2, 80),
    ("log barrier near a bound", "fn x -> -log(x[1]) - log(2 - x[1]) + (x[2] - 3)^2 + x[1]", [0.5, 0.0], [1e-9, -1], [2 - 1e-9, 2], [2 - 2 ** 0.5, 2.0], 1e-6, 40),
]
jobs = [(f"let a = minimize_box({f}, {lit(np.array(x0, float)[:, None])}, {lit(np.array(lo, float)[:, None])}, "
         f"{lit(np.array(hi, float)[:, None])})", BOX) for _, f, x0, lo, hi, _, _, _ in cases]
for (name, _, _, lo, hi, xs, tol, limit), out in zip(cases, run(jobs)):
    box_judge(name, out, np.array(xs, float), np.array(lo, float), np.array(hi, float), tol, limit)

# a jump in f across the path: no step is found, f is not flat, and converged says so
out = run([("let a = minimize_box(fn x -> if real(x[1]) < 1 then (x[1] - 3)^2 else 100 + (x[1] - 3)^2 end, [0.0], [-5.0], [5.0])", BOX)])[0]
note("minimize_box: iterations (a jump in f)", out["i"].item())
if out["c"].item() == 1 or out["i"].item() > 60:
    complain(f"minimize_box across a jump in f: converged = {out['c'].item()}, {int(out['i'].item())} iterations")

# ---- 4. minimize_con (0.2.8) ------------------------------------------------------------
# Until 0.2.8 the augmented Lagrangian started its penalty at 100 whatever f's size, and the SLSQP path gave
# NLopt f as written. A portfolio's variance (entries in the 1e-4s) was lost under the penalty: 15 of the 40
# minimum-variance portfolios below came back "converged" further than 1e-4 from the exact weights, the
# worst by 0.026. The answers here are exact: every set of active constraints is tried, and the one that satisfies
# the conditions of a minimum is kept. (scipy's SLSQP, tried first as the reference, was itself off by
# 0.23 on these portfolios.)
with open(os.path.join(TMP, "backend.cz"), "w") as fh:
    fh.write('print("{}", buildinfo().optim)\n')
BACKEND = subprocess.run([COZY, "-q", os.path.join(TMP, "backend.cz")], capture_output=True, text=True).stdout.strip()
if BACKEND not in ("nlopt", "none"):
    sys.exit(f"ref_optim: buildinfo().optim is '{BACKEND}', neither nlopt nor none")
SLSQP = BACKEND == "nlopt"
CON = {"x": "a.x", "c": "float(a.converged)", "i": "a.iters"}


def qp_exact(A, b, C, d, E, e):
    """min 0.5 x'Ax - b'x, Cx <= d, Ex = e, A positive definite: by trying every active set."""
    n, m = len(b), len(d)
    best = None
    for r in range(m + 1):
        for W in itertools.combinations(range(m), r):
            G = np.vstack([C[list(W)], E]) if len(W) + len(e) else np.zeros((0, n))
            h = np.concatenate([d[list(W)], e])
            k = len(h)
            if k > n or (k and np.linalg.matrix_rank(G) < k):
                continue
            K = np.block([[A, G.T], [G, np.zeros((k, k))]])
            sol = np.linalg.solve(K, np.concatenate([b, h]))
            x, lam = sol[:n], sol[n:n + len(W)]
            size = 1 + np.abs(d).max() if m else 1.0
            if (m == 0 or np.all(C @ x <= d + 1e-10 * size)) and np.all(lam >= -1e-10 * (1 + np.abs(sol[n:]).max() if k else 1)):
                val = 0.5 * x @ A @ x - b @ x
                if best is None or val < best[0]:
                    best = (val, x)
    return None if best is None else best[1]


jobs, refs = [], []
for trial in range(90):
    n = int(rng.integers(2, 7))
    cond = 10.0 ** rng.uniform(0, 2)
    Q, _ = np.linalg.qr(rng.standard_normal((n, n)))
    A = Q @ np.diag(np.geomspace(1, cond, n)) @ Q.T
    A = (A + A.T) / 2
    b = A @ (rng.standard_normal(n) * 2)
    kind = ("equalities", "inequalities", "both")[trial % 3]
    m = int(rng.integers(1, n))
    C = rng.standard_normal((m, n))
    d = rng.standard_normal(m)
    E = rng.standard_normal((1, n))
    e = rng.standard_normal(1)
    x0 = rng.standard_normal(n)
    if kind == "equalities":
        truth = qp_exact(A, b, np.zeros((0, n)), np.zeros(0), C, d)
        cons, setup = "{eq = fn x -> CC * x - dd}", ""
    elif kind == "inequalities":
        truth = qp_exact(A, b, C, d, np.zeros((0, n)), np.zeros(0))
        cons, setup = "{ineq = fn x -> CC * x - dd}", ""
    else:
        if m + 1 > n:
            C, d, m = C[:n - 1], d[:n - 1], n - 1
        truth = qp_exact(A, b, C, d, E, e)
        cons, setup = "{ineq = fn x -> CC * x - dd, eq = fn x -> EE * x - ee}", f"let EE = {lit(E)}; let ee = {lit(e[:, None])}; "
    if truth is None:
        continue                                                              # no feasible point
    for tag, scale, shift in (("plain", 1.0, 0.0), ("on 1e9", 1.0, 1e9), ("times 1e6", 1e6, 0.0), ("times 1e-6", 1e-6, 0.0)):
        f = f"fn x -> {shift!r} + {scale!r} * (0.5 * sum(x .* (A * x)) - sum(bb .* x))"
        jobs.append((f"let A = {lit(A)}; let bb = {lit(b[:, None])}; let CC = {lit(C)}; let dd = {lit(d[:, None])}; " + setup +
                     f"let a = minimize_con({f}, {lit(x0[:, None])}, {cons})", CON))
        refs.append((f"{kind}, {tag}", truth))

# portfolios on daily returns: variances in the 1e-4s, weights that sum to 1 and are not negative
for trial in range(40):
    n = int(rng.integers(3, 9))
    vol = rng.uniform(0.005, 0.03, n)
    S = np.outer(vol, vol) * np.corrcoef(rng.standard_normal((n, 3 * n)))
    mu = rng.uniform(0.0001, 0.001, n)
    for tag, f, Qm, c in (("minimum variance", "fn w -> sum(w .* (S * w))", 2 * S, np.zeros(n)),
                          ("mean and variance", "fn w -> 2.5 * sum(w .* (S * w)) - sum(mu .* w)", 5 * S, mu)):
        truth = qp_exact(Qm, c, -np.eye(n), np.zeros(n), np.ones((1, n)), np.ones(1))
        jobs.append((f"let S = {lit(S)}; let mu = {lit(mu[:, None])}; "
                     f"let a = minimize_con({f}, {lit(np.ones((n, 1)) / n)}, {{eq = fn w -> [sum(w) - 1], ineq = fn w -> -w}})", CON))
        refs.append((f"portfolio, {tag}", truth))

# measured, seeds 1 to 12. The augmented Lagrangian: 7.5e-6 from the minimum at worst, 389 iterations. SLSQP:
# 3.8e-8 and 49, and with 1e9 on f 2.4e-4 and its limit of 20000 evaluations
CON_LIMIT = 800
for (what, truth), out in zip(refs, run(jobs)):
    x = out["x"].ravel()
    err = float(np.max(np.abs(x - truth))) / (1 + float(np.max(np.abs(truth))))
    note(f"minimize_con: distance from the minimum ({what})", err)
    note(f"minimize_con: iterations ({what})", out["i"].item())
    # a constant of 1e9 on f leaves 1e-7 of noise in its value. SLSQP judges steps by that value: it answers to
    # about 1e-4 there, and sometimes gives up after 20000 evaluations saying so (KNOWN_LIMITATIONS)
    noisy = SLSQP and "on 1e9" in what
    if not noisy:
        if not out["c"].item() == 1:
            complain(f"minimize_con ({what}): not converged after {int(out['i'].item())} iterations, {err:.1e} from the minimum")
        if not out["i"].item() <= CON_LIMIT:
            complain(f"minimize_con ({what}): {int(out['i'].item())} iterations; {CON_LIMIT} is the most expected")
    if not err <= (2e-3 if noisy else 1e-4):
        complain(f"minimize_con ({what}): {err:.1e} from the minimum (allowed {2e-3 if noisy else 1e-4:.0e})")

for what in sorted(made):
    print(f"  {what:<58} {made[what]:>4} checks, worst {worst[what]:.3g}")
floors = {"minimize: iterations (probit)": 100, "minimize_newton: iterations (poisson)": 100,
          "minimize: distance from the minimum (a quadratic on 1e9)": 1,
          "minimize_box: iterations (quadratic, plain)": 100, "minimize_box: iterations (quadratic, times 1e6)": 100,
          "minimize_box: iterations (quadratic, plain, 20 to 40 variables)": 20,
          "minimize_box: iterations (logit)": 30, "minimize_box: iterations (poisson)": 30,
          "minimize_box: iterations (Rosenbrock, minimum on a bound)": 1, "minimize_box: iterations (a jump in f)": 1,
          "minimize_con: iterations (equalities, times 1e-6)": 25, "minimize_con: iterations (inequalities, times 1e6)": 20,
          "minimize_con: iterations (both, on 1e9)": 20, "minimize_con: iterations (portfolio, minimum variance)": 40,
          "minimize_con: iterations (portfolio, mean and variance)": 40}
for what, floor in floors.items():
    if made.get(what, 0) < floor:
        bad += 1
        print(f"  DISAGREE: only {made.get(what, 0)} checks of '{what}' were made; {floor} were meant")
print("ref_optim: " + ("all agree" if bad == 0 else f"{bad} DISAGREE"))
sys.exit(1 if bad else 0)
