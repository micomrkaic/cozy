#!/usr/bin/env python3
"""Independent reference for the derivatives of A \\ B, B / A, inv, det and
chol (0.1.90, design entry 43). Not run by `make test`: it needs numpy.

Four checks that share nothing with the rules in eval.c, and little with
each other:

  A. DIRECTIONS. For random A, E1, E2 (and B, F1, F2) of sizes 1 to 40,
     Cozy computes the function at A + eps E1 (dual) and at
     A + eps1 E1 + eps2 E2 (hyper-dual), and its derivative parts are
     compared with numpy:
       first order, by the complex step, f(A + i h E).imag / h, for solve,
       inv and det (numpy's LU is analytic in its entries; no formula for
       the derivative is used); for chol, which is not analytic, by what
       defines its derivative: dL lower triangular with
       dL L' + L dL' = dA;
       second order, by a central difference of complex-step first
       derivatives along the second direction (about 1e-9), and for chol
       by the defining equation again:
       L12 L' + L L12' + L1 L2' + L2 L1' = 0.
     The value part must be the real function's answer to the bit.
  B. ELEMENT BY ELEMENT. For n up to 4, the same scalar functions are
     written a second time in Cozy with no call to det, \\, inv or chol:
     det by Laplace expansion, the inverse by cofactors, the solve by the
     inverse so built, chol by the textbook loop on scalars. The automatic
     differentiation that already existed differentiates those an element
     at a time. Forward gradients, tapegrad and hess of the two versions
     are compared, at regular points and (for det) at singular ones.
  C. THE TAPE AGAINST A DIRECTION. For sizes to 40, tapegrad of a weighted
     sum of each function's output, dotted with a random direction, against
     the forward derivative along that direction (checked in A).
  D. DET NEAR AND AT SINGULAR MATRICES, against exact rational arithmetic
     (det is multilinear in its columns, so its derivatives are sums of
     determinants, taken with Python's Fraction): one singular value from
     1 down to 1e-14 times the others, then exactly singular matrices of
     rank n - 1, n - 2 and 0. First derivatives by dual and by tape,
     second by hyper-dual. Sizes 5 to 7, where the rules are the matrix
     formulas (the inverse, or the SVD), and 2 to 4, where det is expanded.

    python3 tests/ref_adlinalg.py

Drives ./cozy (or $COZY); the verdict is the exit code.
"""
import os
import subprocess
import sys
import tempfile
from fractions import Fraction

import numpy as np

COZY = os.environ.get("COZY", "./cozy")
TMP = tempfile.mkdtemp(prefix="ref-adlinalg-")
rng = np.random.default_rng(20261217)
bad = 0
counts = {}


def lit(M):
    M = np.atleast_2d(np.asarray(M, dtype=float))
    return "[" + "; ".join(", ".join(repr(float(z)) for z in row) for row in M) + "]"


class Session:
    """Collects lines of Cozy and named results; run() returns {name: array}."""

    def __init__(self, prelude=""):
        self.lines = [prelude] if prelude else []
        self.names = []

    def let(self, name, M):
        self.lines.append(f"let {name} = {lit(M)};")

    def do(self, line):
        self.lines.append(line)

    def out(self, name, expr):
        fn = os.path.join(TMP, f"{name}.csv")
        self.names.append(name)
        # a number is written as a 1x1 matrix
        self.lines.append(f'let o_ = {expr}; writecsv("{fn}", if kind(o_) == "Array" then o_ else [o_] end);')

    def run(self):
        path = os.path.join(TMP, "s.cz")
        with open(path, "w") as f:
            f.write("\n".join(self.lines) + "\n")
        r = subprocess.run([COZY, "-q", path], capture_output=True, text=True, timeout=1800)
        if r.returncode != 0 or r.stderr.strip():
            sys.exit("ref_adlinalg: cozy failed\n" + r.stderr[:3000])
        res = {}
        for nm in self.names:
            res[nm] = np.atleast_2d(np.genfromtxt(os.path.join(TMP, f"{nm}.csv"), delimiter=","))
        return res


