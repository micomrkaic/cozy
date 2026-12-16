#!/usr/bin/env python3
"""bench.py — time the cases in bench/cases.txt and compare with the recorded baseline.

    python3 tools/bench.py              time every case, compare with the baseline (`make bench`)
    python3 tools/bench.py --record     time every case and write the baseline (`make bench-record`)
    python3 tools/bench.py NAME...      only cases whose name contains one of these words
    python3 tools/bench.py --check      run every case once, untimed, and check that every recorded
                                        backend's baseline has exactly these cases (`make test` does this)

Each case runs in a process of its own, and the whole list is gone through
PASSES times. In a process, the case's setup runs once and its expression is
timed REPEATS times, each sample long enough to measure (a fast expression is
repeated inside the sample). The least sample of all passes is the time: the
least, because everything that disturbs a timing makes it longer. The passes
are over the whole list, not three processes of one case back to back, because
a disturbance lasts longer than one process: measured when this was written,
the least sample of a case that streamed through 8 MB arrays was 6.4 ms in
three consecutive processes and 4.2 ms a minute later, on a shared machine
(bench/cases.txt says what became of that case).

The baseline is bench/baseline.json: for each backend, the machine it was
recorded on and the seconds of every case. A comparison on another machine
means less than one on the same machine, so before comparing, every ratio
(now / baseline) is divided by the median ratio: a machine that is uniformly
twice as slow shows 1.00 everywhere. What remains is the shape: which cases
moved against the others. A case more than THRESHOLD times slower than the
rest is marked; so is one that much faster (a baseline that should be
re-recorded). The marks are for a reader. The exit code is non-zero only when
a case fails to run, a case has no baseline, the baseline names a case that is
gone, or BENCH_STRICT=1 and a case is marked slower.
"""
import json
import os
import pathlib
import platform
import statistics
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent
CASES = ROOT / "bench" / "cases.txt"
BASELINE = ROOT / "bench" / "baseline.json"
REPEATS = 7
PASSES = 3
SAMPLE = 0.05          # seconds: a sample shorter than this is repeated until it is this long
THRESHOLD = 1.5
TIMEOUT = 600

DRIVER = """
let bench_f = fn -> ({expr})
tic(); bench_f(); let bench_1 = toc()
let bench_k = max(1, ceil({sample} / max(bench_1, 1e-9)))
let bench_s = zeros({repeats}, 1)
for bench_i = 1 : {repeats} do (tic(); for bench_j = 1 : bench_k do bench_f() end; bench_s[bench_i] = toc() / bench_k) end
format(9); print("BENCH {{}} {{}} {{}}", min(bench_s), median(bench_s), bench_k)
"""


def read_cases():
    cases, name, setup = [], None, []
    for raw in CASES.read_text().splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("== "):
            if name is not None:
                sys.exit(f"bench: case '{name}' has no time: line")
            name, setup = line[3:].strip(), []
        elif line.startswith("time:"):
            if name is None:
                sys.exit("bench: a time: line before any == name")
            cases.append((name, list(setup), line[5:].strip()))
            name = None
        else:
            if name is None:
                sys.exit(f"bench: setup outside a case: {line[:60]}")
            setup.append(line)
    if name is not None:
        sys.exit(f"bench: case '{name}' has no time: line")
    names = [c[0] for c in cases]
    if len(set(names)) != len(names):
        sys.exit("bench: two cases share a name")
    return cases


def time_case(cozy, setup, expr, sample=SAMPLE, repeats=REPEATS):
    """One process: (least sample in seconds, None) or (None, what went wrong)."""
    script = "\n".join(setup) + DRIVER.format(expr=expr, sample=sample, repeats=repeats)
    with tempfile.NamedTemporaryFile("w", suffix=".cz", delete=False) as f:
        f.write(script)
        path = f.name
    try:
        p = subprocess.run([cozy, path], cwd=ROOT, capture_output=True, text=True, timeout=TIMEOUT)
    except subprocess.TimeoutExpired:
        return None, f"no answer after {TIMEOUT} s"
    finally:
        os.unlink(path)
    got = [line.split()[1:4] for line in p.stdout.splitlines() if line.startswith("BENCH ")]
    if not got:
        said = (p.stderr + p.stdout).splitlines()
        errors = [ln.strip() for ln in said if ln.lstrip().startswith("error")]
        return None, (errors[0] if errors else said[-1].strip() if said else f"exit code {p.returncode}")[:160]
    least = float(got[0][0])
    if not least > 0:
        return None, f"a time of {least} s is not a measurement"
    return least, None


def machine():
    model = platform.processor() or platform.machine()
    try:
        for line in pathlib.Path("/proc/cpuinfo").read_text().splitlines():
            if line.startswith("model name"):
                model = line.split(":", 1)[1].strip()
                break
    except OSError:
        pass
    return f"{model}, {os.cpu_count()} cores, {platform.system()}"


