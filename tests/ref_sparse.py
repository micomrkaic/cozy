#!/usr/bin/env python3
"""Independent reference for the sparse direct solve and eigs (0.1.82):
scipy.sparse.linalg. Not run by `make test` (it needs scipy).

  1. S \\ b, lu(S) and lusolve against SuperLU (spsolve) on matrices of
     several structures: tridiagonal, banded, a grid Laplacian, random with
     a strong diagonal, random with a ZERO diagonal (pivoting is forced), a
     permutation, block diagonal; several right-hand sides at once; and the
     identity A[p, q] = L U, exactly as lu returns it;
  2. singular matrices are refused (a zero row, two equal rows);
  3. eigs against ARPACK (eigsh / eigs) and against dense eigenvalues:
     largest, nearest a shift, symmetric and not, sparse and dense.

    python3 tests/ref_sparse.py

Matrices go to Cozy as triplet files with every digit.
"""
import os
import subprocess
import sys
import tempfile

import numpy as np
import scipy.sparse as sp
import scipy.sparse.linalg as sla

COZY = os.environ.get("COZY", "./cozy")
TMP = tempfile.mkdtemp(prefix="ref-sparse-")
rng = np.random.default_rng(20261217)
bad = 0


def cozy(script):
    path = os.path.join(TMP, "s.cz")
    with open(path, "w") as f:
        f.write(script)
    r = subprocess.run([COZY, "-q", path], capture_output=True, text=True, timeout=1800)
    if r.returncode != 0 or r.stderr.strip():
        sys.exit("ref_sparse: cozy failed\n" + script[:600] + "\n" + r.stderr[:2000])
    return r.stdout


def report(name, w, tol):
    global bad
    w = float("inf") if w != w else float(w)
    ok = w <= tol
    bad += not ok
    print(f"  {'ok ' if ok else 'BAD'} {name:56s} worst {w:.3g}  (tolerance {tol:g})")


def put(tag, A):
    """Write A as triplets; return the Cozy expression that rebuilds it."""
    C = sp.coo_matrix(A)
    f = os.path.join(TMP, f"{tag}.csv")
    np.savetxt(f, np.column_stack([C.row + 1, C.col + 1, C.data]), delimiter=",", fmt="%.17g")
    n = A.shape[0]
    return f'(fn -> ( let t = readcsv("{f}"); sparse(int(t[:, 1]), int(t[:, 2]), t[:, 3], {n}, {n}) ))()'


def lap2d(m):
    T = sp.diags([4 * np.ones(m), -np.ones(m - 1), -np.ones(m - 1)], [0, 1, -1])
    return (sp.kron(sp.identity(m), T) - sp.kron(sp.diags([np.ones(m - 1), np.ones(m - 1)], [1, -1]), sp.identity(m))).tocsr()


def cases():
    n = 300
    yield "tridiagonal", sp.diags([2 * np.ones(n), -np.ones(n - 1), -np.ones(n - 1)], [0, 1, -1]).tocsr()
    yield "banded, unsymmetric", sp.diags([rng.normal(size=n) + 6, rng.normal(size=n - 1), rng.normal(size=n - 3), rng.normal(size=n - 7)], [0, 1, -3, 7]).tocsr()
    yield "grid Laplacian 20x20", lap2d(20)
    yield "random, strong diagonal", (sp.random(n, n, 0.02, random_state=rng) + 5 * sp.identity(n)).tocsr()
    R = sp.random(n, n, 0.03, random_state=rng).tolil()
    R.setdiag(0)
    P = sp.identity(n).tocsr()[rng.permutation(n)]
    yield "random, zero diagonal", (R + 3 * P).tocsr()
    yield "a permutation", sp.identity(40).tocsr()[rng.permutation(40)] * 2.5
    yield "block diagonal", sp.block_diag([lap2d(6), sp.identity(5) * 3, sp.random(30, 30, 0.2, random_state=rng) + 4 * sp.identity(30)]).tocsr()
    yield "badly scaled rows", (sp.diags(10.0 ** rng.uniform(-6, 6, n)) @ (sp.random(n, n, 0.02, random_state=rng) + 5 * sp.identity(n))).tocsr()


