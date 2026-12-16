#!/usr/bin/env python3
"""Independent reference for the rank test of rectangular A \\ b (0.1.89).
Not run by `make test`: it needs numpy.

  1. A matrix with one column (tall) or one row (wide) that is a combination
     of the ones before it is REFUSED, and the refusal names that column or
     row. The dependence is made four ways (a random combination, a multiple
     of one, a plain sum, the dummy-variable trap), with the columns scaled
     from 1e-8 to 1e8.
  2. A matrix of full rank is ANSWERED. A tall one is checked by what
     defines least squares: the residual is orthogonal to every column
     (|a_j' r| against |a_j| |b|, which does not depend on how the columns
     are scaled; numpy's lstsq does, and was the less accurate of the two
     on columns scaled from 1e-6 to 1e6). Where the condition number is
     under 1e6 the answer is also compared with numpy's. A wide one is
     compared with numpy's minimum-norm solution. The set includes
     polynomial regressors to degree 12 and Hilbert matrices to 10 x 10.
  3. nan in the data is nan in the answer, not a refusal.
  4. (0.1.92) A matrix of LOW RANK is refused too: an integer product or a
     product of two random rectangles, of rank 1 to n - 1, tall and wide.
     Here the columns before the first dependent one can themselves be
     nearly dependent, and the diagonal of R, which is all part 1 needs,
     does not always show it: 12 of 7200 such matrices were answered by
     0.1.91. The refusal must name a column (a row, when wide) that exists.

    python3 tests/ref_lstsq.py

Drives ./cozy (or $COZY); the verdict is the exit code.
"""
import os
import re
import subprocess
import sys
import tempfile

import numpy as np

COZY = os.environ.get("COZY", "./cozy")
TMP = tempfile.mkdtemp(prefix="ref-lstsq-")
rng = np.random.default_rng(20261216)


def lit(M):
    M = np.atleast_2d(M)
    return "[" + "; ".join(", ".join("nan" if np.isnan(z) else repr(float(z)) for z in row) for row in M) + "]"


def run(cases):
    """cases: list of (A, b). Returns a list of ("ok", x) or ("err", message)."""
    lines = []
    for i, (A, b) in enumerate(cases):
        fn = os.path.join(TMP, f"x{i}.csv")
        lines.append(f"let r = try(fn -> {lit(A)} \\ {lit(b)});")
        lines.append(f'if r.ok then (writecsv("{fn}", r.value); print("@{i} ok")) else print("@{i} err {{}}", r.error) end;')
    path = os.path.join(TMP, "s.cz")
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")
    r = subprocess.run([COZY, "-q", path], capture_output=True, text=True, timeout=900)
    if r.returncode != 0 or r.stderr.strip():
        sys.exit("ref_lstsq: cozy failed\n" + r.stderr[:2000])
    out = {}
    for ln in r.stdout.splitlines():
        m = re.match(r"@(\d+) (ok|err)(.*)", ln)
        if m:
            i = int(m.group(1))
            if m.group(2) == "ok":
                out[i] = ("ok", np.atleast_2d(np.genfromtxt(os.path.join(TMP, f"x{i}.csv"), delimiter=",")))
            else:
                out[i] = ("err", m.group(3).strip())
    if len(out) != len(cases):
        sys.exit(f"ref_lstsq: {len(out)} answers for {len(cases)} cases")
    return [out[i] for i in range(len(cases))]


bad = 0
# ---- 1. deficient: refused, and the right column or row named ------------
cases, want = [], []
for trial in range(600):
    m = int(rng.integers(6, 120))
    n = int(rng.integers(2, min(m - 1, 14) + 1))
    A = rng.standard_normal((m, n)) * 10.0 ** rng.integers(-8, 9, size=n)
    k = int(rng.integers(1, n))
    kind = trial % 4
    if kind == 0:
        A[:, k] = A[:, :k] @ rng.standard_normal(k)
    elif kind == 1:
        A[:, k] = A[:, int(rng.integers(0, k))] * 3.7
    elif kind == 2:
        g = rng.integers(0, 3, size=m)
        g[:3] = [0, 1, 2]
        A = np.column_stack([np.ones(m)] + [(g == j) * 1.0 for j in range(3)])
        k = 3
    else:
        A[:, k] = A[:, :k].sum(axis=1)
    wide = trial % 8 >= 4
    if wide:
        cases.append((A.T.copy(), rng.standard_normal((A.shape[1], 1))))
        want.append(f"row {k + 1} is a combination of the rows above it")
    else:
        cases.append((A, rng.standard_normal((m, 1))))
        want.append(f"column {k + 1} is a combination of the columns before it")
res = run(cases)
n_ref = 0
for (A, b), w, (st, v) in zip(cases, want, res):
    if st != "err" or w not in v:
        bad += 1
        if bad <= 5:
            print(f"  DEFICIENT {A.shape}: wanted a refusal naming '{w}', got {st} {str(v)[:120]}")
    else:
        n_ref += 1
print(f"ref_lstsq: {n_ref} of {len(cases)} deficient matrices refused, the dependent column or row named")
if len(cases) < 500:
    sys.exit("ref_lstsq: too few deficient cases generated")

