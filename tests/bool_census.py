#!/usr/bin/env python3
"""bool_census.py: which builtins and operators read a Bool as the number 1 or 0.

Design entry 39 left two lists "recorded, not designed": where a mask is
refused and where it counts. 0.2.9 replaces them with a rule, and this script
is how the rule is held: it calls every builtin in doc/builtins.tsv, and every
operator form, with a mask in each argument position, and says of each call
whether the mask was READ AS NUMBERS. A call reads the mask as numbers when

    it answers,
    the answer is not itself Bool or String (reshape and sort hand a mask back),
    the answer is the one float(mask) gets, and
    another mask of the same shape gets a different answer (so numel, which
    never looks, is not counted).

    python3 tests/bool_census.py            # the list, and the verdict against ALLOWED
    python3 tests/bool_census.py --list     # the list only, exit 0

Exit 1 when a builtin outside ALLOWED reads a mask as numbers, when one inside
it has stopped, or when fewer calls were made than the floor.
"""
import itertools
import os
import subprocess
import sys
import tempfile

os.chdir(os.path.join(os.path.dirname(__file__), ".."))
COZY = os.environ.get("COZY", "./cozy")

# counting a mask: the rule of 0.2.9 (design entry 54)
ALLOWED = {"sum", "mean", "cumsum"}
# these take a mask as a mask: they convert it, or return masks or positions
CONVERT = {"float", "int", "find", "nnz", "any", "all", "str", "num", "pick", "order", "argmax", "argmin", "sort"}

SKIP = {
    "input", "pause", "quit", "exit", "cd", "run", "load", "save", "demo", "manual", "book",
    "packeur", "tutor", "edit", "plot", "hist", "scatter", "clear", "keep", "ls", "pwd",
    "system", "help", "lookfor", "who", "workbench", "rng", "tic", "toc", "error", "assert",
    "fopen", "wait", "sleep", "eval", "source", "keyboard", "getline", "more", "page", "shell",
    "writecsv", "readcsv", "readtable", "writetable", "print", "disp", "format", "dis", "pmap",
    "rand", "randn", "randi", "now", "today", "tapegrad",
}
names = [l.split("\t")[0] for l in open("doc/builtins.tsv") if l.strip() and not l.startswith("#")]
names = [n for n in names if n not in SKIP]

# (a mask, another mask of the same shape)
MASKS = [("true", "false"), ("[true, false, true]", "[false, true, false]"),
         ("[true; false; true]", "[false; false; true]"),
         ("[true, false; true, true]", "[false, true; true, false]"),
         ("[true, false; false, true]", "[true, true; true, true]"),
         ("[true, true, false; false, true, true; true, false, true]", "[true, false, false; false, true, false; true, true, true]")]
# what stands in the other argument positions
OTHERS = ["2", "0.5", "[1.5, 2, 3]", "[1.5; 2; 3]", "[1.5, 2; 3, 4]", "[2, 1, 0.5; 1, 3, 1; 0.5, 1, 4]", "1"]

OPS = ["{m} + {o}", "{o} + {m}", "{m} - {o}", "{m} * {o}", "{o} * {m}", "{m} .* {o}", "{m} / {o}", "{o} / {m}", "{m} ./ {o}",
       "{m} ^ {o}", "{m} .^ {o}", "{o} .^ {m}", "{m} \\ {o}", "{o} \\ {m}", "-{m}", "{m}'", "{m} < {o}", "{m} == {o}", "{o} >= {m}",
       "{m} + {m}", "{m} * {m}", "{m} .* {m}", "{m} * {m}'", "{m}' * {m}", "{m}' * {o}", "{o}' * {m}", "{m} \\ {m}", "{m} / {m}"]

calls = []          # (who, expression with the mask, with float(mask), with the other mask)
for name in names:
    for m, m2 in MASKS:
        calls.append((name, f"{name}({m})", f"{name}(float({m}))", f"{name}({m2})"))
        for extra in ("[], 1", "[], 2", '"omit"', "1", "2"):                 # the dim and omit forms
            calls.append((name, f"{name}({m}, {extra})", f"{name}(float({m}), {extra})", f"{name}({m2}, {extra})"))
        for o in OTHERS:
            calls.append((name, f"{name}({m}, {o})", f"{name}(float({m}), {o})", f"{name}({m2}, {o})"))
            calls.append((name, f"{name}({o}, {m})", f"{name}({o}, float({m}))", f"{name}({o}, {m2})"))
        for o, p in itertools.product(OTHERS[:5], OTHERS[:3]):
            calls.append((name, f"{name}({m}, {o}, {p})", f"{name}(float({m}), {o}, {p})", f"{name}({m2}, {o}, {p})"))
            calls.append((name, f"{name}({o}, {m}, {p})", f"{name}({o}, float({m}), {p})", f"{name}({o}, {m2}, {p})"))
