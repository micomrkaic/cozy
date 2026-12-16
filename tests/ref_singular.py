#!/usr/bin/env python3
"""Independent reference for two rulings on square A \\ b, b / A and inv(A) (0.1.92).
Not run by `make test`: it needs numpy and scipy. `make refs` runs it.

The rulings (owner, 2026-12-16): a square system that is singular only to
rounding is refused, on every backend; nan inside the matrix gives nan, on
every backend. Run this on each build: the verdict must be the same.

  1. SINGULAR BEFORE ROUNDING IS REFUSED. Matrices that are rank-deficient in
     exact arithmetic and reach Cozy rounded, made six ways: an integer
     product of low rank; the same with rows and columns scaled from 1e-8 to
     1e8; X X' with fewer columns than rows; a product of two rectangles; a
     column computed as a combination of two others; the numbers 1 .. n^2 in
     rows. Sizes 2 to 200. Every one must be refused by \\, and a sample by
     inv and by /. Every refusal names a column (a row, for /). Where a
     column was made from two others, it must be the last of the three when
     the words are "a combination of the columns before it", and one of the
     three otherwise.
  2. REGULAR IS ANSWERED. Matrices with a prescribed condition number from
     1e2 to 1e13, rows and columns scaled from 1e-8 to 1e8, must be answered,
     with the residual at rounding level (|A x - b| against |A| |x|, entry by
     entry, which no scaling changes). Condition 1e18 must be refused.
  3. THE LINE IS WHERE THE DESIGN SAYS. Through the grey zone (condition 1e14
     to 1e17.5) Cozy's decision is compared with the rule computed here from
     its definition, with LAPACK's LU and no screen: scale rows, then columns,
     by powers of two; invert; refuse when 1 / ||inverse||_F <= 16 eps. They
     must agree except within a quarter of the line (Cozy inverts through a
     QR of its own, and two factorizations round differently). Where a
     refusal names "a combination of the others", the column must be the one
     with the largest row in that inverse (compared where it leads the next
     by a tenth or more). This is also the test of the cheap first stage:
     a system it waved through that the rule refuses would show here.
  4. BADLY SCALED IS NOT SINGULAR. Diagonal matrices over 300 orders of
     magnitude; well-conditioned matrices with rows scaled over 40 orders,
     columns over 40, both; D M D with D over 16 orders (the X'X of
     regressors in different units). All must be answered, and the
     column-scaled and symmetric ones accurately.
  5. NAN. A nan anywhere in A gives nan everywhere, from \\, / and inv. A nan
     in one right-hand side stays in its column: the other columns are the
     answer they would have been.
  6. COMPLEX matrices follow the same two rules.
  7. THE SCREEN HAS NO BLIND SIDE. The first stage reads three fixed probe
     right-hand sides and the caller's own. Matrices singular before rounding
     are built so that their null direction is at right angles to one probe,
     to two, and to the caller's b as well, or to all three probes: for
     those right-hand sides the system is consistent and nothing looks
     wrong. Every one must still be refused, by what is left. Half of them
     have columns scaled from 1e-8 to 1e8 besides, so that what is left
     has to be read in scaled terms to count.

    python3 tests/ref_singular.py

Drives ./cozy (or $COZY); the verdict is the exit code.
"""
import os
import re
import subprocess
import sys
import tempfile
import warnings

import numpy as np
import scipy.linalg as sl

COZY = os.environ.get("COZY", "./cozy")
TMP = tempfile.mkdtemp(prefix="ref-singular-")
# REF_SEED: the matrices are random, and numpy builds them with LAPACK, so they differ in the last digit from
# one machine to the next anyway. 0.2.1: the script must agree for any seed, and was run on 1 to 40.
rng = np.random.default_rng(int(os.environ.get("REF_SEED", "20261216")))
eps = np.finfo(float).eps
warnings.simplefilter("ignore")


def num(z):
    if isinstance(z, complex) or np.iscomplexobj(z):
        z = complex(z)
        return f"({float(z.real)!r} + {float(z.imag)!r}i)" if z.imag >= 0 else f"({float(z.real)!r} - {float(-z.imag)!r}i)"
    z = float(z)
    return "nan" if np.isnan(z) else repr(z)


def lit(M):
    M = np.atleast_2d(M)
    return "[" + "; ".join(", ".join(num(z) for z in row) for row in M) + "]"