def check(what, got, ref, rel, scale=None, absl=0.0):
    """|got - ref| <= rel * scale + absl, the scale from the problem; nan fails."""
    global bad
    got = np.asarray(got, dtype=float).ravel()
    ref = np.asarray(ref, dtype=float).ravel()
    counts[what.split(" ")[0]] = counts.get(what.split(" ")[0], 0) + 1
    if got.shape != ref.shape:
        bad += 1
        print(f"  SHAPE {what}: {got.shape} against {ref.shape}")
        return np.inf
    sc = float(np.max(np.abs(ref))) if scale is None else float(scale)
    err = float(np.max(np.abs(got - ref))) if got.size else 0.0
    if not (err <= rel * sc + absl):
        bad += 1
        if bad <= 25:
            print(f"  {what}: off by {err:.3g} (scale {sc:.3g}, allowed {rel * sc + absl:.3g})")
    return err / (sc + 1e-300)


def phi(M):
    return np.tril(M, -1) + np.diag(np.diag(M)) / 2


# ---------------------------------------------------------------- A ------
print("A. derivative parts along directions, against numpy")
S = Session()
casesA = []
for n in (1, 2, 3, 5, 8, 20, 40):
    for m in (1, 3):
        for rep in range(3 if n <= 8 else 1):
            k = len(casesA)
            A = rng.standard_normal((n, n)) + np.sqrt(n) * np.eye(n) * rng.choice([-1.0, 1.0])
            E1, E2 = rng.standard_normal((n, n)), rng.standard_normal((n, n))
            B, F1, F2 = rng.standard_normal((n, m)), rng.standard_normal((n, m)), rng.standard_normal((n, m))
            G = rng.standard_normal((n, n))
            P = G @ G.T + np.eye(n)                       # positive definite
            S1 = rng.standard_normal((n, n)); S1 = S1 + S1.T
            S2 = rng.standard_normal((n, n)); S2 = S2 + S2.T
            casesA.append(dict(n=n, m=m, A=A, E1=E1, E2=E2, B=B, F1=F1, F2=F2, P=P, S1=S1, S2=S2))
            for nm in ("A", "E1", "E2", "B", "F1", "F2", "P", "S1", "S2"):
                S.let(nm, casesA[-1][nm])
            S.do("let dA = A + dual(0, 1) * E1; let dB = B + dual(0, 1) * F1;")
            S.do("let hA = A + hdual(0, 1, 0) * E1 + hdual(0, 0, 1) * E2; let hB = B + hdual(0, 1, 0) * F1 + hdual(0, 0, 1) * F2;")
            S.do("let dP = P + dual(0, 1) * S1; let hP = P + hdual(0, 1, 0) * S1 + hdual(0, 0, 1) * S2;")
            S.out(f"a{k}_solve_v", "dualval(dA \\ dB) - A \\ B")
            S.out(f"a{k}_solve_e", "dualeps(dA \\ dB)")
            S.out(f"a{k}_solveA_e", "dualeps(dA \\ B)")          # only A carries a derivative
            S.out(f"a{k}_solveB_e", "dualeps(A \\ dB)")          # only B does
            S.out(f"a{k}_rdiv_e", "dualeps(dB' / dA)")
            S.out(f"a{k}_inv_v", "dualval(inv(dA)) - inv(A)")
            S.out(f"a{k}_inv_e", "dualeps(inv(dA))")
            S.out(f"a{k}_det_v", "dualval(det(dA)) - det(A)")
            S.out(f"a{k}_det_e", "dualeps(det(dA))")
            S.out(f"a{k}_chol_v", "dualval(chol(dP)) - chol(P)")
            S.out(f"a{k}_chol_e", "dualeps(chol(dP))")
            S.out(f"a{k}_solve_hv", "hdualval(hA \\ hB) - A \\ B")
            S.out(f"a{k}_solve_h", "hdual12(hA \\ hB)")
            S.out(f"a{k}_inv_h", "hdual12(inv(hA))")
            S.out(f"a{k}_det_h", "hdual12(det(hA))")
            S.out(f"a{k}_chol_hv", "hdualval(chol(hP)) - chol(P)")
            S.out(f"a{k}_chol_h", "hdual12(chol(hP))")
