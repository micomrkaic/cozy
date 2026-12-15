#!/usr/bin/env python3
"""Independent reference for the tensor kind (0.1.84): NumPy and SciPy. Not
run by `make test` (it needs them).

  1. tensor(dims, values) and reshape(T, r, c): the order of the elements
     (row-major, NumPy's C order);
  2. indexing: every axis an Int, a colon, a range, a list or `end`, in
     random combinations, on tensors of 3 to 5 axes -- against numpy's
     np.ix_ selection with the Int axes dropped; what has two axes must
     come back a matrix, one a column, none a number;
  3. indexed assignment of a number, a matrix, a vector, a tensor;
  4. permute against np.transpose;
  5. outer against np.multiply.outer;
  6. contract(A, B, i, j) against np.tensordot, operands of 1 to 4 axes and
     1 to 3 summed pairs; contract(T, i, j) against np.trace;
  7. T + S, T - S, T * a, a * T, T / a, T + a, a - T, -T;
  8. coskew and cokurt against einsum, and contracted with weights against
     scipy.stats.skew and kurtosis of the portfolio's returns;
  9. third(f)(x) against derivatives written out by hand.

    python3 tests/ref_tensor.py [cases-scale]

Data goes to Cozy in files with every digit and comes back the same way,
each result with its shape: a result of the wrong kind or shape is a
failure, not a reshape. The verdict is the exit code.
"""
import os
import subprocess
import sys
import tempfile

import numpy as np
from scipy import stats

COZY = os.environ.get("COZY", "./cozy")
TMP = tempfile.mkdtemp(prefix="ref-tensor-")
SCALE = float(sys.argv[1]) if len(sys.argv) > 1 else 1.0
rng = np.random.default_rng(20261215)
bad = 0
lines = ['load("autodiff");',
         'let out = fn path, v -> writecsv(path, if ndims(v) == 0 then [0.0, v] '
         'else [float(ndims(v)), float(size(v)), reshape(v, 1, numel(v))] end);']
expect = []          # (group, name, numpy value in the shape Cozy must return, tolerance)
nfile = 0


def put(a):
    """a numpy array into a file, and the Cozy expression that reads it back with its shape"""
    global nfile
    nfile += 1
    path = f"{TMP}/in{nfile}.csv"
    a = np.asarray(a, dtype=float)
    np.savetxt(path, a.reshape(1, -1), delimiter=",", fmt="%.17g")
    if a.ndim >= 3:
        return f'tensor({list(a.shape)}, readcsv("{path}"))'
    if a.ndim == 2:
        return f'reshape(readcsv("{path}"), {a.shape[0]}, {a.shape[1]})'
    if a.ndim == 1:
        return f'reshape(readcsv("{path}"), {a.shape[0]}, 1)'
    return repr(float(a))


def as_cozy(v):
    """the shape a result of these axes has in Cozy: a column for one axis"""
    v = np.asarray(v, dtype=float)
    return v.reshape(-1, 1) if v.ndim == 1 else v


def want(group, name, expr, value, tol=0.0):
    path = f"{TMP}/out{len(expect)}.csv"
    lines.append(f'out("{path}", {expr});')
    expect.append((group, name, as_cozy(value), tol, path, expr))


def rand_tensor(lo=3, hi=5, maxext=4):
    r = int(rng.integers(lo, hi + 1))
    return rng.standard_normal(tuple(int(x) for x in rng.integers(1, maxext + 1, r)))


def n_cases(n):
    return max(3, int(n * SCALE))


