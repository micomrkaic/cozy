#!/usr/bin/env python3
"""The kind sweep (0.1.72, design entry 39): every builtin and operator, called
with every kind of value where a number is expected.

A Value is a tagged union, and the C that reads one member when the tag says
another does not crash: it returns bytes. Until 0.1.72 a Bool assigned into a
Float array arrived as 4.94066e-324, mod(true, 2) and atan2 read a Bool the
same way, mod on a record read a pointer, and pick on string arrays freed
strings still in use. Nothing in 2554 goldens had asked.

This script asks. It runs ./vmtest-asan, which is built with COZY_KIND_TRAP:
there the places every such read goes through — as_double's last arm, arr_set's
kind mismatches, and (since 0.1.76, when it was found to be a third) as_cplx,
which now reads through as_double — abort with the word KINDTRAP instead of answering.
For each builtin in doc/builtins.tsv it forms calls of one, two and three
arguments from a small set of values of each kind (Bool, String, record,
date, function, number, arrays and matrices of them, complex, dual, sparse,
tensor, empty, nan and inf, numbers too large for an int), and the operator and
assignment forms likewise. An expression may answer or refuse; what it may
not do is trap, crash, draw a sanitizer report — or LEAK. Most of these calls
are refused, so the sweep is also the test of the error paths: a builtin
that allocates and then raises is caught here (0.1.73 found and fixed ten
such: the statistics functions, quantile, diff, hdual, betainc and the
matrix power). A builtin added tomorrow is swept without anyone remembering
to.

    python3 tests/run_kinds.py            # in `make test-asan`
    VMTEST=./other python3 tests/run_kinds.py

The verdict is the exit code.
"""
import os
import subprocess
import sys

os.chdir(os.path.join(os.path.dirname(__file__), ".."))
VMTEST = os.environ.get("VMTEST", "./vmtest-asan")
if not os.access(VMTEST, os.X_OK):
    sys.exit(f"kind sweep: {VMTEST} not built")

# builtins that block, leave the session, touch files or the screen, or run code
SKIP = {
    "input", "pause", "quit", "exit", "cd", "run", "load", "save", "demo", "manual", "book",
    "packeur", "tutor", "edit", "plot", "hist", "scatter", "clear", "keep", "ls", "pwd",
    "system", "help", "lookfor", "who", "workbench", "rng", "tic", "toc", "error", "assert",
    "fopen", "wait", "sleep", "eval", "source", "keyboard", "getline", "more", "page", "shell",
    "writecsv", "readcsv", "readtable", "writetable",
}
names = [l.split("\t")[0] for l in open("doc/builtins.tsv") if l.strip() and not l.startswith("#")]

ODD = [  # one or two values of each kind that is not a number
    "true", "[true, false, true]", "[true, false; false, true]",
    '"ab"', '["a", "b"]', "{a = 1}", "date(2026, 1, 1)",
    "[date(2026, 1, 1), date(2026, 2, 1)]", "(fn x -> x)", "sin",
    # 0.1.73: matrices of the odd kinds, the other numeric kinds, and the edges
    '["a", "b"; "c", "d"]', "[date(2026, 1, 1), date(2026, 2, 1); date(2026, 3, 1), date(2026, 4, 1)]",
    "[1+2i, 3]", "[1+2i, 3; 4, 5i]", "[dual(1, 1), dual(2, 0)]", "zeros(0, 1)", "zeros(0, 0)", "[2.5]", "null",
    "[nan, 1.5, inf]", "-1", "0", "1e300", "sparse([1.0, 0; 0, 2])",
    "tensor([2, 2, 2], 1 : 8)",        # 0.1.84: the tensor kind, which every builtin not written for it must refuse
]
NUM = ["2", "1.5", "[1.5, 2.5, 3.5]", "[1.0, 2; 3, 4]", "[1, 2, 3]"]

exprs = []
for nm in names:
    if nm in SKIP:
        continue
    for a in ODD:
        exprs.append(f"{nm}({a})")
        for b in NUM:
            exprs += [f"{nm}({a}, {b})", f"{nm}({b}, {a})"]
        for b in ODD[:5]:
            exprs.append(f"{nm}({a}, {b})")
        for b in NUM[:2]:
            for c in NUM[:2]:
                exprs += [f"{nm}({a}, {b}, {c})", f"{nm}({b}, {a}, {c})", f"{nm}({b}, {c}, {a})"]

FORMS = [  # X is replaced by an odd value, N by a number or numeric array
    "-X", "X ^ 2", "2 ^ X", "X .^ 2", "X'", "X * N", "N * X", "X \\ N", "N \\ X", "X / N",
    "N / X", "X ./ N", "X .* N", "X + N", "N - X", "X == N", "X < N", "X != N", "X & N",
    "X | N", "!X", "X : 3", "1 : X", "1 : X : 5", "[X; N]", "[X, N]", "N[X]", "X[1]",
    "X ~> (fn b -> b)", "N ~> X", "X |> sum",
    "let kx = N; kx[1] = X; kx", "let kx = X; kx[1] = 2; kx", "let kx = N; kx[:] = X; kx",
    "let kx = X; kx[1] = X; kx", "if X then 1 else 2 end", "for i = X do i end",
    "min(X)", "max(X)", "sort(X)", "cumsum(X)", "prod(X)", "mean(X)", "var(X)", "median(X)",
    "sum(X, 1)", "max(X, [], 1)", "any(X)", "all(X)", "find(X)", "unique(X)", "norm(X)",
    "det(X)", "inv(X)", "diag(X)", "X * X", "str(X)", 'fmt("{:.2f}", X)', "sparse(X)",
    "dual(X, 1)", "scalar(X)", "tile(X, N)", "repmat(X, 2, 2)", "int(X)", "float(X)",
    "pick(X, N, N)", "pick(N > 2, X, N)", "pick(N > 2, N, X)", "pick(N > 2, X, X)",
    "quantile(N, X)", "cov(X, N)", "zeros(X, 2)", "linspace(X, 2, 3)",
]
for f in FORMS:
    for a in ODD:
        for b in NUM:
            exprs.append(f.replace("X", a).replace("N", b))
            if "N" not in f:
                break


def run(batch):
    r = subprocess.run([VMTEST], input="\n".join(batch) + "\n", capture_output=True, text=True,
                       timeout=900, env=dict(os.environ, COZY_PLOT_TERM="ascii"))
    bad = r.returncode != 0 or "KINDTRAP" in r.stderr or "Sanitizer" in r.stderr or "runtime error:" in r.stderr
    return bad, r


found = []
STEP = 2000
for i in range(0, len(exprs), STEP):
    batch = exprs[i:i + STEP]
    bad, _ = run(batch)
    if not bad:
        continue
    for e in batch:                      # one by one: which, and what it said
        try:
            b1, r = run([e])
        except subprocess.TimeoutExpired:
            found.append((e, "did not finish"))
            continue
        if b1:
            why = next((l.strip() for l in r.stderr.splitlines()
                        if "KINDTRAP" in l or "ERROR" in l or "runtime error:" in l), f"exit {r.returncode}")
            found.append((e, why[:110]))

if found:
    print(f"kind sweep: {len(found)} of {len(exprs)} expressions read a value as the wrong kind, crashed or leaked")
    for e, why in found[:40]:
        print(f"  {e}\n      {why}")
    sys.exit(1)
print(f"kind sweep: {len(exprs)} expressions over {len(names) - len(SKIP & set(names))} builtins and "
      f"{len(FORMS)} operator forms; none read a value as the wrong kind, crashed or leaked")