def run(exprs, values=False):
    """exprs: Cozy expressions. Returns a list of ("ok", value or None) or ("err", message)."""
    lines = []
    for i, e in enumerate(exprs):
        fn = os.path.join(TMP, f"x{i}.csv")
        lines.append(f"let r = try(fn -> {e});")
        keep = f'writecsv("{fn}", real(r.value)); writecsv("{fn}.im", imag(r.value)); ' if values else ""
        lines.append(f'if r.ok then ({keep}print("@{i} ok")) else print("@{i} err {{}}", r.error) end;')
    path = os.path.join(TMP, "s.cz")
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")
    r = subprocess.run([COZY, "-q", path], capture_output=True, text=True, timeout=1800)
    if r.returncode != 0 or r.stderr.strip():
        sys.exit("ref_singular: cozy failed\n" + (r.stderr or r.stdout)[-2000:])
    out = {}
    for ln in r.stdout.splitlines():
        m = re.match(r"@(\d+) (ok|err)(.*)", ln)
        if not m:
            continue
        i = int(m.group(1))
        if m.group(2) == "err":
            out[i] = ("err", m.group(3).strip())
        elif values:
            fn = os.path.join(TMP, f"x{i}.csv")
            re_ = np.genfromtxt(fn, delimiter=",", ndmin=2)
            im_ = np.genfromtxt(fn + ".im", delimiter=",", ndmin=2)
            out[i] = ("ok", re_ + 1j * im_ if np.any(im_ != 0) else re_)
        else:
            out[i] = ("ok", None)
    if len(out) != len(exprs):
        sys.exit(f"ref_singular: {len(out)} answers for {len(exprs)} cases")
    return [out[i] for i in range(len(exprs))]


# ---- the matrices ----------------------------------------------------------
def singular(n, kind):
    """(matrix, columns in the dependency if known)"""
    r = int(rng.integers(1, n))
    if kind == "int":
        return (rng.integers(-9, 10, (n, r)) @ rng.integers(-9, 10, (r, n))).astype(float), None
    if kind == "scaled":
        A = (rng.integers(-9, 10, (n, r)) @ rng.integers(-9, 10, (r, n))).astype(float)
        return (10.0 ** rng.uniform(-8, 8, (n, 1))) * A * (10.0 ** rng.uniform(-8, 8, (1, n))), None
    if kind == "gram":
        X = rng.standard_normal((n, r))
        return X @ X.T, None
    if kind == "prod":
        return rng.standard_normal((n, r)) @ rng.standard_normal((r, n)), None
    if kind == "copy":
        A = rng.standard_normal((n, n))
        if n < 3:
            A[:, 1] = 0.3 * A[:, 0]
            return A, {0, 1}
        i, j, k = (int(v) for v in rng.permutation(n)[:3])
        A[:, k] = 0.3 * A[:, i] - 1.7 * A[:, j]
        return A, {i, j, k}
    if kind == "count":
        return np.arange(1.0, n * n + 1).reshape(n, n) * rng.uniform(0.5, 2), None
    raise ValueError(kind)


def regular(n, logk, scale=8.0):
    U, _ = np.linalg.qr(rng.standard_normal((n, n)))
    V, _ = np.linalg.qr(rng.standard_normal((n, n)))
    s = 10.0 ** (-logk * np.linspace(0, 1, n))
    A = (U * s) @ V.T
    return (10.0 ** rng.uniform(-scale, scale, (n, 1))) * A * (10.0 ** rng.uniform(-scale, scale, (1, n)))


def rule(A, heavy=False):
    """The second stage, from its definition: 1 / ||inv(scaled A)||_F in units of the line, 16 eps (0: no inverse).
    With heavy: also the row of the inverse with the largest norm, and that norm over the runner-up's."""
    n = A.shape[0]
    B = np.array(A, dtype=float)
    none = (0.0, None, 0.0) if heavy else 0.0
    big = np.abs(B).max(axis=1)
    if (big == 0).any():
        return none
    B = B * (2.0 ** -np.frexp(big)[1])[:, None]
    big = np.abs(B).max(axis=0)
    if (big == 0).any():
        return none
    B = B * (2.0 ** -np.frexp(big)[1])[None, :]
    with np.errstate(all="ignore"):
        lu, piv = sl.lu_factor(B)
        if (np.diag(lu) == 0).any():
            return none
        X = sl.lu_solve((lu, piv), np.eye(n))
    if not np.isfinite(X).all():
        return none
    r = 1.0 / np.linalg.norm(X) / (16 * eps)
    if not heavy:
        return r
    rows = np.sort(np.linalg.norm(X, axis=1))
    return r, int(np.argmax(np.linalg.norm(X, axis=1))), float(rows[-1] / rows[-2]) if n > 1 else np.inf


