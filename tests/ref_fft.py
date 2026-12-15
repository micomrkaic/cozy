#!/usr/bin/env python3
"""Independent reference for fft and ifft (0.1.78): numpy.fft. Not run by
`make test` (it needs numpy).

  1. every length from 1 to 300 (powers of two, short lengths summed
     directly, and Bluestein's from 128 up), real and complex, forward and
     inverse;
  2. large lengths of each kind: 2^16, 2^16 + 1 (a prime), 99991 (a prime),
     100000, 3 * 2^15;
  3. a matrix, column by column; padding and cutting with fft(x, n);
  4. the round trip ifft(fft(x)) = x.

    python3 tests/ref_fft.py

Data goes to Cozy in files with every digit and comes back the same way.
The verdict is the exit code; a nan anywhere is a failure.
"""
import os
import subprocess
import sys
import tempfile

import numpy as np

COZY = os.environ.get("COZY", "./cozy")
TMP = tempfile.mkdtemp(prefix="ref-fft-")
rng = np.random.default_rng(20261215)
bad = 0


def mx(w, *xs):
    for x in xs:
        x = float(x)
        w = float("inf") if x != x else max(w, x)
    return w


def cozy(script):
    path = os.path.join(TMP, "s.cz")
    with open(path, "w") as f:
        f.write(script)
    r = subprocess.run([COZY, "-q", path], capture_output=True, text=True, timeout=900)
    if r.returncode != 0 or r.stderr.strip():
        sys.exit("ref_fft: cozy failed\n" + script[:400] + "\n" + r.stderr[:2000])


def run(cases):
    """cases: (name of a builtin call with X for the data, data matrix). Returns complex arrays."""
    lines, outs = [], []
    for i, (call, X) in enumerate(cases):
        X = np.atleast_2d(X)
        fr, fi = os.path.join(TMP, f"r{i}.csv"), os.path.join(TMP, f"i{i}.csv")
        np.savetxt(fr, X.real, delimiter=",", fmt="%.17g")
        np.savetxt(fi, X.imag, delimiter=",", fmt="%.17g")
        o1, o2 = os.path.join(TMP, f"or{i}.csv"), os.path.join(TMP, f"oi{i}.csv")
        outs.append((o1, o2))
        data = f'readcsv("{fr}")' if not np.iscomplexobj(X) else f'(readcsv("{fr}") + 1i * readcsv("{fi}"))'
        lines.append(f"let X = {data}; let Y = {call}; writecsv(\"{o1}\", real(Y)); writecsv(\"{o2}\", imag(Y));")
    cozy("\n".join(lines))
    return [np.loadtxt(a, delimiter=",", ndmin=2) + 1j * np.loadtxt(b, delimiter=",", ndmin=2) for a, b in outs]


def report(name, worst, tol):
    global bad
    ok = worst <= tol
    bad += not ok
    print(f"  {'ok ' if ok else 'BAD'} {name:52s} worst {worst:.3g}  (tolerance {tol:g})")


def rel(got, ref):
    return np.abs(got - ref).max() / max(1e-300, np.abs(ref).max())


# 1: every length 1..300
cases, refs = [], []
for n in range(1, 301):
    xr = rng.standard_normal((1, n))
    xc = rng.standard_normal((1, n)) + 1j * rng.standard_normal((1, n))
    cases += [("fft(X)", xr), ("fft(X)", xc), ("ifft(X)", xr), ("ifft(X)", xc)]
    refs += [np.fft.fft(xr), np.fft.fft(xc), np.fft.ifft(xr), np.fft.ifft(xc)]
got = run(cases)
w = 0.0
for g, r in zip(got, refs):
    w = mx(w, rel(g, r))
report("lengths 1 to 300, real and complex, fft and ifft", w, 1e-13)

# 2: large lengths
cases, refs = [], []
for n in (2 ** 16, 2 ** 16 + 1, 99991, 100000, 3 * 2 ** 15):
    x = rng.standard_normal((1, n)) + 1j * rng.standard_normal((1, n))
    cases += [("fft(X)", x), ("ifft(X)", x)]
    refs += [np.fft.fft(x), np.fft.ifft(x)]
got = run(cases)
w = 0.0
for g, r in zip(got, refs):
    w = mx(w, rel(g, r))
report("lengths 65536, 65537, 99991, 100000, 98304", w, 1e-12)

# 3: a matrix by columns; a column; padding and cutting
A = rng.standard_normal((37, 5))
c = rng.standard_normal((50, 1))
x = rng.standard_normal((1, 20))
got = run([("fft(X)", A), ("ifft(X)", A), ("fft(X)", c), ("fft(X, 64)", x), ("fft(X, 7)", x), ("fft(X, 16)", A), ("ifft(X, 33)", x)])
refs = [np.fft.fft(A, axis=0), np.fft.ifft(A, axis=0), np.fft.fft(c, axis=0), np.fft.fft(x, 64), np.fft.fft(x, 7),
        np.fft.fft(A, 16, axis=0), np.fft.ifft(x, 33)]
w = 0.0
shape_bad = 0
for g, r in zip(got, refs):
    shape_bad += g.shape != np.atleast_2d(r).shape
    if g.shape == np.atleast_2d(r).shape:
        w = mx(w, rel(g, np.atleast_2d(r)))
report("matrix by columns, a column, fft(x, n): shapes", float(shape_bad), 0)
report("matrix by columns, a column, fft(x, n): values", w, 1e-13)

# 4: round trips
cases = [("ifft(fft(X))", rng.standard_normal((1, n))) for n in (1, 2, 3, 97, 128, 1000, 4099, 2 ** 15)]
got = run(cases)
w = 0.0
for g, (_, x) in zip(got, cases):
    w = mx(w, rel(g, x))
report("ifft(fft(x)) = x", w, 1e-13)

print("ref_fft:", "all agree" if not bad else f"{bad} group(s) DISAGREE")
sys.exit(1 if bad else 0)