R = S.run()
H = 1e-30                                   # the complex step: no subtraction, so no rounding
D = 1e-5                                    # the central difference for the second order
worst1, worst2 = 0.0, 0.0
for k, c in enumerate(casesA):
    n, A, E1, E2, B, F1, F2, P, S1, S2 = (c[x] for x in ("n", "A", "E1", "E2", "B", "F1", "F2", "P", "S1", "S2"))
    tag = f"n={n} m={c['m']}"
    for nm in ("solve_v", "inv_v", "det_v", "chol_v", "solve_hv", "chol_hv"):
        check(f"value {nm} {tag}", R[f"a{k}_{nm}"], np.zeros_like(R[f"a{k}_{nm}"]), 0.0)   # to the bit
    X = np.linalg.solve(A, B)
    Ai = np.linalg.inv(A)
    sX, sI, sD = np.max(np.abs(Ai)) * (np.max(np.abs(F1)) + np.max(np.abs(E1)) * np.max(np.abs(X))) * n, \
        np.max(np.abs(Ai)) ** 2 * np.max(np.abs(E1)) * n * n, abs(np.linalg.det(A)) * np.max(np.abs(Ai)) * np.max(np.abs(E1)) * n * n

    def d1(f, dA, dB):                       # first derivative by the complex step
        return f(A + 1j * H * dA, B + 1j * H * dB).imag / H

    def d2(f):                               # second: difference of first derivatives along direction 2
        def at(t):
            return f(A + t * E2 + 1j * H * E1, B + t * F2 + 1j * H * F1).imag / H
        return (at(D) - at(-D)) / (2 * D)

    fs = lambda a, b: np.linalg.solve(a, b)
    fi = lambda a, b: np.linalg.inv(a)
    fd = lambda a, b: np.linalg.det(a)
    worst1 = max(worst1, check(f"solve first {tag}", R[f"a{k}_solve_e"], d1(fs, E1, F1), 1e-11, sX))
    worst1 = max(worst1, check(f"solve first, A only {tag}", R[f"a{k}_solveA_e"], d1(fs, E1, 0 * F1), 1e-11, sX))
    worst1 = max(worst1, check(f"solve first, B only {tag}", R[f"a{k}_solveB_e"], d1(fs, 0 * E1, F1), 1e-11, sX))
    worst1 = max(worst1, check(f"rdiv first {tag}", R[f"a{k}_rdiv_e"],
                               (np.linalg.solve((A + 1j * H * E1).T, (B + 1j * H * F1))).T.imag / H, 1e-11, sX))
    worst1 = max(worst1, check(f"inv first {tag}", R[f"a{k}_inv_e"], d1(fi, E1, F1), 1e-11, sI))
    worst1 = max(worst1, check(f"det first {tag}", R[f"a{k}_det_e"], d1(fd, E1, F1), 1e-11, sD))
    cA = np.linalg.cond(A)
    worst2 = max(worst2, check(f"solve second {tag}", R[f"a{k}_solve_h"], d2(fs), 1e-6, sX * cA))
    worst2 = max(worst2, check(f"inv second {tag}", R[f"a{k}_inv_h"], d2(fi), 1e-6, sI * cA))
    worst2 = max(worst2, check(f"det second {tag}", R[f"a{k}_det_h"], d2(fd), 1e-6, sD * cA))
    # chol, by what defines it
    L = np.linalg.cholesky(P)
    L1 = R[f"a{k}_chol_e"].reshape(n, n)
    sc = np.max(np.abs(S1))
    check(f"chol first: lower {tag}", np.triu(L1, 1), 0 * L1, 0.0)
    check(f"chol first: dL L' + L dL' = dA {tag}", L1 @ L.T + L @ L1.T, S1, 1e-11 * np.linalg.cond(P), sc)
    L12 = R[f"a{k}_chol_h"].reshape(n, n)
    L2 = L @ phi(np.linalg.solve(L, np.linalg.solve(L, S2).T).T)          # the second direction's dL, from the equation just checked
    check(f"chol second: lower {tag}", np.triu(L12, 1), 0 * L12, 0.0)
    check(f"chol second: L12 L' + L L12' = -(L1 L2' + L2 L1') {tag}", L12 @ L.T + L @ L12.T, -(L1 @ L2.T + L2 @ L1.T),
          1e-10 * np.linalg.cond(P), np.max(np.abs(L1)) * np.max(np.abs(L2)) * n)
