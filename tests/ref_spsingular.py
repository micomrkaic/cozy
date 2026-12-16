#!/usr/bin/env python3
"""ref_spsingular.py: the sparse solve refuses what is singular to working precision (0.2.5).

The rule is the dense one (design entry 45), and the dense solve is the reference: every
matrix here goes to Cozy twice, as S \\ b and as dense(S) \\ b.

  1. Singular before rounding, made four ways (a column that is a combination of two
     others; a singular tridiagonal matrix with its rows and columns rescaled; the same
     on a grid; a low-rank correction of a banded matrix): the sparse solve refuses
     nearly every one the dense solve refuses, and names a column.
  2. Regular (banded, diagonally dominant or not, rows and columns over 16 orders of
     magnitude): answered, with the dense solve's solution.
  3. Whatever the family: the sparse solve never refuses a matrix the dense solve answers.
     Its test finds lower bounds on the norm the dense rule reads, so this must hold
     without exception.

REF_SEED chooses the matrices. Needs numpy. Exit 1 on any disagreement."""
import os
import re
import subprocess
import sys
import tempfile

import numpy as np

COZY = os.environ.get("COZY", "./cozy")
TMP = tempfile.mkdtemp(prefix="ref-spsing-")
rng = np.random.default_rng(int(os.environ.get("REF_SEED", "20261219")))
bad = 0
made = {}


def fail(msg):
    global bad
    bad += 1
    if bad <= 25:
        print("  DISAGREE: " + msg)


def note(key):
    made[key] = made.get(key, 0) + 1


def triplets(A):
    i, j = np.nonzero(A)
    f = lambda v: "[" + "; ".join(repr(float(z)) for z in v) + "]"
    return f"sparse({f(i + 1)}, {f(j + 1)}, {f(A[i, j])}, {A.shape[0]}, {A.shape[1]})"


def col(v):
    return "[" + "; ".join(repr(float(z)) for z in np.ravel(v)) + "]"


def run(cases):
    """cases: list of (A, b). Returns a list of ((sparse status, text, x), (dense status, text, x))."""
    lines = []
    for k, (A, b) in enumerate(cases):
        lines.append(f"let S = {triplets(A)}; let b = {col(b)};")
        for tag, expr in (("s", "S \\ b"), ("d", "dense(S) \\ b")):
            fn = os.path.join(TMP, f"{tag}{k}.csv")
            lines.append(f'let r = try(fn -> {expr}); if r.ok then (writecsv("{fn}", r.value); print("@{tag}{k} ok")) '
                         f'else print("@{tag}{k} err {{}}", r.error) end;')
    path = os.path.join(TMP, "s.cz")
    with open(path, "w") as fh:
        fh.write("\n".join(lines) + "\n")
    r = subprocess.run([COZY, "-q", path], capture_output=True, text=True, timeout=3000)
    if r.returncode != 0 or r.stderr.strip():
        sys.exit(f"ref_spsingular: cozy failed (exit {r.returncode})\n" + r.stderr[:600] + "\n...\n" + r.stdout[-300:])
    got = {}
    for ln in r.stdout.splitlines():
        m = re.match(r"@([sd])(\d+) (ok|err)(.*)", ln)
        if m:
            tag, k = m.group(1), int(m.group(2))
            x = np.genfromtxt(os.path.join(TMP, f"{tag}{k}.csv"), delimiter=",", ndmin=2) if m.group(3) == "ok" else None
            got[(tag, k)] = (m.group(3), m.group(4).strip(), x)
    if len(got) != 2 * len(cases):
        sys.exit(f"ref_spsingular: {len(got)} answers for {2 * len(cases)} questions")
    return [(got[("s", k)], got[("d", k)]) for k in range(len(cases))]


def banded(n, bw, dominant=True):
    A = np.zeros((n, n))
    for d in range(-bw, bw + 1):
        idx = np.arange(max(0, -d), min(n, n - d))
        A[idx, idx + d] = rng.standard_normal(len(idx))
    if dominant:
        A[np.arange(n), np.arange(n)] += (2 * bw + 1) * np.sign(A[np.arange(n), np.arange(n)] + 1e-300)
    return A


def spread(A, orders):
    n = A.shape[0]
    return (10.0 ** rng.uniform(-orders, orders, (n, 1))) * A * (10.0 ** rng.uniform(-orders, orders, (1, n)))