bad = 0
made = {}


def short(v, k=80):
    """What Cozy said, for a message: an error's words, or 'an answer'."""
    return v[:k] if isinstance(v, str) else "an answer"


def note(key, k=1):
    made[key] = made.get(key, 0) + k


def fail(msg):
    global bad
    bad += 1
    if bad <= 25:
        print("  DISAGREE:", msg)


# ---- 1. singular before rounding: refused ----------------------------------
exprs, meta = [], []
for n, per in ((2, 60), (3, 60), (4, 50), (5, 50), (7, 40), (10, 40), (20, 20), (40, 10), (100, 2), (200, 1)):
    for kind in ("int", "scaled", "gram", "prod", "copy", "count"):
        if kind == "count" and n < 3:
            continue
        for t in range(per):
            A, cols = singular(n, kind)
            b = rng.standard_normal((n, 1))
            exprs.append(f"{lit(A)} \\ {lit(b)}")
            meta.append((n, kind, "\\", cols))
            if t % 5 == 0 and n <= 40:
                exprs.append(f"inv({lit(A)})")
                meta.append((n, kind, "inv", cols))
                exprs.append(f"{lit(b.T)} / {lit(A)}")
                meta.append((n, kind, "/", None))
res = run(exprs)
refused = named = 0
words = {"zero": 0, "before": 0, "others": 0}
for (n, kind, op, cols), (st, msg) in zip(meta, res):
    note("singular, " + op)
    if st != "err" or "singular" not in msg:
        fail(f"singular before rounding ({kind}, n = {n}, {op}) was not refused: {short(msg)}")
        continue
    refused += 1
    want = {"\\": "left division:", "inv": "inv:", "/": "right division:"}[op]
    if not msg.startswith(want):
        fail(f"({kind}, n = {n}, {op}) refusal does not begin '{want}': {msg[:80]}")
    what = "column" if op != "/" else "row"
    m = (re.search(rf"{what} (\d+) is (zero)", msg)
         or re.search(rf"{what} (\d+) is a combination of the ({'rows above it' if op == '/' else 'columns before it'})", msg)
         or re.search(rf"{what} (\d+) is a combination of the (others)", msg))
    if not m:
        fail(f"({kind}, n = {n}, {op}) refusal names no {what}: {msg[:110]}")
        continue
    k = int(m.group(1)) - 1
    how = {"zero": "zero", "others": "others"}.get(m.group(2), "before")
    words[how] += 1
    if not 0 <= k < n:
        fail(f"({kind}, n = {n}, {op}) names {what} {k + 1} of {n}")
    if cols is not None:
        # the dependency is among exactly these columns: "the first that is a combination of the ones before it"
        # is the last of them, and "a combination of the others" is any of them
        named += 1
        if (how == "before" and k != max(cols)) or (how == "others" and k not in cols) or how == "zero":
            fail(f"copy, n = {n}: columns {sorted(c + 1 for c in cols)} are dependent; the refusal says {msg[:110]}")
print(f"1. singular before rounding: {refused} refused of {len(res)} "
      f"(naming a zero column {words['zero']}, the first dependent column {words['before']}, "
      f"the heaviest column {words['others']}; {named} named columns checked against how the matrix was made)")
if words["before"] < 1500 or named < 300:
    fail(f"too few of some kind to mean anything: {words}, named {named}")

# ---- 2. regular: answered, residual at rounding level; 1e17 refused --------
exprs, meta = [], []
for n in (2, 3, 5, 10, 20, 40, 100):
    for logk in (2, 6, 10, 12, 13):
        for _ in range(12 if n <= 40 else 2):
            A = regular(n, logk)
            b = A @ rng.standard_normal((n, 2))
            exprs.append(f"{lit(A)} \\ {lit(b)}")
            meta.append((n, logk, A, b))