print(f"   {len(casesA)} cases, sizes 1 to 40: first order worst {worst1:.2g} of its scale, second order {worst2:.2g} (a difference quotient)")

# ---------------------------------------------------------------- B ------
print("B. the builtins against the same functions written an element at a time")
PRE = r'''
load("autodiff");
let ew_minor = fn A, i, j -> ( let n = size(A)[1]; A[find((1:n) != i), find((1:n) != j)] );
let ew_det = fn A -> ( let n = size(A)[1];
  if n == 1 then A[1, 1] else ( let s = 0 * A[1, 1];
    for j = 1:n do s = s + (-1) ^ (1 + j) * A[1, j] * ew_det(ew_minor(A, 1, j)) end; s ) end );
let ew_inv = fn A -> ( let n = size(A)[1]; let d = ew_det(A); let X = 0 * A;
  for i = 1:n do for j = 1:n do
    X[i, j] = (-1) ^ (i + j) * (if n == 1 then 1 + 0 * d else ew_det(ew_minor(A, j, i)) end) / d end end; X );
let ew_solve = fn A, B -> ew_inv(A) * B;
let ew_chol = fn A -> ( let n = size(A)[1]; let L = 0 * A;
  for i = 1:n do for j = 1:i do ( let s = A[i, j];
    for k = 1:(j - 1) do s = s - L[i, k] * L[j, k] end;
    L[i, j] = if i == j then sqrt(s) else s / L[j, j] end ) end end; L );
let fwd = fn f, x -> ( let k = numel(x); let g = zeros(k, 1);
  for i = 1:k do ( let e = zeros(k, 1); e[i] = 1; g[i] = dualeps(f(x + dual(0, 1) * e)) ) end; g );
'''
S = Session(PRE)
casesB = []


def addB(label, fb, fe, x0):
    k = len(casesB)
    casesB.append(label)
    S.let("x0", np.asarray(x0, dtype=float).reshape(-1, 1))
    S.do(f"let fb = fn x -> {fb};")
    S.do(f"let fe = fn x -> {fe};")
    for tag, f in (("b", "fb"), ("e", "fe")):
        S.out(f"b{k}_{tag}_v", f"{f}(x0)")
        S.out(f"b{k}_{tag}_g", f"fwd({f}, x0)")
        S.out(f"b{k}_{tag}_t", f"tapegrad({f}, x0)")
        S.out(f"b{k}_{tag}_h", f"hess({f})(x0)")