for op in OPS:
    for m, m2 in MASKS:
        for o in OTHERS:
            who = "operator " + op.replace("{m}", "m").replace("{o}", "x")
            calls.append((who, op.format(m=f"({m})", o=f"({o})"), op.format(m=f"float({m})", o=f"({o})"),
                          op.format(m=f"({m2})", o=f"({o})")))

tmp = tempfile.mkdtemp(prefix="cozy-boolcensus-")
src = os.path.join(tmp, "census.cz")
with open(src, "w") as fh:
    fh.write('let pr = fn i, f -> (let r = try(f); if !r.ok then print("@{} R", i) '
             'else (let v = r.value; let k = kind(v); let e = if k == "Array" then elt(v) else k end; '
             'let s = try(fn -> print("@{} A {} {}", i, e, v)); if !s.ok then print("@{} A {} ?", i, e) end) end);\n')
    for i, (_, a, b, c) in enumerate(calls):
        fh.write(f"pr({3 * i}, fn -> {a});\npr({3 * i + 1}, fn -> {b});\npr({3 * i + 2}, fn -> {c});\n")
out = subprocess.run([COZY, "-q", src], capture_output=True, text=True, timeout=1800)
got = {}
for line in out.stdout.splitlines():
    if line.startswith("@"):
        head, _, rest = line[1:].partition(" ")
        if head.isdigit():
            got[int(head)] = rest
if len(got) < 3 * len(calls):
    sys.exit(f"bool census: {len(got)} of {3 * len(calls)} probes answered; Cozy said: {(out.stderr or out.stdout)[-300:]}")

reads = {}
for i, (who, a, _, _) in enumerate(calls):
    ra, rb, rc = got[3 * i], got[3 * i + 1], got[3 * i + 2]
    if ra == "R" or ra.split()[1] in ("Bool", "String") or ra.endswith("?"):
        continue
    if ra.split(" ", 2)[2:] == rb.split(" ", 2)[2:] and rb != "R" and ra != rc:
        reads.setdefault(who, a)

# the list in eval.c names builtins that exist, and each of them refuses a mask in words
import re                                                                  # noqa: E402
gated = re.search(r"static const char \*const NO_MASK\[\] = \{(.*?)\};", open("eval.c").read(), re.S)
gated = re.findall(r'"(\w+)"', gated.group(1)) if gated else []
all_names = {l.split("\t")[0] for l in open("doc/builtins.tsv") if l.strip() and not l.startswith("#")}
probe = os.path.join(tmp, "gated.cz")
with open(probe, "w") as fh:
    for g in gated:
        for args in ("M", "M, 2", "M, M", "M, 2, 2", "M, M, M, M"):                # whatever its arity
            fh.write(f'print("@{g} {{}}", try(fn -> {g}({args.replace("M", "[true, false; false, true]")})).error);\n')
said = {}
for line in subprocess.run([COZY, "-q", probe], capture_output=True, text=True).stdout.splitlines():
    if line.startswith("@") and " " in line:
        g, what = line[1:].split(" ", 1)
        if "wrong number of arguments" not in what or g not in said:
            said[g] = what if "got Bool" in what or g not in said or "wrong number" in said[g] else said[g]

listing = "--list" in sys.argv
print(f"bool census: {len(calls)} calls over {len(names)} builtins and {len(OPS)} operator forms")
bad = 0
for who in sorted(reads):
    ok = who in ALLOWED or who in CONVERT
    if listing or not ok:
        print(f"  {'reads a mask as numbers' if listing else 'DISAGREE: reads a mask as numbers, and is not allowed to'}: {who:<22} e.g. {reads[who]}")
    bad += (not ok) and not listing
for who in sorted(ALLOWED - set(reads)):
    print(f"  DISAGREE: {who} is to count a mask and does not")
    bad += not listing
if len(gated) < 30:
    print(f"  DISAGREE: {len(gated)} names read from NO_MASK in eval.c; there are more than 30")
    bad += 1
for g in gated:
    if g not in all_names:
        print(f"  DISAGREE: NO_MASK names '{g}', which is not a builtin")
        bad += 1
    elif "got Bool (float(x) makes numbers of a mask)" not in said.get(g, ""):
        print(f"  DISAGREE: {g} is in NO_MASK and said of a mask: {said.get(g, 'nothing')!r}")
        bad += 1
if len(calls) < 20000:
    print(f"  DISAGREE: only {len(calls)} calls; the census makes more than 20000")
    bad += 1
if listing:
    sys.exit(0)
print("bool census: " + (f"{bad} DISAGREE" if bad else f"the {len(ALLOWED)} that count a mask do, and nothing else does"))
sys.exit(1 if bad else 0)