# ---- 2. full rank: answered, and right -------------------------------------
cases = []
for trial in range(300):
    m = int(rng.integers(2, 80))
    n = int(rng.integers(1, 12))
    if m == n:
        m += 1
    A = rng.standard_normal((m, n))
    if m > n:
        A = A * 10.0 ** rng.integers(-6, 7, size=n)
    cases.append((A, rng.standard_normal((m, int(rng.integers(1, 3))))))
for deg in range(2, 13):
    for m in (20, 200):
        x = np.linspace(0, 1, m)
        cases.append((np.vander(x, deg + 1, increasing=True), np.cos(3 * x).reshape(-1, 1)))
for n in range(3, 11):
    H = 1.0 / (np.arange(1, n + 1)[:, None] + np.arange(n)[None, :])
    cases.append((np.vstack([H, H[:2] * 1.5]), np.ones((n + 2, 1))))
res = run(cases)
n_ok, n_np, worst, worst_ill, worst_np = 0, 0, 0.0, 0.0, 0.0
for (A, b), (st, v) in zip(cases, res):
    if st != "ok":
        bad += 1
        print(f"  FULL RANK {A.shape} cond {np.linalg.cond(A):.3g}: refused: {v[:100]}")
        continue
    v = v.reshape(A.shape[1], b.shape[1])
    cond = np.linalg.cond(A)
    if A.shape[0] > A.shape[1]:
        r = b - A @ v
        err = np.max(np.abs(A.T @ r) / (np.linalg.norm(A, axis=0)[:, None] * np.linalg.norm(b, axis=0)[None, :]))
        # with its columns scaled to length 1 the matrix may still be nearly
        # dependent (polynomials, Hilbert): there the projection itself is
        # determined to cond * eps, and the test is only that it is close
        ill = np.linalg.cond(A / np.linalg.norm(A, axis=0)) >= 1e6
        ok = err <= (1e-6 if ill else 1e-11)
        if ok and ill:
            worst_ill = max(worst_ill, err)
            err = 0.0
    else:
        ref = np.linalg.lstsq(A, b, rcond=None)[0]
        err = np.max(np.abs(v - ref)) / np.max(np.abs(ref))
        ok = err <= 1e-9
    if ok and cond < 1e6:
        ref = np.linalg.lstsq(A, b, rcond=None)[0]
        e2 = np.max(np.abs(v - ref)) / np.max(np.abs(ref))
        n_np += 1
        worst_np = max(worst_np, e2)
        ok = e2 <= 1e-8
        err = max(err, e2) if not ok else err
    if not ok:
        bad += 1
        if bad <= 10:
            print(f"  FULL RANK {A.shape} cond {cond:.3g}: off by {err:.3g}")
    else:
        n_ok += 1
        worst = max(worst, err)
print(f"ref_lstsq: {n_ok} of {len(cases)} full-rank systems answered and right (worst {worst:.2g}; "
      f"nearly dependent ones {worst_ill:.2g}); {n_np} also against numpy (worst {worst_np:.2g})")
if n_np < 50:
    sys.exit("ref_lstsq: too few comparisons with numpy")

# ---- 3. nan stays nan -----------------------------------------------------
A = rng.standard_normal((6, 3))
A[2, 1] = np.nan
res = run([(A, np.ones((6, 1)))])
if res[0][0] != "ok" or not np.all(np.isnan(res[0][1])):
    bad += 1
    print("  NAN: wanted nan in every coefficient, got", res[0])
else:
    print("ref_lstsq: nan in the data is nan in the answer")

# ---- 4. low rank: refused ---------------------------------------------------
cases, shapes = [], []
for (m, n) in ((4, 3), (6, 3), (8, 4), (10, 5), (20, 8), (40, 12), (3, 4), (3, 6), (4, 8), (5, 10), (8, 20)):
    for kind in ("int", "prod"):
        for _ in range(180):
            small = min(m, n)
            r = int(rng.integers(1, small))
            if kind == "int":
                A = (rng.integers(-9, 10, (m, r)) @ rng.integers(-9, 10, (r, n))).astype(float)
            else:
                A = rng.standard_normal((m, r)) @ rng.standard_normal((r, n))
            cases.append((A, rng.standard_normal((m, 1))))
            shapes.append((m, n))
res = run(cases)
low = 0
for (m, n), (st, x) in zip(shapes, res):
    what, most = ("column", n) if m > n else ("row", m)
    mm = re.search(rf"{what} (\d+) is ", x) if st == "err" else None
    if st != "err" or "rank-deficient" not in x:
        bad += 1
        print(f"  DISAGREE: {m} x {n} of low rank was answered")
    elif not mm or not 1 <= int(mm.group(1)) <= most:
        bad += 1
        print(f"  DISAGREE: {m} x {n} of low rank: the refusal names no {what} that exists: {x[:100]}")
    else:
        low += 1
print(f"ref_lstsq: {low} of {len(res)} matrices of low rank refused, a column or row named")
if len(res) < 3000:
    bad += 1
    print("  DISAGREE: fewer low-rank cases than were meant")

if bad:
    sys.exit(f"ref_lstsq: {bad} FAILURES")
print("ref_lstsq: all agree")