for n in (1, 2, 3, 4):
    for rep in range(3):
        S.let("W", rng.standard_normal((n, n)))
        S.let("w", rng.standard_normal((n, 1)))
        S.let("B0", rng.standard_normal((n, 2)))
        S.let("B1", rng.standard_normal((n, 2)))
        S.let("M0", rng.standard_normal((n, n)) + 2 * np.eye(n))
        S.let("M1", rng.standard_normal((n, n)))
        S.let("M2", rng.standard_normal((n, n)))
        x = rng.standard_normal(n * n) + 2 * np.eye(n).ravel()
        # every entry a variable
        A = f"reshape(x, {n}, {n})"
        addB(f"det n={n}", f"det({A})", f"ew_det({A})", x)
        addB(f"logdet2 n={n}", f"log(det({A}) ^ 2) * x[1]", f"log(ew_det({A}) ^ 2) * x[1]", x)
        addB(f"inv n={n}", f"sum(sum(W .* inv({A})))", f"sum(sum(W .* ew_inv({A})))", x)
        addB(f"solve n={n}", f"sum(sum(sin({A} \\ (B0 + x[1] * B1))))", f"sum(sum(sin(ew_solve({A}, B0 + x[1] * B1))))", x)
        addB(f"rdiv n={n}", f"sum(sum((B0' / {A}) .^ 2))", f"sum(sum((B0' * ew_inv({A})) .^ 2))", x)
        # a few variables, entering through sin and a square: second derivatives of A itself
        y = rng.standard_normal(3)
        A3 = "(M0 + x[1] * M1 + x[2] * x[2] * M2 + sin(x[3]) * M1')"
        addB(f"det(3 vars) n={n}", f"det({A3})", f"ew_det({A3})", y)
        addB(f"solve(3 vars) n={n}", f"sum(w' * ({A3} \\ (B0 * x[1] + B1 * exp(x[2]))))",
             f"sum(w' * ew_solve({A3}, B0 * x[1] + B1 * exp(x[2])))", y)
        addB(f"inv(3 vars) n={n}", f"sum(sum(W .* inv({A3})))", f"sum(sum(W .* ew_inv({A3})))", y)
        # chol of G'G + I
        Gm = f"(reshape(x, {n}, {n}))"
        Pm = f"({Gm}' * {Gm} + eye({n}))"
        addB(f"chol n={n}", f"sum(sum(W .* chol({Pm})))", f"sum(sum(W .* ew_chol({Pm})))", x)
        addB(f"chol, lower triangle only n={n}", f"sum(sum(W .* chol({Pm} + x[1] * 0.01 * M1)))",
             f"sum(sum(W .* ew_chol({Pm} + x[1] * 0.01 * M1)))", x)
        addB(f"logdet by chol n={n}", f"2 * sum(log(diag(chol({Pm}))))", f"log(ew_det({Pm}))", x)
        addB(f"gaussian n={n}", f"(let P = {Pm}; let L = chol(P); let z = L \\ w; -sum(log(diag(L))) - 0.5 * sum(z .* z))",
             f"(let P = {Pm}; -0.5 * log(ew_det(P)) - 0.5 * sum(w .* (ew_inv(P) * w)))", x)
# det at singular matrices: rank n - 1, n - 2, 0
sing = []
for n in (2, 3, 4):
    for rank in range(0, n):
        for rep in range(2):
            Lf = rng.integers(-3, 4, size=(n, rank)).astype(float)
            Rf = rng.integers(-3, 4, size=(rank, n)).astype(float)
            M = Lf @ Rf if rank else np.zeros((n, n))
            if np.linalg.matrix_rank(M) != rank:
                continue
            sing.append((n, rank))
            addB(f"det singular n={n} rank={rank}", f"det(reshape(x, {n}, {n}))", f"ew_det(reshape(x, {n}, {n}))", M.ravel())
RB = S.run()
wg = wt = wh = 0.0
for k, label in enumerate(casesB):
    v = RB[f"b{k}_e_v"]
    sc = 1.0 + float(np.max(np.abs(RB[f"b{k}_e_g"]))) + float(np.max(np.abs(RB[f"b{k}_e_h"])))
    check(f"B value {label}", RB[f"b{k}_b_v"], v, 1e-10, 1.0 + abs(float(v.ravel()[0])))
    wg = max(wg, check(f"B forward {label}", RB[f"b{k}_b_g"], RB[f"b{k}_e_g"], 1e-9, sc))
    wt = max(wt, check(f"B tape {label}", RB[f"b{k}_b_t"], RB[f"b{k}_e_g"], 1e-9, sc))
    wh = max(wh, check(f"B hess {label}", RB[f"b{k}_b_h"], RB[f"b{k}_e_h"], 1e-8, sc))
    check(f"B elementwise tape = forward {label}", RB[f"b{k}_e_t"], RB[f"b{k}_e_g"], 1e-9, sc)