res = run(exprs, values=True)
worst = 0.0
good = 0
near_line = 0
for (n, logk, A, b), (st, x) in zip(meta, res):
    note("regular, answered")
    good += st == "ok"
    if st != "ok":
        # rows and columns 16 orders apart, scaled back by powers of two, are not the matrix that was built:
        # now and then one of condition 1e13 lands at the line. Wrong only if the rule, computed here, is clear of it.
        r2 = rule(A)
        if r2 > 4.0:
            fail(f"regular, condition 1e{logk}, n = {n}: refused, the rule's statistic being {r2:.3g} of the line: {short(x)}")
        else:
            near_line += 1
        continue
    with np.errstate(all="ignore"):
        resid = np.abs(A @ x - b)
        scale = np.abs(A) @ np.abs(x) + np.abs(b)
        w = float(np.max(resid / scale))
    # Elimination with row exchanges does not promise a small residual entry by entry when rows are 16 orders
    # apart (LAPACK's own reaches 5e-13 on these), so the bar is LAPACK's on the same system, or 50 n eps.
    with np.errstate(all="ignore"):
        xl = np.linalg.solve(A, b)
        wl = float(np.max(np.abs(A @ xl - b) / (np.abs(A) @ np.abs(xl) + np.abs(b))))
    worst = max(worst, w / max(n * eps, wl))
    if not w <= max(50 * n * eps, 10 * wl):
        fail(f"regular, condition 1e{logk}, n = {n}: residual {w:.1e} of |A||x| + |b| (LAPACK's: {wl:.1e})")
print(f"2. regular (condition 1e2 .. 1e13, rows and columns scaled): {good} answered of {len(res)}, {near_line} "
      f"refused within reach of the line; worst residual {worst:.2f} of the larger of n eps and LAPACK's")
if good < 0.97 * len(res):
    fail(f"regular: only {good} of {len(res)} answered")
exprs, kept = [], []
for n in (2, 3, 5, 10, 20, 40):
    for _ in range(10):
        kept.append(regular(n, 18))
        exprs.append(f"{lit(kept[-1])} \\ {lit(rng.standard_normal((n, 1)))}")
res = run(exprs)
good = 0
at_line = 0
for A, (st, msg) in zip(kept, res):
    note("condition 1e18, refused")
    if st != "err" or "singular" not in msg:
        # as stored, after rounding and the scaling, such a matrix is now and then at the line (one in 2400)
        r2 = rule(A)
        if r2 <= 0.25:
            fail(f"condition 1e18 ({r2:.3g} of the line) was answered: {short(msg)}")
        else:
            at_line += 1
    else:
        good += 1
print(f"   condition 1e18: {good} refused of {len(res)}, {at_line} answered at the line")
if good < 0.95 * len(res):
    fail(f"condition 1e18: only {good} of {len(res)} refused")

# ---- 3. the line -----------------------------------------------------------
exprs, meta = [], []
for n in (2, 3, 4, 6, 10, 20, 40):
    for logk in np.linspace(14, 17.5, 15):
        for _ in range(8):
            A = regular(n, float(logk), scale=float(rng.choice([0.0, 8.0])))
            exprs.append(f"{lit(A)} \\ {lit(rng.standard_normal((n, 1)))}")
            meta.append((n, float(logk)) + rule(A, heavy=True))
res = run(exprs)
inband = refused = answered = agreed = heaviest = 0
for (n, logk, r, top, lead), (st, msg) in zip(meta, res):
    note("line")
    said = st == "err"
    if said and "singular" not in msg:
        fail(f"an error that is not about singularity: {short(msg)}")
        continue
    refused += said
    answered += not said
    if 0.75 <= r <= 1.25:
        inband += 1
        continue
    agreed += said == (r <= 1.0)
    m = re.search(r"column (\d+) is a combination of the others", msg) if said else None
    if m and top is not None and lead > 1.1:
        # "the heaviest column" is the largest row of the inverse of the scaled matrix: computed here too
        heaviest += 1
        note("heaviest column")
        if int(m.group(1)) - 1 != top:
            fail(f"n = {n}, condition 1e{logk:.2f}: the heaviest column is {top + 1} (by {lead:.2f}), the refusal names {m.group(1)}")
    if said != (r <= 1.0):
        fail(f"n = {n}, condition 1e{logk:.2f}: the rule's statistic is {r:.3g} of the line "
             f"({'refuse' if r <= 1 else 'answer'}), Cozy {'refused' if said else 'answered'}")
