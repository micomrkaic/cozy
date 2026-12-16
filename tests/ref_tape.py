#!/usr/bin/env python3
"""Reverse mode against forward mode (0.1.85). The reference is the
language's own dual numbers: wherever tapegrad answers, its gradient must be
the forward pass's to rounding; where the forward pass refuses, tapegrad
must refuse; and tapegrad may refuse where forward answers (grad then takes
the forward pass), but never answer differently.

  1. THE SWEEP. Every builtin in doc/builtins.tsv and every operator form
     of the kind sweep, applied to values made from the variable x (the
     vector, an element, its transpose, a matrix of it, a slice) and to
     constants, in one, two and three arguments; the result is made a
     number by summing whatever numbers it holds. Each is differentiated
     both ways at a point.
  2. COMPOSITES. Generated expressions several operations deep, mixing
     elementwise functions, products, sums, indexing and matrix products,
     at 2 to 40 variables.
  3. A likelihood of each kind the tape is for (Poisson, logit, least
     squares with a matrix product), against the formula.

The script fails on a disagreement, on a case where the tape answers and
forward mode does not, or if any part compared too few cases to mean
anything. It prints which operations the tape does not reach (those fall
back to forward mode: slower, not wrong).

    python3 tests/ref_tape.py
"""
import os
import random
import re
import subprocess
import sys
import tempfile

os.chdir(os.path.join(os.path.dirname(__file__), ".."))
COZY = os.environ.get("COZY", "./cozy")
TMP = tempfile.mkdtemp(prefix="ref-tape-")
rnd = random.Random(20261215)

SKIP = {
    "input", "pause", "quit", "exit", "cd", "run", "load", "save", "demo", "manual", "book",
    "packeur", "tutor", "edit", "plot", "hist", "scatter", "clear", "keep", "ls", "pwd",
    "system", "help", "lookfor", "who", "workbench", "rng", "tic", "toc", "error", "assert",
    "fopen", "wait", "sleep", "eval", "source", "keyboard", "getline", "more", "page", "shell",
    "writecsv", "readcsv", "readtable", "writetable",
    "tapegrad", "pmap", "print", "disp", "format", "today", "now", "rand", "randn", "randi", "whos", "whov", "whof", "whor",
    "version", "buildinfo", "names", "fred", "tensor",
}
names = [l.split("\t")[0] for l in open("doc/builtins.tsv") if l.strip() and not l.startswith("#")]
names = [n for n in names if n not in SKIP]

VARS = ["x", "x[2]", "x'", "[x, 2 * x]", "x * x'", "x[1 : 2]", "x .^ 2", "[x[1], x[2]; x[3], x[1] + 3]"]
CONS = ["2", "1.5", "[1.5; 2.5; 3.5]", "[1.0, 2; 3, 4]", "3"]
exprs = []
for nm in names:
    for a in VARS:
        exprs.append(f"{nm}({a})")
        for b in CONS[:3]:
            exprs += [f"{nm}({a}, {b})", f"{nm}({b}, {a})"]
        for b in VARS[:3]:
            exprs.append(f"{nm}({a}, {b})")
        exprs += [f"{nm}({a}, 2, 1)", f"{nm}(2, {a}, 1)", f"{nm}(1, 2, {a})", f"{nm}((fn v -> v * v), {a})", f"{nm}({a}, (fn v -> v * v))"]
FORMS = ["-X", "X ^ 2", "2 ^ X", "X .^ 2", "X .^ X", "X'", "X * N", "N * X", "X / N", "N ./ X", "X ./ N", "X .* N", "X .* X", "X + N",
         "N - X", "X * X'", "X' * X", "[X; N]", "[X, N]", "X[1]", "X[end]", "X ~> (fn b -> b * b)", "X |> sum",
         "(let kx = [1.0; 2.0; 3.0]; kx[1] = X[1]; kx)", "(let kx = X; kx[1] = 2; kx)", "if X[1] > 1 then X[1] ^ 2 else X[1] end",
         "(let s = 0; for i = 1 : numel(X) do s = s + X[i] ^ 2 end; s)", "min(X)", "max(X)", "sort(X)", "cumsum(X)", "prod(X)",
         "mean(X)", "sum(X, 1)", "sum(X, 2)", "max(X, [], 1)", "pick(X > 1.2, X, N)", "pick(X > 1.2, N, X)", "X > 1", "X == X",
         "dualval(X) .* X", "str(X)", "scalar(X[1]) * X", "tile(X, 2)", "reshape(X, 1, numel(X))", "diag(X)", "kron(X, X)",
         "map(fn v -> v ^ 3, X)", "sum[k = 1:3] X[k] ^ k", "X[[3, 1]]", "X[X > 1.2]", "X \\ N", "N \\ X", "det(X * X')", "inv(X * X' + eye(3))",
         "norm(X)", "abs(X)", "sqrt(X)", "exp(X) ./ (1 + exp(X))", "log(X) + lgamma(X)", "atan2(X, N)", "hypot(X, 2)", "X & (X > 1)",
         "chol(X * X' + eye(3))", "(X * X' + eye(3)) \\ N", "[1.5, 2.5, 3.5] / (X * X' + eye(3))", "log(det(X * X' + eye(3)))",
         "sum(log(diag(chol(X * X' + eye(3)))))", "!(X > 1)", "X : 3", "floor(X) + X", "sign(X) .* X", "round(X) .* X", "mod(X, 2)", "interp1([0.0; 1; 2], [1.0; 3; 2], X[1] / 2)",
         "interp1([0.0; 1; 2], X, 0.7)", "trace(X * X')", "dot(X, X)", "var(X)", "std(X)", "median(X)", "cov(X, X)", "fft(X)"]
