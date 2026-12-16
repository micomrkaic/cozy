"""refpins.py — are the numbers a golden file pins the numbers its reference produces?

Three references (ref_dsge.py, ref_dsge2.py, ref_occbin.py) do not drive Cozy:
they compute numbers with other software, and a golden file holds those numbers
as literals and checks Cozy against them in `make test`. The chain has a link
no test covered: that the literals in the golden file are what the reference
prints. This module is that link. It reads the golden file, takes every
literal written with eight or more significant digits (a parameter such as
0.33 or a tolerance such as 1e-9 has fewer), and looks for each among the
numbers the reference produced.

A literal agrees with a produced number when they differ by at most two units
in the literal's last written place, or by 1e-9 of its size, whichever is
larger: the golden files compare Cozy with these literals no more tightly than
that, and a later release of the other software may move its last digits.
Signs are not compared (the golden line may write `x + 1.5` for `x - -1.5`).
A literal below 1e-12 in size is rounding dust that a golden line carries
inside a vector and compares as zero; it is counted, not looked up.

    check(test_file, produced_text, floor) -> exit code

`floor` is the number of pinned literals the golden file held when the check
was written. Fewer than that means the reading went wrong (or pins were
removed, and the floor should come down with them): a check that finds
nothing to check has not passed.
"""
import bisect
import pathlib
import re
import sys

NUMBER = re.compile(r"(?<![\w.])-?(?:\d+\.\d*|\.\d+|\d+)(?:[eE][-+]?\d+)?(?![\w.])")
SIGNIFICANT = 8
DUST = 1e-12
RELATIVE = 1e-9


class Tee:
    """Standard output, kept as well as shown: `with Tee() as t: ...; t.text`."""
    def __enter__(self):
        self.parts, self.out = [], sys.stdout
        sys.stdout = self
        return self

    def __exit__(self, *exc):
        sys.stdout = self.out

    def write(self, s):
        self.parts.append(s)
        return self.out.write(s)

    def flush(self):
        self.out.flush()

    @property
    def text(self):
        return "".join(self.parts)


def digits(token):
    """(significant digits, value of one unit in the last written place)"""
    mantissa, _, exponent = token.lower().lstrip("-").partition("e")
    whole, _, frac = mantissa.partition(".")
    return len((whole + frac).lstrip("0")), 10.0 ** (int(exponent or 0) - len(frac))


def pinned(test_file):
    """The literals a golden file pins: (line number, token) for each."""
    out = []
    for ln, line in enumerate(pathlib.Path(test_file).read_text().splitlines(), 1):
        if line.startswith("#") or line.startswith("=>"):
            continue
        for token in NUMBER.findall(line):
            if digits(token)[0] >= SIGNIFICANT:
                out.append((ln, token))
    return out


def produced(text):
    return sorted({abs(float(t)) for t in NUMBER.findall(text)})


def check(test_file, produced_text, floor):
    have = produced(produced_text)
    pins = pinned(test_file)
    missing, dust, worst = [], 0, 0.0
    for ln, token in pins:
        v = abs(float(token))
        if v < DUST:
            dust += 1
            continue
        tol = max(2 * digits(token)[1], RELATIVE * v)
        i = bisect.bisect_left(have, v)
        near = [have[j] for j in (i - 1, i) if 0 <= j < len(have)]
        gap = min((abs(h - v) for h in near), default=float("inf"))
        if gap <= tol:
            worst = max(worst, gap / v)
        else:
            missing.append((ln, token))
    name = pathlib.Path(test_file).name
    looked = len(pins) - dust
    print(f"pins: {name} holds {len(pins)} literals of {SIGNIFICANT}+ digits; {looked} looked up among "
          f"{len(have)} numbers from the reference, {dust} rounding dust; worst relative gap {worst:.1e}")
    bad = False
    for ln, token in missing[:20]:
        print(f"pins: {name}:{ln}: {token} is not a number the reference produces")
        bad = True
    if len(missing) > 20:
        print(f"pins: ... and {len(missing) - 20} more")
    if len(pins) < floor:
        print(f"pins: {name} held {floor} such literals when this check was written and holds {len(pins)} now")
        bad = True
    print("pins: " + ("DISAGREE" if bad else "all agree"))
    return 1 if bad else 0