def singular(n, kind):
    if kind == "a column from two others":
        A = banded(n, 2)
        j, a, b = rng.choice(n, 3, replace=False)
        A[:, j] = rng.uniform(0.5, 2) * A[:, a] - rng.uniform(0.5, 2) * A[:, b]
        return A
    if kind == "a singular tridiagonal, rescaled":
        A = 2 * np.eye(n) - np.eye(n, k=1) - np.eye(n, k=-1)
        A[0, 0] = A[-1, -1] = 1.0                      # row sums zero: the constant is in the null space
        return spread(A, 3)
    if kind == "a grid with free ends, rescaled":
        m = max(2, int(round(np.sqrt(n))))
        T = 2 * np.eye(m) - np.eye(m, k=1) - np.eye(m, k=-1)
        T[0, 0] = T[-1, -1] = 1.0
        return spread(np.kron(T, np.eye(m)) + np.kron(np.eye(m), T), 2)
    A = banded(n, 3)                                   # "a banded matrix less one direction"
    u = rng.standard_normal((n, 1))
    u /= np.linalg.norm(u)
    return A - u @ (u.T @ A)


cases, meta = [], []
for kind in ("a column from two others", "a singular tridiagonal, rescaled", "a grid with free ends, rescaled",
             "a banded matrix less one direction"):
    for n in (5, 9, 16, 30, 64, 100, 225):
        if kind == "a banded matrix less one direction" and n > 100:
            continue        # a full matrix: 50,000 triplets in one statement (and a literal of 70,000 rows crashes Cozy)
        for _ in range(8 if n <= 64 else 4):
            A = singular(n, kind)
            cases.append((A, rng.standard_normal(A.shape[0])))
            meta.append(("singular", kind, A))
for n in (5, 9, 16, 30, 64, 100, 225, 400):
    for kind in ("dominant", "banded", "dominant, spread", "banded, spread"):
        for _ in range(6 if n <= 100 else 3):
            A = banded(n, int(rng.integers(1, 4)), dominant=kind.startswith("dominant"))
            if kind.endswith("spread"):
                A = spread(A, 8)
            cases.append((A, A @ rng.standard_normal(n)))
            meta.append(("regular", kind, A))

# ---- the line: a tridiagonal matrix shifted to within delta of one of its eigenvalues --------------
# 2 - 2 cos(k pi / (n + 1)) are the eigenvalues of tridiag(-1, 2, -1); the shifted matrix is symmetric, so
# its distance from singular is delta. From 1e-9 (regular) to 1e-17 (singular to rounding), across the line.
for n in (8, 20, 50, 120):
    for logd in np.linspace(-9, -17, 17):
        k = int(rng.integers(1, n + 1))
        lam = 2 - 2 * np.cos(k * np.pi / (n + 1))
        A = (2 - lam - 10.0 ** logd) * np.eye(n) - np.eye(n, k=1) - np.eye(n, k=-1)
        cases.append((A, rng.standard_normal(n)))
        meta.append(("line", f"delta = 1e{logd:.1f}", A))

# close in: where a bound that is short by the cosine of a random angle (what a wrong transposed solve leaves
# the iteration with) decides differently from the norm itself
for n in (50, 120, 300):
    for logd in np.linspace(-14.0, -16.0, 33):
        k = int(rng.integers(1, n + 1))
        lam = 2 - 2 * np.cos(k * np.pi / (n + 1))
        A = (2 - lam - 10.0 ** logd) * np.eye(n) - np.eye(n, k=1) - np.eye(n, k=-1)
        cases.append((A, rng.standard_normal(n)))
        meta.append(("line", f"delta = 1e{logd:.2f}", A))

# ---- a null direction the probe cannot see: the caller's own right-hand side must ------------------
M64 = (1 << 64) - 1


def probe0(i):
    """solve_probe(i, 0) in eval.c, number for number."""
    h = (((i + 1) * 0x9E3779B97F4A7C15) & M64) ^ ((1 * 0xC2B2AE3D27D4EB4F) & M64)
    h ^= h >> 29
    h = (h * 0xBF58476D1CE4E5B9) & M64
    h ^= h >> 32
    return (-1.0 if h & 1 else 1.0) * (0.5 + (h >> 11) * 2.0 ** -53)


def blind(n, lean=0.0):
    """Singular before rounding, with a left null vector at right angles to the probe as eval.c scales it
    (rs .* p, rs the power of two above each row's largest entry; rs depends on the matrix, hence the loop).
    With lean, the null vector leans that far towards the probe: the probe then grows, but not to the line."""
    pr = np.array([[probe0(i)] for i in range(n)])
    M = rng.standard_normal((n, n)) + n * np.eye(n)
    A = M
    u0 = rng.standard_normal((n, 1))
    for _ in range(8):
        rs = (2.0 ** np.frexp(np.abs(A).max(axis=1))[1])[:, None]
        q = pr * rs
        q /= np.linalg.norm(q)
        u = u0 - q @ (q.T @ u0)
        u = u - q @ (q.T @ u)
        u /= np.linalg.norm(u)
        u = np.sqrt(1 - lean * lean) * u + lean * q
        A = M - u @ (u.T @ M)
        if np.array_equal(rs, (2.0 ** np.frexp(np.abs(A).max(axis=1))[1])[:, None]):
            return A
    return None