# --- 1. the direct solve ---------------------------------------------------------
lines, runs = [], []
for k, (name, A) in enumerate(cases()):
    n = A.shape[0]
    B = rng.normal(size=(n, 3))
    fb = os.path.join(TMP, f"b{k}.csv")
    np.savetxt(fb, B, delimiter=",", fmt="%.17g")
    lines.append(f'let A = {put(f"a{k}", A)}; let B = readcsv("{fb}"); let X = A \\ B; let F = lu(A); let D = dense(A);')
    lines.append(f'writecsv("{TMP}/x{k}.csv", X); writecsv("{TMP}/m{k}.csv", [max(max(abs(dense(F.L) * dense(F.U) - D[F.p, F.q]))), '
                 f'max(max(abs(lusolve(F, B) - X))), max(abs(A \\ B[:, 1] - X[:, 1]))]);')
    runs.append((name, A, B, k))
cozy("\n".join(lines))
wx = wr = wl = ws = 0.0
for name, A, B, k in runs:
    X = np.loadtxt(f"{TMP}/x{k}.csv", delimiter=",", ndmin=2)
    ref = sla.spsolve(A.tocsc(), B)
    sc = 1 + np.max(np.abs(ref))
    e = np.max(np.abs(X - ref)) / sc
    r = np.max(np.abs(A @ X - B)) / (np.max(np.abs(A)) * np.max(np.abs(X)) + np.max(np.abs(B)))
    m = np.loadtxt(f"{TMP}/m{k}.csv", delimiter=",").ravel()
    cond = np.linalg.cond(A.toarray())
    print(f"      {name:28s} n = {A.shape[0]:4d}  cond {cond:8.1e}  against SuperLU {e:8.1e}  residual {r:8.1e}  |LU - A[p,q]| {m[0]:8.1e}")
    wx = max(wx, e / (cond * 1e-16 + 1e-16) * 1e-16 / 100)       # within 100 x cond x eps
    wr = max(wr, r)
    wl = max(wl, m[0] / np.max(np.abs(A)))
    ws = max(ws, m[1] / sc, m[2] / sc)
report("against SuperLU, in units of 100 * cond * eps", wx / 1e-16, 1)
report("backward error of S \\ B (relative residual)", wr, 1e-13)
report("L U = A[p, q] as lu returns them (relative)", wl, 1e-13)
report("lusolve(lu(S), B), and one column, equal S \\ B", ws, 1e-12)

# --- 2. singular matrices are refused ---------------------------------------------
Z = sp.lil_matrix(sp.random(50, 50, 0.1, random_state=rng) + sp.identity(50))
Z[7, :] = 0
E = sp.lil_matrix(sp.random(50, 50, 0.1, random_state=rng) + sp.identity(50))
E[9, :] = E[3, :]
out = cozy(f'let Z = {put("z", Z.tocsr())}; let E = {put("e", E.tocsr())}; let b = ones(50, 1);\n'
           'print("{}", if try(fn -> Z \\ b).ok then 1 else 0 end); print("{}", if try(fn -> E \\ b).ok then 1 else 0 end); '
           'print("{}", if try(fn -> lu(Z)).ok then 1 else 0 end);').split()
report("a zero row, two equal rows: refused (3 calls)", sum(int(float(v)) for v in out), 0)

# --- 3. eigs ------------------------------------------------------------------------
def eig_err(got, ref):
    """Each wanted eigenvalue is matched to the nearest reference one."""
    got, ref = np.atleast_1d(got), np.atleast_1d(ref)
    return max(float(np.min(np.abs(ref - g))) for g in got) / (1 + np.max(np.abs(ref)))