print(f"   {len(casesB)} functions, n = 1 to 4, {len(sing)} of them det at a singular matrix: "
      f"forward worst {wg:.2g}, tape {wt:.2g}, hess {wh:.2g}")
if len(sing) < 10:
    sys.exit("ref_adlinalg: too few singular cases generated")

# ---------------------------------------------------------------- C ------
print("C. tapegrad against the forward derivative along a random direction")
S = Session('load("autodiff");')
nC = 0
for n in (1, 2, 5, 12, 40):
    S.let("W", rng.standard_normal((n, n)))
    S.let("W2", rng.standard_normal((n, 2)))
    S.let("B0", rng.standard_normal((n, 2)))
    S.let("x0", (rng.standard_normal((n, n)) + np.sqrt(n) * np.eye(n)).reshape(-1, 1))
    S.let("v", rng.standard_normal((n * n, 1)))
    A = f"reshape(x, {n}, {n})"
    P = f"({A}' * {A} + eye({n}))"
    fns = {
        "solve": f"sum(sum(W2 .* ({A} \\ (B0 + x[1] * B0 .* B0))))",
        "rdiv": f"sum(sum(W2' .* (B0' / {A})))",
        "inv": f"sum(sum(W .* inv({A})))",
        "det": f"det({A}) * x[min(2, numel(x))]",
        "chol": f"sum(sum(W .* chol({P})))",
        "chain": f"sum(sum(W .* inv(chol({P}) * {A}'))) + log(det({P}))",
    }
    for nm, body in fns.items():
        S.do(f"let f = fn x -> {body};")
        S.out(f"c{nC}_t", "tapegrad(f, x0)' * v")
        S.out(f"c{nC}_f", "dualeps(f(x0 + dual(0, 1) * v))")
        S.out(f"c{nC}_s", "sqrt(sum(tapegrad(f, x0) .^ 2)) * sqrt(sum(v .^ 2))")
        nC += 1
RC = S.run()
wc = 0.0
for k in range(nC):
    wc = max(wc, check("C tape.v = forward", RC[f"c{k}_t"], RC[f"c{k}_f"], 1e-10, float(RC[f"c{k}_s"].ravel()[0])))
print(f"   {nC} functions, sizes 1 to 40: worst {wc:.2g} of |grad| |v|")

# ---------------------------------------------------------------- D ------
print("D. det near and at singular matrices, against exact rational arithmetic")


def fdet(M):
    M = [r[:] for r in M]
    n = len(M)
    d = Fraction(1)
    for c in range(n):
        p = next((r for r in range(c, n) if M[r][c] != 0), None)
        if p is None:
            return Fraction(0)
        if p != c:
            M[c], M[p] = M[p], M[c]
            d = -d
        d *= M[c][c]
        for r in range(c + 1, n):
            f = M[r][c] / M[c][c]
            if f:
                M[r] = [a - f * b for a, b in zip(M[r], M[c])]
    return d


def exact(A, E1, E2):
    n = A.shape[0]
    fr = lambda X: [[Fraction(float(x)) for x in r] for r in X]
    Af, E1f, E2f = fr(A), fr(E1), fr(E2)

    def rep(M, k, E):
        M = [r[:] for r in M]
        for i in range(n):
            M[i][k] = E[i][k]
        return M
    d1 = sum(fdet(rep(Af, k, E1f)) for k in range(n))
    d2 = sum(fdet(rep(Af, k, E2f)) for k in range(n))
    d12 = sum(fdet(rep(rep(Af, k, E1f), l, E2f)) for k in range(n) for l in range(n) if k != l)
    return float(d1), float(d2), float(d12)