print(f"3. the grey zone (condition 1e14 .. 1e17.5): {len(res)} systems, {refused} refused and {answered} answered; "
      f"{agreed} decided as the rule computed here decides, {inband} within a quarter of the line and not compared; "
      f"{heaviest} refusals named the heaviest column, each the one computed here")
if refused < 100 or answered < 100:
    fail(f"the grey zone was not straddled: {refused} refused, {answered} answered")

# ---- 4. badly scaled is not singular ----------------------------------------
exprs, meta = [], []
for _ in range(40):
    n = int(rng.integers(2, 12))
    d = 10.0 ** rng.uniform(-150, 150, n) * rng.choice([-1.0, 1.0], n)
    b = rng.standard_normal((n, 1))
    exprs.append(f"{lit(np.diag(d))} \\ {lit(b)}")
    meta.append(("diagonal", None, b / d[:, None], 4 * eps))
for kind in ("rows", "columns", "both", "symmetric"):
    for _ in range(60):
        n = int(rng.integers(2, 16))
        M = rng.standard_normal((n, n)) + n * np.eye(n)                 # well conditioned
        if kind == "symmetric":
            M = M @ M.T / n
            d = 10.0 ** rng.uniform(-8, 8, n)
            R, C = d[:, None], d[None, :]
        else:
            R = 10.0 ** rng.uniform(-20, 20, (n, 1)) if kind in ("rows", "both") else np.ones((n, 1))
            C = 10.0 ** rng.uniform(-20, 20, (1, n)) if kind in ("columns", "both") else np.ones((1, n))
        A = R * M * C
        y = rng.standard_normal((n, 1))
        b = A @ (y / C.T)
        exprs.append(f"{lit(A)} \\ {lit(b)}")
        # accuracy is promised where elimination does not care about the scaling: columns, and D M D
        meta.append((kind, None, y / C.T, 1e-9 if kind in ("columns", "symmetric") else None))
res = run(exprs, values=True)
worst4 = {}
good = 0
for (kind, _, want, tol), (st, x) in zip(meta, res):
    note("badly scaled, " + kind)
    good += st == "ok"
    if st != "ok":
        fail(f"badly scaled ({kind}) was refused: {short(x)}")
        continue
    with np.errstate(all="ignore"):
        err = float(np.max(np.abs(x - want) / np.abs(want)))
    worst4[kind] = max(worst4.get(kind, 0.0), err)
    if tol is not None and not err <= tol:
        fail(f"badly scaled ({kind}): answered, but off by {err:.1e} relative")
print(f"4. badly scaled, not singular: {good} answered of {len(res)}; worst relative error by kind: "
      + ", ".join(f"{k} {v:.1e}" for k, v in worst4.items()))

# ---- 5. nan ------------------------------------------------------------------
exprs, meta = [], []
for _ in range(60):
    n = int(rng.integers(1, 9))
    m = int(rng.integers(1, 4))
    A = rng.standard_normal((n, n)) + n * np.eye(n)
    A[int(rng.integers(n)), int(rng.integers(n))] = np.nan
    B = rng.standard_normal((n, m))
    exprs += [f"{lit(A)} \\ {lit(B)}", f"inv({lit(A)})", f"{lit(B.T)} / {lit(A)}"]
    meta += [("\\", (n, m)), ("inv", (n, n)), ("/", (m, n))]
res = run(exprs, values=True)
good = 0
for (op, shape), (st, x) in zip(meta, res):
    note("nan in A, " + op)
    if st != "ok":
        fail(f"nan in A, {op}: an error, not nan: {short(x)}")
    elif x.shape != shape or not np.isnan(x).all():
        fail(f"nan in A, {op}: wanted {shape} of nan, got shape {x.shape} with {int(np.isnan(x).sum())} nan")
    else:
        good += 1