# 1. order of elements
for _ in range(n_cases(30)):
    T = rand_tensor()
    e = put(T)
    want("order", "tensor(dims, values)", e, T)
    r = int(rng.choice([d for d in range(1, T.size + 1) if T.size % d == 0]))
    want("order", "reshape(T, r, c)", f"reshape({e}, {r}, {T.size // r})", T.reshape(r, T.size // r))
    want("order", "tensor(dims, T)", f"tensor({list(T.shape[::-1])}, {e})", T.reshape(T.shape[::-1]))


# 2. indexing; 3. assignment
def index_spec(n):
    """one axis: (cozy text, positions from 0, True if the axis is dropped)"""
    kind = rng.choice(["int", "colon", "range", "list", "end", "endrange"])
    if kind == "int":
        i = int(rng.integers(0, n)); return str(i + 1), [i], True
    if kind == "colon":
        return ":", list(range(n)), False
    if kind == "range":
        a = int(rng.integers(0, n)); b = int(rng.integers(a, n)); return f"{a + 1} : {b + 1}", list(range(a, b + 1)), False
    if kind == "list":
        k = int(rng.integers(1, 4)); ix = [int(x) for x in rng.integers(0, n, k)]
        return "[" + ", ".join(str(i + 1) for i in ix) + "]", ix, False
    if kind == "end":
        return "end", [n - 1], True
    a = int(rng.integers(0, n)); return f"{a + 1} : end", list(range(a, n)), False


for _ in range(n_cases(300)):
    T = rand_tensor()
    specs = [index_spec(n) for n in T.shape]
    sel = T[np.ix_(*[s[1] for s in specs])]
    keep = tuple(len(s[1]) for s in specs if not s[2])
    want("index", "T[...]", f"{put(T)}[{', '.join(s[0] for s in specs)}]", sel.reshape(keep))

for _ in range(n_cases(200)):
    T = rand_tensor()
    while True:                                        # no position named twice: the order of writes is then immaterial
        specs = [index_spec(n) for n in T.shape]
        if all(len(set(s[1])) == len(s[1]) for s in specs):
            break
    keep = tuple(len(s[1]) for s in specs if not s[2])
    S = T.copy()
    if rng.random() < 0.3:
        v = float(rng.standard_normal()); vexpr = repr(v)
        S[np.ix_(*[s[1] for s in specs])] = v
    else:
        v = rng.standard_normal(keep)
        if rng.random() < 0.3:
            v = np.round(v * 5)                         # whole numbers travel as an Int array too
        S[np.ix_(*[s[1] for s in specs])] = v.reshape(tuple(len(s[1]) for s in specs))
        vexpr = put(v) if v.ndim != 1 or rng.random() < 0.5 else f"{put(v)}'"      # a vector either way up
        if v.ndim == 0:
            vexpr = repr(float(v))
    lines.append(f"let W = {put(T)}; let W0 = W; W[{', '.join(s[0] for s in specs)}] = {vexpr};")
    want("assign", "T[...] = v", "W", S)
    want("assign", "... leaves an alias alone", "W0", T)

# 4. permute
for _ in range(n_cases(100)):
    T = rand_tensor(3, 6, 3)
    p = [int(x) for x in rng.permutation(T.ndim)]
    want("permute", "permute(T, p)", f"permute({put(T)}, {[x + 1 for x in p]})", np.transpose(T, p))

# 5. outer
def rand_operand(maxrank=3):
    r = int(rng.integers(0, maxrank + 1))
    if r == 0:
        return np.float64(rng.standard_normal())
    return rng.standard_normal(tuple(int(x) for x in rng.integers(2 if r == 2 else 1, 4, r)))

for _ in range(n_cases(100)):
    while True:
        ops = [rand_operand() for _ in range(int(rng.integers(2, 5)))]
        # a matrix with an extent of 1 is a vector in Cozy: keep the reference's axes the same
        ops = [o if not (o.ndim == 2 and 1 in o.shape) else o.reshape(-1) for o in ops]
        if sum(o.ndim for o in ops) <= 8:
            break
    ref = ops[0]
    for o in ops[1:]:
        ref = np.multiply.outer(ref, o)
    want("outer", "outer(a, b, ...)", f"outer({', '.join(put(o) for o in ops)})", ref, 1e-13)

# 6. contraction
for _ in range(n_cases(300)):
    ra, rb = int(rng.integers(1, 5)), int(rng.integers(1, 5))
    m = int(rng.integers(1, min(ra, rb, 3) + 1))
    ia = [int(x) for x in rng.permutation(ra)[:m]]; ib = [int(x) for x in rng.permutation(rb)[:m]]
    da = [int(x) for x in rng.integers(2, 5, ra)]; db = [int(x) for x in rng.integers(2, 5, rb)]
    for p, q in zip(ia, ib):
        db[q] = da[p]
    A = rng.standard_normal(tuple(da)); B = rng.standard_normal(tuple(db))
    ref = np.tensordot(A, B, axes=(ia, ib))
    ax = (f"{ia[0] + 1}, {ib[0] + 1}" if m == 1 and rng.random() < 0.5
          else f"{[x + 1 for x in ia]}, {[x + 1 for x in ib]}")
    want("contract", "contract(A, B, i, j)", f"contract({put(A)}, {put(B)}, {ax})", ref, 1e-12)

for _ in range(n_cases(100)):
    r = int(rng.integers(2, 6))
    d = [int(x) for x in rng.integers(2, 4, r)]
    i, j = [int(x) for x in rng.permutation(r)[:2]]
    d[j] = d[i]
    T = rng.standard_normal(tuple(d))
    want("contract", "contract(T, i, j)", f"contract({put(T)}, {i + 1}, {j + 1})", np.trace(T, axis1=i, axis2=j), 1e-13)

# 7. arithmetic
for _ in range(n_cases(40)):
    T = rand_tensor(); S = rng.standard_normal(T.shape); a = float(rng.standard_normal()) + 2.0
    t, s = put(T), put(S)
    for name, expr, ref in [("T + S", f"{t} + {s}", T + S), ("T - S", f"{t} - {s}", T - S), ("T * a", f"{t} * {a!r}", T * a),
                            ("a * T", f"{a!r} * {t}", a * T), ("T / a", f"{t} / {a!r}", T / a), ("T + a", f"{t} + {a!r}", T + a),
                            ("a - T", f"{a!r} - {t}", a - T), ("-T", f"-{t}", -T), ("T - 3 (an Int)", f"{t} - 3", T - 3)]:
        want("arithmetic", name, expr, ref)

# 8. co-moments
for _ in range(n_cases(20)):
    Tn, n = int(rng.integers(5, 400)), int(rng.integers(1, 7))
    X = rng.standard_normal((Tn, n)) ** 3 + rng.standard_normal((Tn, n))
    Z = X - X.mean(axis=0)
    x = put(X)
    M3 = np.einsum("ti,tj,tk->ijk", Z, Z, Z) / Tn
    M4 = np.einsum("ti,tj,tk,tl->ijkl", Z, Z, Z, Z) / Tn
    want("moments", "coskew(X)", f"coskew({x})", M3, 1e-12 * max(1.0, np.abs(M3).max()))
    want("moments", "cokurt(X)", f"cokurt({x})", M4, 1e-12 * max(1.0, np.abs(M4).max()))
    w = rng.random(n); w /= w.sum()
    r = X @ w
    wv = put(w)
    lines.append(f"let M3 = coskew({x}); let M4 = cokurt({x}); let w = {wv}; let v = var({x} * w) * ({Tn} - 1) / {Tn};")
    want("moments", "portfolio skewness, w three times into coskew",
         "contract(contract(contract(M3, w, 3, 1), w, 2, 1), w, 1, 1) / v^1.5", stats.skew(r), 1e-10)
    want("moments", "portfolio kurtosis, w four times into cokurt",
         "contract(contract(contract(contract(M4, w, 4, 1), w, 3, 1), w, 2, 1), w, 1, 1) / v^2",
         stats.kurtosis(r, fisher=False), 1e-10)

# 9. third derivatives, written out
a = np.array([0.7, -0.4, 1.1]); x0 = np.array([0.3, 0.5, -0.2])
ref = np.multiply.outer(np.multiply.outer(a, a), a) * np.exp(a @ x0)
want("third", "third of exp(a'x)", f"third(fn x -> exp({float(a[0])!r} * x[1] + {float(a[1])!r} * x[2] + {float(a[2])!r} * x[3]))({put(x0)})",
     ref, 2e-8 * np.abs(ref).max())
# f = x1^2 x2 x3 + sin(x1 x2): the monomial's third derivatives are 2 x3 (112), 2 x2 (113), 2 x1 (123), in every order
x1, x2, x3 = 1.3, -0.6, 0.8
ref = np.zeros((3, 3, 3))
c, s = np.cos(x1 * x2), np.sin(x1 * x2)
g = {(0, 0, 0): -x2 ** 3 * c, (0, 0, 1): -2 * x2 * s - x1 * x2 ** 2 * c, (0, 1, 1): -2 * x1 * s - x1 ** 2 * x2 * c, (1, 1, 1): -x1 ** 3 * c}
mono = {(0, 0, 1): 2 * x3, (0, 0, 2): 2 * x2, (0, 1, 2): 2 * x1}
for i in range(3):
    for j in range(3):
        for k in range(3):
            key = tuple(sorted((i, j, k)))
            ref[i, j, k] = g.get(key, 0.0) + mono.get(key, 0.0)
want("third", "third of x1^2 x2 x3 + sin(x1 x2)", f"third(fn x -> x[1]^2 * x[2] * x[3] + sin(x[1] * x[2]))({put(np.array([x1, x2, x3]))})",
     ref, 2e-8 * np.abs(ref).max())

path = os.path.join(TMP, "s.cz")
with open(path, "w") as f:
    f.write("\n".join(lines) + "\n")
r = subprocess.run([COZY, "-q", path], capture_output=True, text=True, timeout=1800)
if r.returncode != 0 or r.stderr.strip():
    sys.exit("ref_tensor: cozy failed\n" + r.stderr[:3000])

worst = {}; count = {}; shown = 0
for group, name, ref, tol, path, expr in expect:
    got = np.atleast_1d(np.loadtxt(path, delimiter=","))
    rank = int(got[0])
    if rank == 0:
        shape, vals = (), got[1:]
    else:
        shape, vals = tuple(int(x) for x in got[1:1 + rank]), got[1 + rank:]
    # the kind Cozy must return: a number for no axes, an array (two extents) below three, a tensor from three
    want_shape = () if ref.ndim == 0 else ref.shape
    if shape != want_shape or vals.size != ref.size:
        err = float("inf")
    else:
        d = np.abs(vals - ref.reshape(-1))
        err = float("inf") if np.isnan(d).any() or np.isnan(vals).any() else float(d.max()) if d.size else 0.0
    key = (group, name)
    count[key] = count.get(key, 0) + 1
    over = err - tol if err > tol else 0.0
    worst[key] = max(worst.get(key, (0.0, 0.0))[0], err), max(worst.get(key, (0.0, 0.0))[1], tol)
    if over > 0 and shown < 6:
        shown += 1
        print(f"  MISMATCH {name}: error {err:.3g} (tolerance {tol:g}); shape {shape} wanted {want_shape}\n    {expr[:300]}")
    bad += over > 0

for (group, name), (w, tol) in worst.items():
    print(f"  {'ok ' if w <= tol else 'BAD'} {group:10s} {name:48s} {count[(group, name)]:4d} cases, worst {w:.3g} (tolerance up to {tol:g})")
print(f"ref_tensor: {len(expect)} results compared")
if bad:
    print(f"ref_tensor: {bad} DISAGREE"); sys.exit(1)
print("ref_tensor: all agree")
