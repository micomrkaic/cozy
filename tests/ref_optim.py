#!/usr/bin/env python3
"""ref_optim.py: minimize and minimize_newton reach the minimum, and say so.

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

Needs numpy and statsmodels. Exit 1 on any disagreement."""
import os
import re
import subprocess
import sys
import tempfile
import warnings

import numpy as np
import statsmodels.api as sm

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
LIMIT = {"minimize": 40, "minimize_newton": 12}         # measured: 22 and 7; the functions' own limits are 500 and 100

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

for what in sorted(made):
    print(f"  {what:<58} {made[what]:>4} checks, worst {worst[what]:.3g}")
floors = {"minimize: iterations (probit)": 100, "minimize_newton: iterations (poisson)": 100,
          "minimize: distance from the minimum (a quadratic on 1e9)": 1}
for what, floor in floors.items():
    if made.get(what, 0) < floor:
        bad += 1
        print(f"  DISAGREE: only {made.get(what, 0)} checks of '{what}' were made; {floor} were meant")
print("ref_optim: " + ("all agree" if bad == 0 else f"{bad} DISAGREE"))
sys.exit(1 if bad else 0)