print(f"5. nan in A: {good} of {len(res)} answers all nan and of the right shape")
exprs, meta = [], []
for _ in range(60):
    n = int(rng.integers(2, 9))
    A = rng.standard_normal((n, n)) + n * np.eye(n)
    B = rng.standard_normal((n, 3))
    col = int(rng.integers(3))
    Bn = B.copy()
    Bn[int(rng.integers(n)), col] = np.nan
    exprs.append(f"{lit(A)} \\ {lit(Bn)}")
    meta.append((A, B, col))
res = run(exprs, values=True)
good = 0
for (A, B, col), (st, x) in zip(meta, res):
    note("nan in b")
    if st != "ok":
        fail(f"nan in b: an error: {short(x)}")
        continue
    want = np.linalg.solve(A, B)
    others = [j for j in range(3) if j != col]
    before = bad
    if not np.isnan(x[:, col]).any():
        fail("nan in b: its column came back without a nan")
    if not np.allclose(x[:, others], want[:, others], rtol=1e-10, atol=0):
        fail("nan in one right-hand side changed another column")
    good += bad == before
print(f"   nan in one right-hand side: {good} of {len(res)} systems kept it in its column")

# ---- 6. complex --------------------------------------------------------------
exprs, meta = [], []
for _ in range(120):
    n = int(rng.integers(2, 10))
    r = int(rng.integers(1, n))
    L = rng.integers(-5, 6, (n, r)) + 1j * rng.integers(-5, 6, (n, r))
    Rm = rng.integers(-5, 6, (r, n)) + 1j * rng.integers(-5, 6, (r, n))
    A = (L @ Rm) * complex(rng.uniform(0.5, 2), rng.uniform(0.5, 2))
    exprs.append(f"{lit(A)} \\ {lit(rng.standard_normal((n, 1)))}")
    meta.append(("singular", A, None))
for _ in range(80):
    n = int(rng.integers(2, 10))
    A = rng.standard_normal((n, n)) + 1j * rng.standard_normal((n, n)) + n * np.eye(n)
    A = (10.0 ** rng.uniform(-8, 8, (n, 1))) * A * (10.0 ** rng.uniform(-8, 8, (1, n)))
    b = A @ (rng.standard_normal((n, 1)) + 1j * rng.standard_normal((n, 1)))
    exprs.append(f"{lit(A)} \\ {lit(b)}")
    meta.append(("regular", A, b))
for _ in range(30):
    n = int(rng.integers(1, 7))
    A = rng.standard_normal((n, n)) + 1j * rng.standard_normal((n, n)) + n * np.eye(n)
    A[int(rng.integers(n)), int(rng.integers(n))] = complex(np.nan, 1.0)
    exprs.append(f"{lit(A)} \\ {lit(rng.standard_normal((n, 1)))}")
    meta.append(("nan", A, None))
res = run(exprs, values=True)
before = bad
for (kind, A, b), (st, x) in zip(meta, res):
    note("complex, " + kind)
    if kind == "singular":
        if st != "err" or "singular" not in x:
            fail(f"complex, singular before rounding: not refused ({st})")
    elif kind == "regular":
        if st != "ok":
            fail(f"complex, regular: refused: {short(x)}")
        else:
            w = float(np.max(np.abs(A @ x - b) / (np.abs(A) @ np.abs(x) + np.abs(b))))
            xl = np.linalg.solve(A, b)                    # the bar is LAPACK's own residual, as in part 2
            wl = float(np.max(np.abs(A @ xl - b) / (np.abs(A) @ np.abs(xl) + np.abs(b))))
            if not w <= max(50 * A.shape[0] * eps, 10 * wl):
                fail(f"complex, regular: residual {w:.1e} (LAPACK's: {wl:.1e})")
    else:
        if st != "ok" or not np.isnan(x.real).all():
            fail(f"complex, nan in A: wanted all nan, got {st}")
print(f"6. complex: {len(res)} systems (singular refused, regular answered, nan gives nan), {bad - before} wrong")

# ---- 7. a null direction the probes cannot see --------------------------------
M64 = (1 << 64) - 1


def probe(i, j):
    """solve_probe in eval.c, number for number."""
    h = (((i + 1) * 0x9E3779B97F4A7C15) & M64) ^ (((j + 1) * 0xC2B2AE3D27D4EB4F) & M64)
    h ^= h >> 29
    h = (h * 0xBF58476D1CE4E5B9) & M64
    h ^= h >> 32
    return (-1.0 if h & 1 else 1.0) * (0.5 + (h >> 11) * 2.0 ** -53)


