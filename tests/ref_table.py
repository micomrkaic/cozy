#!/usr/bin/env python3
"""Independent reference for table.cz (0.1.80): pandas. Not run by
`make test` (it needs pandas).

Random tables with string, whole-number and real columns, repeated keys and
missing values; every result compared cell for cell, and row for row in
order where the order is defined:

  sortby    DataFrame.sort_values(kind="stable", na_position="last"),
            one key and several, ascending, descending and mixed
  groupby   DataFrame.groupby(dropna=False): counts, sums, means, maxima and
            a string summary; one key and two; a key with missing values
  join      pandas.merge, inner and left (same rows in the same order),
            outer (the same rows: pandas sorts an outer join by key and
            Cozy does not), on one key and on two, many-to-many
  stack     pandas.concat

A missing KEY is left out of the join tables: pandas matches nan with nan
there and Cozy, like SQL, matches it with nothing (tests/114_table.test).

    python3 tests/ref_table.py
"""
import os
import subprocess
import sys
import tempfile

import numpy as np
import pandas as pd

COZY = os.environ.get("COZY", "./cozy")
TMP = tempfile.mkdtemp(prefix="ref-table-")
rng = np.random.default_rng(20261216)
bad = 0

PRELUDE = '''load("table");
let dump = fn tag, t -> (
  let nm = fields(t);
  for j = 1 : numel(nm) do
    let c = getfield(t, nm[j]);
    let cells = if numel(c) == 0 then "" else strjoin(map(fn v -> fmt("{:.17g}", v), c), ",") end;
    let s = try(fn -> c + "");
    print(tag + "|" + nm[j] + "|" + (if s.ok then "S|" + (if numel(c) == 0 then "" else strjoin(c, ",") end) else "N|" + cells end))
  end;
  0
);
'''


def cozy(script):
    path = os.path.join(TMP, "s.cz")
    with open(path, "w") as f:
        f.write(PRELUDE + script)
    r = subprocess.run([COZY, "-q", path], capture_output=True, text=True, timeout=900)
    if r.returncode != 0 or r.stderr.strip():
        sys.exit("ref_table: cozy failed\n" + script[:600] + "\n" + r.stderr[:2000])
    out = {}
    for line in r.stdout.splitlines():
        tag, name, kind, cells = line.split("|", 3)
        vals = cells.split(",") if cells != "" else []
        if kind == "N":
            vals = [float(v) for v in vals]
        out.setdefault(tag, {})[name] = (kind, vals)
    return out


def frame(got):
    """A Cozy table as a DataFrame, columns in Cozy's order."""
    return pd.DataFrame({k: pd.Series(v, dtype=object if kind == "S" else float) for k, (kind, v) in got.items()})


def norm(df):
    """A pandas result in the same terms: strings with '' for missing, numbers as floats."""
    out = {}
    for c in df.columns:
        col = df[c]
        if col.dtype == object or str(col.dtype).startswith(("str", "string")):
            out[c] = pd.Series(["" if (v is None or v != v) else str(v) for v in col], dtype=object)
        else:
            out[c] = pd.Series(np.asarray(col, dtype=float))
    return pd.DataFrame(out)


def same(a, b, ordered=True):
    if list(a.columns) != list(b.columns) or len(a) != len(b):
        return False
    if not ordered:
        cell = lambda v: "nan" if v != v else (f"{v:.12g}" if isinstance(v, float) else str(v))
        key = lambda d: sorted("|".join(cell(v) for v in row) for row in d.itertuples(index=False, name=None))
        return key(a) == key(b)
    for c in a.columns:
        x, y = a[c].tolist(), b[c].tolist()
        for u, v in zip(x, y):
            if isinstance(u, float) or isinstance(v, float):
                if not ((u != u and v != v) or abs(u - v) <= 1e-12 * (1 + abs(v))):
                    return False
            elif u != v:
                return False
    return True


def report(name, ok, n):
    global bad
    bad += not ok
    print(f"  {'ok ' if ok else 'BAD'} {name:58s} {n} comparisons")


def table(n, with_missing=True):
    s = rng.choice(["DE", "FR", "IT", "SI", "US", "at", "be", "Zz"], n)
    i = rng.integers(1, 6, n)
    x = np.round(rng.normal(size=n) * 8) / 4
    k = rng.integers(1, 4, n).astype(float)
    if with_missing:
        x[rng.random(n) < 0.1] = np.nan
        k[rng.random(n) < 0.15] = np.nan
    return pd.DataFrame({"s": s, "i": i, "x": x, "k": k})


def put(name, df):
    p = os.path.join(TMP, name)
    df.to_csv(p, index=False)
    return p


# --- sortby ---------------------------------------------------------------------------------
SORTS = [(["s"], [True]), (["i", "s"], [True, True]), (["x"], [True]), (["x"], [False]),
         (["s", "x"], [False, True]), (["i", "k", "s"], [True, False, True]), (["k"], [True])]
