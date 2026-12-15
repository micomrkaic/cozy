#!/usr/bin/env python3
"""Independent reference for pinv, rank, nullspace, expm, order, sort's
"desc", argmax, argmin and match (0.1.76). Not run by `make test`: it needs
numpy and scipy. It shares nothing with the builtins:

  1. pinv against numpy.linalg.pinv, and the four Moore-Penrose conditions;
  2. rank against numpy.linalg.matrix_rank;
  3. nullspace by what defines it (A N = 0, N'N = I, n - rank columns) and,
     since a basis is not unique, by comparing the projector N N' with the
     one scipy.linalg.null_space gives;
  4. expm against scipy.linalg.expm, real and complex, norms from 1e-3 to 60;
  5. order, sort(x, "desc"), argmax, argmin and match against numpy, on data
     with repeats and with nan.

    python3 tests/ref_linalg.py

It drives ./cozy (or $COZY), writes the matrices to files with every digit
and reads the answers back the same way; the verdict is the exit code.
"""
import os
import subprocess
import sys
import tempfile

import numpy as np
import scipy.linalg as sl

COZY = os.environ.get("COZY", "./cozy")
TMP = tempfile.mkdtemp(prefix="ref-linalg-")
rng = np.random.default_rng(20261215)
bad = 0


def lit(M):
    """A Cozy matrix literal with every digit (complex as a+bi)."""
    M = np.atleast_2d(M)
    def num(z):
        if np.iscomplexobj(M):
            return f"({float(z.real)!r}{'+' if z.imag >= 0 else '-'}{abs(float(z.imag))!r}i)"
        return "nan" if np.isnan(z) else repr(float(z))
    return "[" + "; ".join(", ".join(num(z) for z in row) for row in M) + "]"


def cozy(script):
    path = os.path.join(TMP, "s.cz")
    with open(path, "w") as f:
        f.write(script)
    r = subprocess.run([COZY, "-q", path], capture_output=True, text=True, timeout=600)
    if r.returncode != 0 or r.stderr.strip():
        sys.exit("ref_linalg: cozy failed\n" + script[:600] + "\n" + r.stderr[:2000])
    return r.stdout


def values(exprs):
    """Evaluate expressions giving real arrays; each comes back as a 2-D numpy array."""
    lines, files = [], []
    for i, e in enumerate(exprs):
        fn = os.path.join(TMP, f"v{i}.csv")
        files.append(fn)
        lines.append(f'writecsv("{fn}", {e});')
    cozy("\n".join(lines))
    out = []
    for fn in files:
        txt = open(fn).read().strip()
        out.append(np.loadtxt(fn, delimiter=",", ndmin=2) if txt else np.zeros((0, 0)))
    return out


def cvalues(exprs):
    """Complex results: real and imaginary parts fetched separately."""
    re = values([f"real({e})" for e in exprs])
    im = values([f"imag({e})" for e in exprs])
    return [a + 1j * b for a, b in zip(re, im)]


def mx(w, *xs):
    """max that does not lose a nan: a nan anywhere is the worst there is
    (max(w, nan) is w, and the first run of this script passed a matrix of
    nan through four comparisons that way)."""
    for x in xs:
        x = float(x)
        w = float("inf") if x != x else max(w, x)
    return w


def report(name, worst, tol):
    global bad
    ok = worst <= tol
    bad += not ok
    print(f"  {'ok ' if ok else 'BAD'} {name:44s} worst {worst:.3g}  (tolerance {tol:g})")


def low_rank(m, n, r, cplx=False):
    if cplx:                                   # complex FACTORS: the sum of two real products has rank up to 2r
        return ((rng.standard_normal((m, r)) + 1j * rng.standard_normal((m, r)))
                @ (rng.standard_normal((r, n)) + 1j * rng.standard_normal((r, n))))
    return rng.standard_normal((m, r)) @ rng.standard_normal((r, n))


# ---- 1, 2, 3: pinv, rank, nullspace ---------------------------------------
shapes = [(3, 3, 3), (5, 3, 3), (3, 5, 3), (6, 6, 2), (7, 4, 2), (4, 7, 1), (8, 8, 5), (1, 4, 1), (4, 1, 1)]
mats = [low_rank(m, n, r) for m, n, r in shapes] + [low_rank(5, 4, 2, True), low_rank(3, 6, 3, True)]
ranks = [r for _, _, r in shapes] + [2, 3]

w_pinv = w_mp = 0.0
got = []
for A in mats:
    e = f"pinv({lit(A)})"
    got.append(cvalues([e])[0] if np.iscomplexobj(A) else values([e])[0])
for A, P in zip(mats, got):
    ref = np.linalg.pinv(A)
    scale = np.abs(ref).max()
    w_pinv = mx(w_pinv, np.abs(P - ref).max() / scale)
    H = lambda X: X.conj().T
    for lhs, rhs in ((A @ P @ A, A), (P @ A @ P, P), (H(A @ P), A @ P), (H(P @ A), P @ A)):
        w_mp = mx(w_mp, np.abs(lhs - rhs).max() / max(1.0, np.abs(rhs).max()))
report("pinv against numpy.linalg.pinv (relative)", w_pinv, 1e-10)
report("pinv: the four Moore-Penrose conditions", w_mp, 1e-10)