def check(cozy, cases):
    """Every case still runs, and the baselines are baselines of these cases."""
    bad = False
    for name, setup, expr in cases:
        got, why = time_case(cozy, setup, expr, sample=0, repeats=1)
        if got is None:
            print(f"bench: case '{name}' does not run: {why}")
            bad = True
    base = json.loads(BASELINE.read_text()) if BASELINE.exists() else {}
    if not base:
        print("bench: bench/baseline.json records no backend")
        bad = True
    names = {c[0] for c in cases}
    for key, rec in sorted(base.items()):
        for n in sorted(names - set(rec["seconds"])):
            print(f"bench: the {key} baseline has no '{n}' (make bench-record on that build)")
            bad = True
        for n in sorted(set(rec["seconds"]) - names):
            print(f"bench: the {key} baseline has '{n}', which is no longer a case")
            bad = True
    if bad:
        sys.exit(1)
    print(f"bench: {len(cases)} cases run; baselines recorded for {', '.join(sorted(base))} cover exactly these")


def show(seconds):
    return f"{seconds * 1e3:9.3f} ms" if seconds < 1 else f"{seconds:9.3f} s "


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    record = "--record" in sys.argv
    cozy = os.environ.get("COZY", "./cozy")
    try:
        info = subprocess.run([cozy], input="let b = buildinfo(); print(\"INFO {} {} {}\", b.backend, b.optim, b.version)\n",
                              capture_output=True, text=True, cwd=ROOT).stdout
    except OSError:
        info = ""
    told = [ln.split("INFO ", 1)[1].split() for ln in info.splitlines() if "INFO " in ln]
    if not told:
        sys.exit(f"bench: cannot run {cozy} (build it first: make)")
    backend, optim, version = told[0]
    key = backend if optim == "none" else f"{backend}+{optim}"
    cases = read_cases()
    if args:
        cases = [c for c in cases if any(a.lower() in c[0].lower() for a in args)]
        if record:
            sys.exit("bench: --record times every case; give no names")
    if not cases:
        sys.exit("bench: no case to time")
    if "--check" in sys.argv:
        return check(cozy, cases)
    here = machine()
    base = json.loads(BASELINE.read_text()) if BASELINE.exists() else {}
    recorded = base.get(key)
    print(f"bench: cozy {version}, {key}; {here}")
    if recorded and not record:
        same = recorded["machine"] == here
        print(f"bench: baseline from cozy {recorded['version']}, {recorded['date']}, "
              + ("this machine" if same else f"another machine ({recorded['machine']})"))

    times, failed = {}, {}
    for _ in range(PASSES):
        for name, setup, expr in cases:
            if name in failed:
                continue
            got, why = time_case(cozy, setup, expr)
            if got is None:
                failed[name] = why
            else:
                times[name] = min(got, times.get(name, got))
    for name, _, _ in cases:
        if name in failed:
            print(f"  {name:<44} FAILED: {failed[name]}")
        elif record or not recorded:
            print(f"  {name:<44} {show(times[name])}")
    if failed:
        sys.exit(f"bench: {len(failed)} of {len(cases)} cases did not run")

    if record:
        base[key] = {"version": version, "date": time.strftime("%Y-%m-%d"), "machine": here,
                     "repeats": REPEATS, "passes": PASSES, "seconds": {n: float(f"{t:.4g}") for n, t in times.items()}}
        BASELINE.write_text(json.dumps(base, indent=1, sort_keys=True) + "\n")
        print(f"bench: recorded {len(times)} cases for {key} in bench/baseline.json")
        return
    if not recorded:
        sys.exit(f"bench: no baseline for {key} (record one: make bench-record)")

    old = recorded["seconds"]
    new_cases = [n for n in times if n not in old]
    gone = [] if args else [n for n in old if n not in times]
    both = [n for n in times if n in old]
    if not both:
        sys.exit("bench: no case in common with the baseline")
    scale = statistics.median(times[n] / old[n] for n in both)
    slower, faster = [], []
    for n in both:
        ratio = times[n] / old[n] / scale
        mark = ""
        if ratio > THRESHOLD:
            mark = "  <-- slower"
            slower.append(n)
        elif ratio < 1 / THRESHOLD:
            mark = "  <-- faster"
            faster.append(n)
        print(f"  {n:<44} {show(times[n])}  was {show(old[n])}  x{ratio:5.2f}{mark}")
    print(f"bench: {len(both)} cases; this run takes {scale:.2f} times the baseline's time overall, "
          f"and the ratios above are after dividing by that")
    print(f"bench: {len(slower)} slower and {len(faster)} faster than the rest by more than {THRESHOLD}")
    bad = False
    for n in new_cases:
        print(f"bench: '{n}' has no baseline (make bench-record)")
        bad = True
    for n in gone:
        print(f"bench: the baseline has '{n}', which is no longer a case (make bench-record)")
        bad = True
    if slower and os.environ.get("BENCH_STRICT", "") not in ("", "0"):
        bad = True
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
