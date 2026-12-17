#!/usr/bin/env python3
"""compare.py STATA.txt COZY.txt: the two files of est_check, line by line.

Each line is "model what index value". Every key of the Stata file must be
in the Cozy file and agree to 1e-8 relative; exit 1 otherwise."""
import sys

TOL = 1e-8


def read(path):
    out = {}
    for line in open(path):
        p = line.split()
        if len(p) == 4 and not line.startswith("#"):
            out[tuple(p[:3])] = float(p[3])
    return out


def compare(stata, cozy):
    """(number compared, list of complaints)."""
    said = []
    for key, want in stata.items():
        if key not in cozy:
            said.append(f"{' '.join(key)}: not in the Cozy file")
            continue
        got = cozy[key]
        err = abs(got - want) / max(abs(want), 1e-300)
        if not err <= TOL:                         # written so that nan fails
            said.append(f"{' '.join(key)}: Stata {want:.12e}, Cozy {got:.12e}, off by {err:.1e}")
    return len(stata), said


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    stata, cozy = read(sys.argv[1]), read(sys.argv[2])
    n, said = compare(stata, cozy)
    for s in said:
        print("  DISAGREE:", s)
    if n < 90:
        said.append("short")
        print(f"  DISAGREE: the Stata file has {n} numbers; est_check.do writes 101")
    print(f"est_check: {n} numbers from Stata, {len(said)} disagree" if said else f"est_check: {n} numbers from Stata, all agree to {TOL:.0e}")
    sys.exit(1 if said else 0)