n = 500
S1 = lap2d(22)
S2 = sp.random(n, n, 0.02, random_state=rng); S2 = (S2 + S2.T + sp.diags(rng.normal(size=n) * 3)).tocsr()
N1 = (sp.random(n, n, 0.02, random_state=rng) + sp.diags(np.linspace(1, 9, n))).tocsr()
Dn = rng.normal(size=(120, 120))
lines = ['load("sparselin");',
         f'let S1 = {put("s1", S1)}; let S2 = {put("s2", S2)}; let N1 = {put("n1", N1)}; let Dn = readcsv("{TMP}/dn.csv");',
         'let out = fn tag, r, A -> ( writecsv("' + TMP + '/ev_" + tag + "_re.csv", real(r.values)); writecsv("' + TMP + '/ev_" + tag + "_im.csv", imag(r.values)); '
         'let R = A * r.vectors - r.vectors * diag(r.values); writecsv("' + TMP + '/er_" + tag + ".csv", [max(max(abs(R))), if r.converged then 1 else 0 end, max(abs(sqrt(real(sum(conj(r.vectors) .* r.vectors, 1))) - 1))]); 0 );']
np.savetxt(f"{TMP}/dn.csv", Dn, delimiter=",", fmt="%.17g")
JOBS = [("s1_lm", "S1", "dense(S1)", "eigs(S1, 5)"), ("s1_sm", "S1", "dense(S1)", "eigs(S1, 5, 0)"),
        ("s2_lm", "S2", "dense(S2)", "eigs(S2, 6)"), ("s2_sh", "S2", "dense(S2)", "eigs(S2, 4, 1.3)"),
        ("n1_lm", "N1", "dense(N1)", "eigs(N1, 5)"), ("n1_sh", "N1", "dense(N1)", "eigs(N1, 4, 5.05)"),
        ("dn_lm", "Dn", "Dn", "eigs(Dn, 4)"), ("dn_sh", "Dn", "Dn", "eigs(Dn, 3, 0.5 + 2i)")]
for tag, _, dn, call in JOBS:
    lines.append(f'out("{tag}", {call}, {dn});')
cozy("\n".join(lines))
mats = {"S1": S1.toarray(), "S2": S2.toarray(), "N1": N1.toarray(), "Dn": Dn}
alle = {k: np.linalg.eigvals(v) for k, v in mats.items()}
we = wres = wn = 0.0
conv = 0
for tag, mname, _, call in JOBS:
    vals = np.loadtxt(f"{TMP}/ev_{tag}_re.csv", delimiter=",", ndmin=1).ravel() + 1j * np.loadtxt(f"{TMP}/ev_{tag}_im.csv", delimiter=",", ndmin=1).ravel()
    res, cv, nrm = np.loadtxt(f"{TMP}/er_{tag}.csv", delimiter=",").ravel()
    ev = alle[mname]
    k = len(vals)
    if "sh" in tag or "sm" in tag:
        sigma = {"s1_sm": 0, "s2_sh": 1.3, "n1_sh": 5.05, "dn_sh": 0.5 + 2j}[tag]
        want = ev[np.argsort(np.abs(ev - sigma))[:k]]
    else:
        want = ev[np.argsort(-np.abs(ev))[:k]]
    # the same SET of eigenvalues, each way. A real matrix has its complex
    # eigenvalues in conjugate pairs of equal magnitude: when the k-th and
    # the (k+1)-th are such a pair, "the k largest" may hold either, so a
    # real problem is compared with the imaginary parts folded.
    if tag != "dn_sh":
        vals, want = vals.real + 1j * np.abs(vals.imag), want.real + 1j * np.abs(want.imag)
    e = max(eig_err(vals, want), eig_err(want, vals))
    print(f"      {call:24s} eigenvalues {e:8.1e}  residual {res:8.1e}  converged {int(cv)}")
    we, wres, wn = max(we, e), max(wres, res / (1 + np.max(np.abs(ev)))), max(wn, nrm)
    conv += 1 - int(cv)
report("eigenvalues against dense eig (the wanted set)", we, 1e-8)
report("residual A x - lambda x (relative)", wres, 1e-8)
report("eigenvectors of unit length", wn, 1e-12)
report("converged, all 8", conv, 0)
la = sla.eigsh(S2.tocsc(), 6, which="LM")[0]
report("ARPACK eigsh agrees with dense eig on the same set", eig_err(la, alle["S2"][np.argsort(-np.abs(alle["S2"]))[:6]]), 1e-8)

print("ref_sparse:", "all agree" if not bad else f"{bad} group(s) DISAGREE")
sys.exit(1 if bad else 0)