for n in (5, 8, 12, 20, 40):
    for _ in range(12):
        A = blind(n)
        if A is not None:
            cases.append((A, rng.standard_normal(n)))
            meta.append(("blind", "the probe cannot see it", A))

# ---- nearly blind: the probe grows, short of the line, and b is in the range: only the iteration can tell --
for n in (5, 8, 12, 20, 40):
    for _ in range(12):
        A = blind(n, lean=10.0 ** rng.uniform(-4, -2.5))
        if A is not None:
            cases.append((A, A @ rng.standard_normal(n)))
            meta.append(("lean", "the probe sees a little", A))

res = run(cases)
both = sparse_only = dense_only = neither = named = 0
lean_ok = lean_missed = 0
line_same = line_dense_only = blind_ok = blind_missed = 0
exact = 0
for (group, kind, A), ((ss, st, sx), (ds, dt, dx)) in zip(meta, res):
    n = A.shape[0]
    sref, dref = ss == "err", ds == "err"
    for which, r, t in (("sparse", sref, st), ("dense", dref, dt)):
        if r and "singular" not in t:
            fail(f"{group} ({kind}), n = {n}: the {which} solve raised something else: {t[:120]}")
    if sref and not dref:
        # 3. never: the sparse test's numbers are lower bounds on what the dense rule reads
        fail(f"{group} ({kind}), n = {n}: the sparse solve refused what the dense solve answered: {st[:110]}")
    if group == "line":
        note("line")
        line_same += sref == dref
        line_dense_only += dref and not sref
        continue
    if group == "lean":
        note("lean")
        lean_ok += sref
        lean_missed += dref and not sref
        continue
    if group == "blind":
        note("blind")
        if dref and not sref:
            blind_missed += 1
        blind_ok += sref
        continue
    if group == "singular":
        note("singular")
        both += sref and dref
        dense_only += dref and not sref
        neither += not sref and not dref
        if sref and "column" in st:
            named += 1
        if sref and "working precision" not in st:
            exact += 1
    else:
        note("regular")
        if sref or dref:
            if dref and not sref:
                note("regular, refused by the dense solve alone")     # at the line: the dense rule's own band
            continue
        scale = np.max(np.abs(dx)) + 1e-300
        err = float(np.max(np.abs(sx - dx)) / scale)
        if not err <= 1e-6 * max(1.0, np.linalg.cond(A) * 1e-10):
            fail(f"regular ({kind}), n = {n}: the sparse solution differs from the dense one by {err:.1e}")
        note("regular, answered alike")
tot = made.get("singular", 0)
print(f"1. singular before rounding: {tot} matrices; refused by both solves {both}, by the dense solve alone {dense_only}, "
      f"by neither {neither}; {exact} of the sparse refusals were an exact zero pivot, {named} named a column")
print(f"2. regular: {made.get('regular', 0)} matrices; {made.get('regular, answered alike', 0)} answered by both with one solution, "
      f"{made.get('regular, refused by the dense solve alone', 0)} refused by the dense solve alone")
print(f"3. at the line (a shifted tridiagonal matrix, delta from 1e-9 to 1e-17): {made.get('line', 0)} matrices; the two solves "
      f"decide alike on {line_same}, the dense solve alone refuses {line_dense_only}")
print(f"4. a null direction the probe cannot see: {made.get('blind', 0)} matrices; refused {blind_ok}, "
      f"answered where the dense solve refused {blind_missed}")
print(f"5. a null direction the probe sees a little of, b in the range: {made.get('lean', 0)} matrices; refused {lean_ok}, "
      f"answered where the dense solve refused {lean_missed}")
if lean_ok < 0.95 * made.get("lean", 1):
    fail(f"nearly blind probe: only {lean_ok} of {made.get('lean', 0)} refused; the iteration is what refuses these")
if line_same < 0.97 * made.get("line", 1):
    fail(f"at the line: the two solves decide alike on only {line_same} of {made.get('line', 0)}")
if blind_ok < 0.95 * made.get("blind", 1):
    fail(f"blind probe: only {blind_ok} of {made.get('blind', 0)} refused")
if both + dense_only < 0.9 * tot:
    fail(f"singular: the dense solve refused only {both + dense_only} of {tot}")
if dense_only > 0.03 * tot:
    fail(f"singular: the sparse solve answered {dense_only} of {tot} that the dense solve refused; 3 in a hundred is the most expected")
if made.get("regular, answered alike", 0) < 0.97 * made.get("regular", 1):
    fail(f"regular: only {made.get('regular, answered alike', 0)} of {made.get('regular', 0)} answered alike")
for key, floor in (("singular", 150), ("regular", 150), ("line", 160), ("blind", 45), ("lean", 45)):
    if made.get(key, 0) < floor:
        fail(f"only {made.get(key, 0)} {key} matrices were made; {floor} were meant")
print("ref_spsingular: " + ("all agree" if bad == 0 else f"{bad} DISAGREE"))
sys.exit(1 if bad else 0)