ok, count = True, 0
for trial in range(6):
    df = table(int(rng.integers(1, 400)))
    lines = [f'let t = readtable("{put("t.csv", df)}");']
    for q, (keys, asc) in enumerate(SORTS):
        ks = "[" + ", ".join(f'"{k}"' for k in keys) + "]"
        ds = "[" + ", ".join('"asc"' if a else '"desc"' for a in asc) + "]"
        lines.append(f'dump("q{q}", sortby(t, {ks}, {ds}));')
    got = cozy("\n".join(lines))
    for q, (keys, asc) in enumerate(SORTS):
        ref = df.sort_values(keys, ascending=asc, kind="stable", na_position="last")
        ok &= same(frame(got[f"q{q}"]), norm(ref.reset_index(drop=True)))
        count += 1
report("sortby: one key and several, asc, desc and mixed", ok, count)

# --- groupby --------------------------------------------------------------------------------
GROUPS = [["s"], ["i"], ["s", "i"], ["k"], ["k", "s"]]
ok, count = True, 0
for trial in range(6):
    df = table(int(rng.integers(1, 400)))
    lines = [f'let t = readtable("{put("t.csv", df)}");',
             'let aggs = {n = fn g -> nrows(g), sx = fn g -> sum(g.x, "omit"), mi = fn g -> mean(g.i), top = fn g -> max(g.i), first = fn g -> g.s[1]};']
    for q, keys in enumerate(GROUPS):
        ks = "[" + ", ".join(f'"{k}"' for k in keys) + "]"
        lines.append(f'dump("q{q}", groupby(t, {ks}, aggs)); dump("c{q}", groupby(t, {ks}));')
    got = cozy("\n".join(lines))
    for q, keys in enumerate(GROUPS):
        g = df.groupby(keys, dropna=False, sort=True)
        ref = pd.DataFrame({"n": g.size(), "sx": g["x"].sum(), "mi": g["i"].mean(), "top": g["i"].max(),
                            "first": g["s"].first()}).reset_index()
        ok &= same(frame(got[f"q{q}"]), norm(ref))
        ok &= same(frame(got[f"c{q}"]), norm(g.size().rename("n").reset_index()))
        count += 2
report("groupby: counts, sums, means, maxima, a string; missing keys", ok, count)

# --- join -----------------------------------------------------------------------------------
ok_in = ok_left = ok_outer = ok_head = True
count = 0
for trial in range(8):
    a = table(int(rng.integers(1, 250)), with_missing=False).drop(columns=["k"])
    b = table(int(rng.integers(1, 90)), with_missing=False).rename(columns={"x": "y", "k": "w"})
    b["name"] = ["n" + str(v) for v in rng.integers(0, 1000, len(b))]
    if trial % 2:                                    # keys of b that a does not have, and the other way round
        b.loc[b.index[: len(b) // 3], "s"] = "only_b"
        a.loc[a.index[: len(a) // 4], "s"] = "only_a"
    lines = [f'let a = readtable("{put("a.csv", a)}"); let b = readtable("{put("b.csv", b)}");']
    for q, keys in enumerate([["s", "i"], ["i", "s"]]):
        ks = "[" + ", ".join(f'"{k}"' for k in keys) + "]"
        for how in ("inner", "left", "outer"):
            lines.append(f'dump("{how}{q}", join(a, b, {ks}, "{how}"));')
    b1 = b.drop(columns=["i"])
    lines.append(f'let b1 = readtable("{put("b1.csv", b1)}");')
    for how in ("inner", "left", "outer"):
        lines.append(f'dump("{how}2", join(a, b1, "s", "{how}"));')
    got = cozy("\n".join(lines))
    for q, (keys, right) in enumerate([(["s", "i"], b), (["i", "s"], b), (["s"], b1)]):
        cols = list(a.columns) + [c for c in right.columns if c not in keys]
        res = {}
        for how in ("inner", "left", "outer"):
            ref = norm(pd.merge(a, right, on=keys, how=how)[cols].reset_index(drop=True))
            res[how] = frame(got[f"{how}{q}"])
            good = same(res[how], ref, ordered=(how != "outer"))
            if how == "inner":
                ok_in &= good
            elif how == "left":
                ok_left &= good
            else:
                ok_outer &= good
            count += 1
        # the outer join begins with the left join, row for row
        ok_head &= same(res["outer"].iloc[: len(res["left"])].reset_index(drop=True), res["left"])
report("join inner: the same rows in the same order", ok_in, count // 3)
report("join left: the same rows in the same order", ok_left, count // 3)
report("join outer: the same rows", ok_outer, count // 3)
report("join outer: begins with the left join, row for row", ok_head, count // 3)

# --- stack ----------------------------------------------------------------------------------
a, b = table(40), table(25)
got = cozy(f'let a = readtable("{put("a.csv", a)}"); let b = readtable("{put("b.csv", b)}"); '
           f'dump("s", stack(a, select(b, ["k", "x", "i", "s"])));')
report("stack: the rows of one under the other, columns by name",
       same(frame(got["s"]), norm(pd.concat([a, b], ignore_index=True))), 1)

print("ref_table:", "all agree" if not bad else f"{bad} group(s) DISAGREE")
sys.exit(1 if bad else 0)