def blind_matrix(n, blind, b_blind, columns=False):
    """Singular before rounding, with a left null vector u that the probes in `blind` (and b, if b_blind) cannot
    see: those right-hand sides are consistent, and their solutions are of ordinary size. With `columns`, the
    columns are scaled from 1e-8 to 1e8 as well. A probe p goes in as R^-1 p, R being the row scaling eval.c
    will choose for this very matrix, so u must be at right angles to THAT; R depends on u a little, hence the loop."""
    P = np.array([[probe(i, j) for j in range(3)] for i in range(n)])
    b = rng.standard_normal((n, 1))
    M = rng.standard_normal((n, n)) + n * np.eye(n)
    if columns:
        M = M * (10.0 ** rng.uniform(-8, 8, (1, n)))
    A = M
    u0 = rng.standard_normal((n, 1))
    for _ in range(8):
        rinv = (2.0 ** np.frexp(np.abs(A).max(axis=1))[1])[:, None]      # solve_pow2 of each row's largest entry
        away = [P[:, [j]] * rinv for j in sorted(blind)] + ([b] if b_blind else [])
        u = u0.copy()
        Q, _ = np.linalg.qr(np.hstack(away))
        u = u - Q @ (Q.T @ u)
        u = u - Q @ (Q.T @ u)
        u /= np.linalg.norm(u)
        A = M - u @ (u.T @ M)
        if np.array_equal(rinv, (2.0 ** np.frexp(np.abs(A).max(axis=1))[1])[:, None]):
            return A, b
    return None, None                                                     # the scaling would not settle: not used


exprs, meta = [], []
for n in (5, 8, 12, 20):
    for blind, b_blind in (({0}, True), ({1}, True), ({2}, True), ({0, 1}, True), ({0, 2}, True), ({1, 2}, True),
                           ({0, 1, 2}, False)):
        for t in range(24):
            A, b = blind_matrix(n, blind, b_blind, columns=t % 2 == 1)
            if A is None:
                continue
            exprs.append(f"{lit(A)} \\ {lit(b)}")
            meta.append((n, blind, b_blind, A))
            note("blind probes, columns scaled" if t % 2 else "blind probes, plain")
res = run(exprs)
good = 0
at_line = 0
for (n, blind, b_blind, A), (st, msg) in zip(meta, res):
    note("blind probes")
    if st != "err" or "singular" not in msg:
        # A is M - u (u'M) as stored. A row that came out small by cancellation carries the rounding of the
        # large numbers it was made from, and the scaling then counts it in full: 0.2.1 found one such matrix
        # at 1.05 of the line (16.8 eps from singular), answered, and rightly by the rule. An answer is wrong
        # where the rule, computed here, is clear of the line.
        r7 = rule(A)
        if r7 <= 0.25:
            fail(f"n = {n}: singular ({r7:.3g} of the line), and invisible to probe(s) {sorted(j + 1 for j in blind)}"
                 f"{' and to b' if b_blind else ''}: answered")
        else:
            at_line += 1
    else:
        good += 1
print(f"7. a null direction hidden from one or two probes and from b, or from all three probes: {good} refused of "
      f"{len(res)}, {at_line} answered at the line")
if good < 0.98 * len(res):
    fail(f"blind probes: only {good} of {len(res)} refused")

# ---- 8. inf inside the matrix (0.2.4) ---------------------------------------------
# No ruling says what A \\ b is when A holds an inf, and LAPACK's own answer is whatever elimination makes of
# it. What is checked is what was measured: with OpenBLAS the answer is LAPACK's (numpy's) every time; on the
# built-in kernels it is LAPACK's, or nan in every entry (their row operations divide where LAPACK multiplies by
# a reciprocal, and inf / inf spreads). An inf in b alone, or a whole row of inf, gives LAPACK's answer on both.
def inf_same(x, y):
    x, y = np.asarray(x, float).ravel(), np.asarray(y, float).ravel()
    if x.shape != y.shape or not (np.isnan(x) == np.isnan(y)).all():
        return False
    xi, yi = x[~np.isnan(x)], y[~np.isnan(y)]
    if not (np.isinf(xi) == np.isinf(yi)).all():
        return False
    f = np.isfinite(xi)
    return bool((xi[~f] == yi[~f]).all() and np.allclose(xi[f], yi[f], rtol=1e-8, atol=1e-12))