for f in FORMS:
    for a in VARS:
        for b in CONS[:3]:
            exprs.append(f.replace("X", f"({a})").replace("N", b))
            if "N" not in f:
                break
n_sweep = len(exprs)

# composites
UN = ["exp", "log", "sqrt", "sin", "cos", "tanh", "abs", "lgamma", "erf", "atan"]
def comp(depth, n):
    if depth == 0:
        return rnd.choice(["x", "x", "(x .* x)", "(x + 1.5)", f"(M{n} * x)", "x[end : -1 : 1]"])
    k = rnd.random()
    a = comp(depth - 1, n)
    if k < 0.3:
        return f"{rnd.choice(UN)}(abs({a}) + 0.5)"
    if k < 0.55:
        return f"({a} {rnd.choice(['+', '-', '.*', './'])} ({comp(depth - 1, n)} + 2.5))"
    if k < 0.65:
        return f"(M{n} * {a})"
    if k < 0.75:
        return f"cumsum({a})"
    if k < 0.85:
        return f"({a} .^ {rnd.choice(['2', '3', '0.5', '1.5'])} + {a})" if "abs" in a or True else a
    if k < 0.93:
        return f"pick({a} > 1, {a}, {a} .* 2)"
    return f"({a} * sum({a}) / {n})"
composites = []
for _ in range(250):
    n = rnd.choice([2, 3, 5, 8, 13, 40])
    composites.append((n, f"sum(abs({comp(rnd.choice([1, 2, 3, 4]), n)}) + 0.25)"))

lines = ['load("autodiff");',
         'let S = fn v -> try(fn -> ( let w = v .* 1.0; if ndims(w) == 2 then sum(w) else w end ), 0.0);',
         'let fwd = fn f, x -> map(fn i -> dualeps(f(dual(x, float((1 : numel(x))\' == i)))), (1 : numel(x))\');',
         'let cmp = fn k, f, x -> ( let rt = try(fn -> tapegrad(f, x)); let rf = try(fn -> fwd(f, x));'
         ' let fin = rf.ok & try(fn -> all(isfinite(rf.value)), false);'
         ' let d = if rt.ok & fin then max(abs(rt.value - rf.value)) / (1e-3 + max(abs(rf.value))) else -1 end;'
         ' let z = if fin then max(abs(rf.value)) > 0 else false end;'
         ' print(fmt("@@ {} {} {} {} {:.3e} {}", k, rt.ok, rf.ok, fin, d, z)); if !rt.ok then print("@E", k, rt.error) end );',
         'let x0 = [1.3; 0.7; 2.1];']
for n in [2, 3, 5, 8, 13, 40]:
    lines.append(f"rng({n}); let M{n} = randn({n}, {n}) / {n}; let x{n} = rand({n}, 1) + 0.6;")
for k, e in enumerate(exprs):
    lines.append(f"cmp({k}, fn x -> S({e}), x0);")
for j, (n, e) in enumerate(composites):
    lines.append(f"cmp({n_sweep + j}, fn x -> {e}, x{n});")
# likelihoods against their formulas
lines += [
    "rng(5); let X = randn(3000, 30) / 5; let b = randn(30, 1) / 3; let y = floor(exp(X * b) + rand(3000, 1)); let z = float(rand(3000, 1) > 0.5);",
    'let rel = fn g, a -> max(abs(g - a)) / max(abs(a));',
    'print("@L poisson", rel(tapegrad(fn b -> ( let e = X * b; sum(y .* e - exp(e)) ), b), X\' * (y - exp(X * b))));',
    'print("@L logit", rel(tapegrad(fn b -> ( let e = X * b; sum(z .* e - log(1 + exp(e))) ), b), X\' * (z - 1 ./ (1 + exp(-(X * b))))));',
    'print("@L least squares", rel(tapegrad(fn b -> ( let r = y - X * b; sum(r .* r) ), b), -2 * X\' * (y - X * b)));',
    'print("@L ridge through grad", rel(grad(fn b -> ( let r = y - X * b; sum(r .* r) + 0.5 * sum(b .* b) ))(b), -2 * X\' * (y - X * b) + b));',
    'let W = randn(30, 30) / 6; print("@L two products", rel(tapegrad(fn b -> sum((X * (W * b)) .^ 2), b), 2 * W\' * (X\' * (X * (W * b)))));',
    'print("@L quadratic form", rel(tapegrad(fn b -> (b\' * W * b)[1, 1], b), (W + W\') * b));',
]
path = os.path.join(TMP, "s.cz")
open(path, "w").write("\n".join(lines) + "\n")
r = subprocess.run([COZY, "-q", path], capture_output=True, text=True, timeout=3000)
if r.returncode != 0 or r.stderr.strip():
    sys.exit("ref_tape: cozy failed\n" + r.stderr[:3000])

