#!/usr/bin/env python3
"""pmap against map (0.1.83). The reference is the language's own map: for a
function that draws no random numbers, pmap(f, xs, W) must print what
map(f, xs) prints, return what it returns, and refuse or raise where it
does, for any number of workers W.

Cases are generated (fixed seed): sources of every shape and of numbers or
strings; functions returning each kind an array holds, rows and columns;
and at a chosen element a raise, a result of another kind, a matrix, a row
of another length, a Record. Each case is run under map and under pmap with
several W, each in a session of its own, and the transcripts are compared
after the two differences that are specified:

    "pmap: element K: msg"   for map's "msg" -- and K must be the element
                             the generator made raise
    "pmap: ..."              for map's "map: ..." in a refusal

For functions that do draw, the same job with different W must agree
exactly (the streams are by position), and repeat after the same seed.

    python3 tests/ref_pmap.py [cases]
"""
import random
import re
import subprocess
import sys

N = int(sys.argv[1]) if len(sys.argv) > 1 else 300
rnd = random.Random(20261215)

def source():
    kind = rnd.choice(["int", "int", "float", "str"])
    r, c = rnd.choice([(1, 1), (1, 2), (1, 5), (1, 9), (3, 1), (7, 1), (2, 2), (2, 3), (3, 4), (1, 13)])
    def cell(k):
        if kind == "int": return str(k + 1)
        if kind == "float": return f"{k + 1}.5"
        return '"s%d"' % (k + 1)
    rows = ["%s" % ", ".join(cell(i * c + j) for j in range(c)) for i in range(r)]
    return "[" + "; ".join(rows) + "]", r * c, kind

# bodies: the element is x, its position (from 1) is recovered through pos(x)
GOOD = {
    "int":   ["pos(x) * 3", "pos(x) > 2", "date(\"2024-01-01\") + pos(x)", "[pos(x), pos(x)^2]", "[pos(x); 1; 2]",
              "dual(pos(x), 1)^2", "pos(x) + 2i", "pos(x) / 4", "str(pos(x))", "[str(pos(x)), \"k\"]", "[pos(x) > 1, true]",
              "[pos(x) + 0.5]", "null", "[]", "x", "[x, x]"],
}
BAD = ["error(\"boom \" + str(pos(x)))", "{a = 1}", "eye(2)", "\"txt\"", "true", "[1, 2, 3, 4, 5]", "fn y -> y", "1i", "dual(1, 1)",
       "x[99]", "undefined_name", "7", "[7, 7]", "sparse([1])"]

def case():
    xs, n, kind = source()
    good = rnd.choice(GOOD["int"])
    printing = rnd.random() < 0.4
    nbad = rnd.choice([0, 0, 1, 1, 2])
    bads = sorted(rnd.sample(range(1, n + 1), min(nbad, n)))
    body = good
    for j in reversed(bads):
        body = f"if pos(x) == {j} then {rnd.choice(BAD)} else {body} end"
    if printing:
        body = f'( print("at", pos(x)); {body} )'
    return xs, n, body

PRELUDE = '''let report = fn r -> ( if r.ok then ( print("size", size(r.value)); print(r.value) ) else print("ERR", r.error) end );'''

def session(mapper, xs, body, w):
    pos = f"let xs = {xs}; let pos = fn x -> scalar(match(x, xs));"
    call = f"{mapper}(fn x -> {body}, xs{'' if w is None else ', ' + str(w)})"
    src = f"{PRELUDE}\n{pos}\nreport(try(fn -> {call}));\n"
    r = subprocess.run(["./vmtest"], input=src, capture_output=True, text=True, timeout=120)
    out = r.stdout + r.stderr
    if "parse error" in out or "undefined name 'xs'" in out or "undefined name 'pos'" in out or "undefined name 'report'" in out:
        print("ref_pmap: the generator wrote a session that does not run:\n" + src + out); sys.exit(2)
    return out

def normalize(t):
    m = re.search(r"ERR pmap: element (\d+): ", t)
    k = int(m.group(1)) if m else None
    t = re.sub(r"ERR pmap: element \d+: ", "ERR ", t)
    return t.replace("ERR pmap: ", "ERR map: "), k

fails = 0; compared = 0; raises = 0; refusals = 0
for i in range(N):
    xs, n, body = case()
    ref = session("map", xs, body, None)
    for w in rnd.sample([1, 2, 3, 4, 7], 2) + [None]:
        got, k = normalize(session("pmap", xs, body, w))
        compared += 1
        ok = got == ref
        if k is not None:
            raises += 1
            # the element named must be one the function was made to misbehave at, and its message map's
            first = re.search(r"if pos\(x\) == (\d+) then", body)
            ok = ok and first is not None and f"pos(x) == {k} then" in body
        elif "ERR map:" in ref:
            refusals += 1
        if not ok:
            fails += 1
            if fails <= 5:
                print(f"MISMATCH (workers {w}): xs = {xs}\n  f = fn x -> {body}\n  map : {ref!r}\n  pmap: {got!r} (element {k})")

# functions that draw: the answer is by position, not by worker
draws = ["rand()", "randn()", "[rand(), randn()]", "randi(1000)", "mean(randn(50, 1))", "[randi(10, 1, 3)]", "sum(pmap(fn j -> rand(), 1 : 3))"]
agree = 0
for i in range(max(20, N // 6)):
    n = rnd.choice([1, 2, 5, 12, 40]); body = rnd.choice(draws); seed = rnd.randrange(1, 10 ** 6)
    outs = []
    for w in [1, 2, 3, 5, None]:
        call = f"pmap(fn i -> {body}, 1 : {n}{'' if w is None else ', ' + str(w)})"
        src = f'rng({seed}); let a = {call}; rng({seed}); let b = {call}; print(fmt("{{:.17g}} ", sum(sum(a))), all(all(a == b)), size(a)); print(a)\n'
        outs.append(subprocess.run(["./vmtest"], input=src, capture_output=True, text=True, timeout=120).stdout)
    compared += 1
    if len(set(outs)) != 1 or "true" not in outs[0]:
        fails += 1
        if fails <= 5: print(f"MISMATCH across workers: n = {n}, f = fn i -> {body}, seed {seed}\n  " + "\n  ".join(repr(o[:120]) for o in outs))
    else:
        agree += 1

# a run in which nothing raised and nothing was refused has compared nothing that matters
if N >= 100 and (raises < N // 10 or refusals < N // 10):
    print(f"ref_pmap: only {raises} raises and {refusals} refusals in {N} cases: the generator is not exercising them"); sys.exit(2)
print(f"ref_pmap: {compared} comparisons ({raises} with a raise, {refusals} with a refusal, {agree} random jobs equal across 1, 2, 3, 5 and all workers)")
if fails:
    print(f"ref_pmap: {fails} MISMATCHES"); sys.exit(1)
print("ref_pmap: pmap agrees with map in every case, and with itself for every number of workers")