r_got = [int(v[0, 0]) for v in values([f"[rank({lit(A)})]" for A in mats])]
report("rank against numpy.linalg.matrix_rank", float(max(abs(a - int(np.linalg.matrix_rank(A))) for a, A in zip(r_got, mats))), 0)
report("rank: numpy agrees with the construction", float(max(abs(int(np.linalg.matrix_rank(A)) - r) for A, r in zip(mats, ranks))), 0)

w_null = w_orth = w_proj = 0.0
w_cols = 0
for A, r in zip(mats, ranks):
    e = f"nullspace({lit(A)})"
    n = A.shape[1]
    if n - r == 0:
        cols = int(values([f"size({e})"])[0].ravel()[1])
        w_cols = mx(w_cols, cols)
        continue
    N = cvalues([e])[0] if np.iscomplexobj(A) else values([e])[0]
    N = N.reshape(n, -1)
    w_cols = mx(w_cols, abs(N.shape[1] - (n - r)))
    w_null = mx(w_null, np.abs(A @ N).max() / np.abs(A).max())
    w_orth = mx(w_orth, np.abs(N.conj().T @ N - np.eye(N.shape[1])).max())
    R = sl.null_space(A)
    w_proj = mx(w_proj, np.abs(N @ N.conj().T - R @ R.conj().T).max())
    # the sign rule: the largest entry of each column is real and positive
    for c in range(N.shape[1]):
        k = np.argmax(np.abs(N[:, c]) >= np.abs(N[:, c]).max() * (1 - 1e-12))
        w_orth = mx(w_orth, abs(N[k, c].imag), 0.0 if N[k, c].real > 0 else 1.0)
report("nullspace: n - rank columns", float(w_cols), 0)
report("nullspace: A N = 0 (relative to A)", w_null, 1e-12)
report("nullspace: N'N = I, and the sign rule", w_orth, 1e-12)
report("nullspace: same projector as scipy.null_space", w_proj, 1e-10)

# ---- 4: expm ---------------------------------------------------------------
w_exp = 0.0
cases = []
for n in (1, 2, 3, 5, 8, 12):
    for norm in (1e-3, 0.3, 2.0, 6.0, 25.0, 60.0):
        for cplx in (False, True):
            A = rng.standard_normal((n, n))
            if cplx:
                A = A + 1j * rng.standard_normal((n, n))
            A *= norm / np.linalg.norm(A, 1)
            cases.append(A)
cases.append(np.array([[0.0, 1.0], [0.0, 0.0]]))               # nilpotent: exactly [1, 1; 0, 1]
cases.append(np.array([[0.0, -np.pi], [np.pi, 0.0]]))          # a half turn: -I
cases.append(np.diag([1.0, -50.0, 3.0]))                        # widely spread eigenvalues
cases.append(np.array([[-49.0, 24.0], [-64.0, 31.0]]))          # Moler and Van Loan's example
for A in cases:
    e = f"expm({lit(A)})"
    E = cvalues([e])[0] if np.iscomplexobj(A) else values([e])[0]
    ref = sl.expm(A)
    w_exp = mx(w_exp, np.abs(E - ref).max() / np.abs(ref).max())
report(f"expm against scipy.linalg.expm ({len(cases)} matrices)", w_exp, 1e-11)

# ---- 5: order, sort desc, argmax, argmin, match ----------------------------
w = 0
for trial in range(40):
    n = int(rng.integers(1, 40))
    x = rng.integers(0, 6, n).astype(float)                    # many repeats
    if trial % 3 == 0:
        x[rng.integers(0, n, max(1, n // 6))] = np.nan
    L = lit(x)
    o, od, sd = values([f"order({L})", f'order({L}, "desc")', f'sort({L}, "desc")'])
    fin = ~np.isnan(x)
    ref_o = np.argsort(np.where(fin, x, np.inf), kind="stable") + 1          # nan last, ties in order
    ref_od = np.argsort(np.where(fin, -x, np.inf), kind="stable") + 1        # descending, nan still last
    w = mx(w, int(np.abs(o.ravel() - ref_o).max()), int(np.abs(od.ravel() - ref_od).max()))
    ref_sd = x[ref_od - 1]
    w = mx(w, int(not np.array_equal(sd.ravel(), ref_sd, equal_nan=True)))
    if fin.any():
        am, an = values([f'[argmax({L}, "omit")]', f'[argmin({L}, "omit")]'])
        w = mx(w, abs(int(am[0, 0]) - (int(np.nanargmax(x)) + 1)), abs(int(an[0, 0]) - (int(np.nanargmin(x)) + 1)))
    t = rng.integers(0, 6, int(rng.integers(1, 12))).astype(float)
    if trial % 4 == 0:
        t[0] = np.nan
    mt = values([f"match({L}, {lit(t)})"])[0].ravel()
    ref_m = np.array([next((j + 1 for j, tv in enumerate(t) if tv == xv), 0) for xv in x])
    w = mx(w, int(np.abs(mt - ref_m).max()))
report("order, sort desc, argmax, argmin, match (40 trials)", float(w), 0)

print("ref_linalg:", "all agree" if not bad else f"{bad} group(s) DISAGREE")
sys.exit(1 if bad else 0)