S = Session('load("autodiff");')
casesD = []
for lc in list(range(0, 15, 2)) + ["rank n-1", "rank n-2", "zero", "zero row", "equal columns"]:
    for rep in range(8):
        # up to 4 x 4 det is differentiated as a polynomial; from 5 x 5 by
        # the inverse or the SVD. Both are wanted here, mostly the second.
        n = int(rng.integers(5, 8)) if rep < 6 else int(rng.integers(2, 5))
        if isinstance(lc, int):
            U, _ = np.linalg.qr(rng.standard_normal((n, n)))
            V, _ = np.linalg.qr(rng.standard_normal((n, n)))
            s = rng.uniform(0.5, 2, size=n)
            s[-1] = 10.0 ** (-lc)
            A = U @ np.diag(s) @ V.T
        elif lc in ("zero row", "equal columns"):
            # rank n - 1 with a pivot that is EXACTLY zero under any elimination:
            # the determinant comes back 0.0 and the cofactors must come from
            # the SVD (a product of small integers can leave 1e-17 instead, and
            # the inverse then serves)
            A = rng.standard_normal((n, n))
            if lc == "zero row":
                A[int(rng.integers(0, n))] = 0.0
            else:
                i, j = rng.choice(n, size=2, replace=False)
                A[:, j] = A[:, i]
        else:
            rank = {"rank n-1": n - 1, "rank n-2": n - 2, "zero": 0}[lc]
            A = (rng.integers(-3, 4, size=(n, rank)) @ rng.integers(-3, 4, size=(rank, n))).astype(float) if rank else np.zeros((n, n))
            if np.linalg.matrix_rank(A) != rank:
                continue
        E1, E2 = rng.standard_normal((n, n)), rng.standard_normal((n, n))
        k = len(casesD)
        casesD.append((lc, n, A, E1, E2))
        S.let("A", A); S.let("E1", E1); S.let("E2", E2)
        S.out(f"d{k}_1", "dualeps(det(A + dual(0, 1) * E1))")
        S.out(f"d{k}_12", "hdual12(det(A + hdual(0, 1, 0) * E1 + hdual(0, 0, 1) * E2))")
        S.out(f"d{k}_t", "tapegrad(fn t -> det(A + t[1] * E1 + t[2] * E2), [0; 0])")
RD = S.run()
by = {}
for k, (lc, n, A, E1, E2) in enumerate(casesD):
    x1, x2, x12 = exact(A, E1, E2)
    sv = np.sort(np.linalg.svd(A, compute_uv=False))
    sc = float(np.prod(sv[1:])) if not isinstance(lc, str) else 1.0 + abs(x1) + abs(x12)     # the size of a cofactor
    e1 = check(f"D first (dual) cond=1e{lc}", RD[f"d{k}_1"], [x1], 1e-11, sc)
    et = check(f"D first (tape) cond=1e{lc}", RD[f"d{k}_t"], [x1, x2], 1e-11, sc)
    e2 = check(f"D second (hyper-dual) cond=1e{lc}", RD[f"d{k}_12"], [x12], 1e-10, sc)
    w = by.setdefault(lc, [0.0, 0.0, 0.0])
    w[0], w[1], w[2] = max(w[0], e1), max(w[1], et), max(w[2], e2)
for lc, w in by.items():
    name = f"smallest singular value 1e-{lc:<2}" if isinstance(lc, int) else f"exactly singular, {lc:<8}"
    print(f"   {name}: first {w[0]:.1e} (tape {w[1]:.1e}), second {w[2]:.1e}")
if len(casesD) < 50:
    sys.exit("ref_adlinalg: too few cases in D")

print("checks made: " + ", ".join(f"{k} {v}" for k, v in sorted(counts.items())))
if min(counts.get(k, 0) for k in ("value", "solve", "inv", "det", "chol", "rdiv", "B", "C", "D")) < 10:
    sys.exit("ref_adlinalg: a group of checks is nearly empty")
if bad:
    sys.exit(f"ref_adlinalg: {bad} FAILURES")
print("ref_adlinalg: all agree")