_bi = os.path.join(TMP, "backend.cz")
with open(_bi, "w") as fh:
    fh.write('print("{}", buildinfo().backend)\n')
backend = subprocess.run([COZY, "-q", _bi], capture_output=True, text=True).stdout.strip()
if backend not in ("tier0", "openblas", "accelerate"):
    fail(f"the backend could not be read: {backend!r}")
exprs, meta = [], []
for n in (2, 3, 4, 6, 10):
    for fam in ("one", "on the diagonal", "two", "a row", "a column", "in b"):
        for _ in range(12):
            A = rng.standard_normal((n, n))
            b = rng.standard_normal((n, 1))
            if fam == "one":
                A[rng.integers(n), rng.integers(n)] = rng.choice([np.inf, -np.inf])
            elif fam == "on the diagonal":
                i = rng.integers(n)
                A[i, i] = np.inf
            elif fam == "two":
                for _ in range(2):
                    A[rng.integers(n), rng.integers(n)] = rng.choice([np.inf, -np.inf])
            elif fam == "a row":
                A[rng.integers(n), :] = np.inf
            elif fam == "a column":
                A[:, rng.integers(n)] = np.inf
            else:
                b[rng.integers(n)] = np.inf
            exprs.append(f"{lit(A)} \\ {lit(b)}")
            meta.append((fam, "solve", A, b))
            exprs.append(f"inv({lit(A)})")
            meta.append((fam, "inv", A, b))
res = run(exprs, values=True)
equal = allnan = blas = 0
for (fam, op, A, b), (st, x) in zip(meta, res):
    note("inf in the matrix")
    with np.errstate(all="ignore"):
        try:
            want = np.linalg.solve(A, b) if op == "solve" else np.linalg.inv(A)
        except np.linalg.LinAlgError:
            want = None
    if st != "ok":
        if want is not None and "singular" not in str(x):
            fail(f"inf ({fam}), {op}: an error that is not about singularity: {short(x)}")
        continue
    if want is None:
        continue                                      # LAPACK met an exact zero pivot; Cozy answered: not compared
    if inf_same(x, want):
        equal += 1
    elif np.isnan(np.asarray(x, float)).all() and backend == "tier0" and fam not in ("a row", "in b"):
        allnan += 1
    elif backend != "tier0" and np.isnan(want).any():
        # a nan arose during LAPACK's elimination, and which row it then pivots on is the BLAS's own business
        # (numpy carries one build of it and the system another): counted, not judged
        blas += 1
    else:
        fail(f"inf ({fam}), {op}, n = {A.shape[0]}, backend {backend}: not LAPACK's answer"
             f"{'' if backend != 'tier0' else ', and not all nan'}: {np.asarray(x).ravel()[:4]} for {want.ravel()[:4]}")
print(f"8. inf in the matrix or in b ({backend}): {len(res)} cases, {equal} LAPACK's answer, {allnan} nan in every entry, "
      f"{blas} that differ from numpy's LAPACK where a nan arose in it")
if equal < 0.5 * len(res):
    fail(f"inf: only {equal} of {len(res)} answers are LAPACK's")
# measured on the built-in kernels over nine seeds: 68 to 104 of 720 are nan throughout. A kernel that gave nan
# for every inf (planted: 314) must not pass as "LAPACK's answer or nan".
if allnan > 0.25 * len(res):
    fail(f"inf: {allnan} of {len(res)} answers are nan in every entry; 68 to 104 were measured")

print("checks made:", ", ".join(f"{k} {v}" for k, v in sorted(made.items())))
for key, floor in (("blind probes, plain", 270), ("blind probes, columns scaled", 170), ("heaviest column", 40), ("singular, \\", 1900), ("singular, inv", 300), ("singular, /", 300), ("regular, answered", 300),
                   ("line", 800), ("nan in A, \\", 60), ("nan in b", 60), ("complex, singular", 100)):
    if made.get(key, 0) < floor:
        print(f"  DISAGREE: only {made.get(key, 0)} checks of '{key}' were made; {floor} were meant")
        bad += 1
print("ref_singular: " + ("all agree" if bad == 0 else f"{bad} DISAGREE"))
sys.exit(1 if bad else 0)