res = {}; errs = {}
for l in r.stdout.splitlines():
    if l.startswith("@@ "):
        k, t, f, fin, d, z = l.split()[1:]
        res[int(k)] = (t == "true", f == "true", fin == "true", float(d), z == "true")
    elif l.startswith("@E "):
        k, _, msg = l[3:].partition(" ")
        errs[int(k)] = msg
allx = exprs + [c[1] for c in composites]
# x * x' is singular by construction: its inverse, and a system with it on
# the left, have no answer. Where elimination happens not to meet an exactly
# zero pivot (the built-in kernels; KNOWN_LIMITATIONS, "singular only to
# rounding") both modes return numbers of size 1e16, and the derivatives of
# those have no reason to agree. Since 0.1.90 both modes differentiate \ and
# inv, so the sweep meets these. They are counted, not compared.
def singular_by_construction(e):
    return e.startswith("inv(x * x')") or e.startswith("(x * x') \\")
# det(X * X') with X a column (or two proportional ones) is zero for every x,
# and so is its gradient. Both modes return what cancellation leaves of a
# cofactor of a rank-one matrix, about 1e-13 here, by sums taken in different
# orders; against a true gradient of nothing the difference is all of it
# (4.99e-10 of the measure's floor on OpenBLAS, 1e-9 allowed). Counted, not
# compared. det(X * X') with X square is regular and is compared.
RANK_ONE = ["(x)", "([x, 2 * x])", "(x * x')", "(x[1 : 2])", "(x .^ 2)"]
def zero_by_construction(e):
    return any(e == f"det({v} * {v}')" for v in RANK_ONE)
n_singular = 0
n_zero = 0
bad = 0; both = 0; moving = 0; tape_only = []; fwd_only = {}; neither = 0; worst = 0.0
if len(res) != len(allx):
    sys.exit(f"ref_tape: {len(res)} results for {len(allx)} expressions")
for k, e in enumerate(allx):
    t, f, fin, d, z = res[k]
    if t and fin and singular_by_construction(e):
        n_singular += 1
    elif t and fin and zero_by_construction(e):
        n_zero += 1
    elif t and fin:
        both += 1; worst = max(worst, d); moving += z
        if not d <= 1e-9:
            bad += 1
            if bad <= 8: print(f"  DISAGREE ({d:.3g}): {e}")
    elif t and not f:
        tape_only.append(e)
    elif f and not t:
        fwd_only.setdefault(re.sub(r"\d+", "N", errs.get(k, "?"))[:70], []).append(e)
    else:
        neither += 1
nz = sum(1 for k in range(len(allx)) if res[k][0] and res[k][2] and res[k][3] >= 0)
print(f"ref_tape: {len(exprs)} sweep expressions and {len(composites)} composites")
print(f"  both answer: {both}, {moving} of them with a gradient that is not zero (worst relative difference {worst:.2e}); neither: {neither}")
print(f"  not compared, a singular matrix inverted or divided by: {n_singular}")
print(f"  not compared, the determinant of a rank-one product (zero, with a zero gradient): {n_zero}")
if n_singular > 4 or n_zero > 5:
    bad += 1
    print("  too many expressions excused as singular")
print(f"  forward answers and the tape declines (grad falls back): {sum(len(v) for v in fwd_only.values())}")
for why, es in sorted(fwd_only.items(), key=lambda kv: -len(kv[1])):
    print(f"    {len(es):5d}  {why}   e.g. {es[0][:60]}")
comp_both = sum(1 for k in range(n_sweep, len(allx)) if res[k][0] and res[k][2])
for e in tape_only[:8]:
    print(f"  THE TAPE ANSWERS WHERE FORWARD MODE REFUSES: {e}")
bad += len(tape_only)
lik = [l for l in r.stdout.splitlines() if l.startswith("@L ")]
for l in lik:
    v = float(l.split()[-1])
    print(f"  {'ok ' if v <= 1e-11 else 'BAD'} likelihood: {l[3:]}")
    bad += not v <= 1e-11
if both < 1500 or moving < 700 or comp_both < 150 or len(lik) != 6:
    print(f"ref_tape: too few comparisons to mean anything (both {both}, moving {moving}, composites {comp_both}, likelihoods {len(lik)})"); sys.exit(2)
if bad:
    print(f"ref_tape: {bad} FAILURES"); sys.exit(1)
print("ref_tape: wherever the tape answers it agrees with forward mode, and it never answers where forward mode refuses")
