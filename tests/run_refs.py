#!/usr/bin/env python3
"""run_refs.py — run every reference script and report one verdict (`make refs`).

A reference script (tests/ref_*.py) checks Cozy against other software: numpy,
scipy, pandas, sympy, ArviZ, Dynare. They are not part of `make test`, which
needs nothing but a C compiler; this runs all of them against ./cozy (or
$COZY) and exits non-zero unless every one that ran agreed.

What a script needs is read from the script: the imports at its top, and for
the two that drive Dynare the entry in EXTERNAL. A script whose needs are not met is
skipped and named, with what was missing. Set COZY_REQUIRE_REFS=1 (CI does)
and a skip is a failure: there, "not run" must not look like "passed". With
or without it, a run in which nothing ran fails.

    python3 tests/run_refs.py            all of them
    python3 tests/run_refs.py tape fft   these
    REFS_JOBS=4 python3 tests/run_refs.py

Each script's output is kept in build/refs/NAME.log.
"""
import ast
import concurrent.futures
import importlib.util
import os
import pathlib
import shutil
import subprocess
import sys
import time

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent
LOGS = ROOT / "build" / "refs"
TIMEOUT = 1800


def have_dynare():
    if not shutil.which("octave"):
        return False
    p = subprocess.run(["octave", "--no-gui", "--quiet", "--eval", "disp(exist('dynare'))"],
                       capture_output=True, text=True)
    return p.returncode == 0 and p.stdout.strip() == "2"


# programs a script drives that are not Python modules: name -> (what to say, how to find out)
EXTERNAL = {
    "ref_dsge2.py": ("Octave with Dynare", have_dynare),
    "ref_occbin.py": ("Octave with Dynare", have_dynare),
}


def missing(script):
    """What this script needs and this machine lacks."""
    lack = []
    sys.path.insert(0, str(HERE))
    try:
        # the imports at the top of the file; one inside a function serves an option (ref_ksmooth --sks)
        for node in ast.parse(script.read_text()).body:
            names = []
            if isinstance(node, ast.Import):
                names = [a.name for a in node.names]
            elif isinstance(node, ast.ImportFrom) and node.level == 0:
                names = [node.module]
            for name in names:
                top = name.split(".")[0]
                if importlib.util.find_spec(top) is None and top not in lack:
                    lack.append(top)
    finally:
        sys.path.pop(0)
    if script.name in EXTERNAL:
        what, found = EXTERNAL[script.name]
        if not found():
            lack.append(what)
    return lack


def run(script, cozy):
    t0 = time.time()
    env = dict(os.environ, COZY=cozy)
    try:
        p = subprocess.run([sys.executable, str(script)], cwd=ROOT, env=env, capture_output=True, text=True,
                           timeout=TIMEOUT)
        out, rc = p.stdout + p.stderr, p.returncode
    except subprocess.TimeoutExpired as e:
        out = (e.stdout or b"").decode(errors="replace") + f"\n(no verdict after {TIMEOUT} s)\n"
        rc = 124
    (LOGS / (script.stem + ".log")).write_text(out)
    last = [ln for ln in out.strip().splitlines() if ln.strip()]
    return rc, time.time() - t0, (last[-1].strip() if last else "(no output)")


def main():
    cozy = os.environ.get("COZY", "./cozy")
    require = os.environ.get("COZY_REQUIRE_REFS", "") not in ("", "0")
    jobs = int(os.environ.get("REFS_JOBS", "1"))
    scripts = sorted(HERE.glob("ref_*.py"))
    if len(sys.argv) > 1:
        want = {a if a.startswith("ref_") else "ref_" + a for a in sys.argv[1:]}
        want = {w if w.endswith(".py") else w + ".py" for w in want}
        unknown = want - {s.name for s in scripts}
        if unknown:
            sys.exit("refs: no such reference script: " + ", ".join(sorted(unknown)))
        scripts = [s for s in scripts if s.name in want]
    try:
        info = subprocess.run([cozy], input="buildinfo()\n", capture_output=True, text=True, cwd=ROOT)
        told = info.stdout if info.returncode == 0 else ""
    except OSError:
        told = ""
    if "version" not in told:
        sys.exit(f"refs: cannot run {cozy} (build it first: make)")
    print("refs: " + told.replace("cozy>", "").strip())
    LOGS.mkdir(parents=True, exist_ok=True)

    ready, skipped = [], []
    for s in scripts:
        lack = missing(s)
        (skipped if lack else ready).append((s, lack))
    failed = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, jobs)) as pool:
        futures = {pool.submit(run, s, cozy): s for s, _ in ready}
        results = {futures[f]: f.result() for f in concurrent.futures.as_completed(futures)}
    for s, _ in ready:
        rc, secs, last = results[s]
        print(f"  {s.stem:<14} {'ok  ' if rc == 0 else 'FAIL'} {secs:6.1f} s  {last[:110]}")
        if rc != 0:
            failed.append(s.stem)
            # what it complained of, here: on a CI runner the log file is gone with the machine (0.2.1)
            said = [ln for ln in (LOGS / (s.stem + ".log")).read_text().splitlines()
                    if "DISAGREE" in ln or "Error" in ln or "Traceback" in ln]
            for ln in said[:12]:
                print("      " + ln.strip()[:300])
            if len(said) > 12:
                print(f"      ... and {len(said) - 12} more lines")
    for s, lack in skipped:
        print(f"  {s.stem:<14} {'FAIL' if require else 'skip'}          needs {', '.join(lack)}")

    ran = len(ready)
    print(f"refs: {ran} of {len(scripts)} ran, {ran - len(failed)} agree"
          + (f", {len(failed)} DISAGREE ({', '.join(failed)}; see build/refs/)" if failed else "")
          + (f", {len(skipped)} not run" if skipped else ""))
    if ran == 0:
        sys.exit("refs: nothing ran, so nothing was checked")
    if skipped and require:
        sys.exit("refs: COZY_REQUIRE_REFS is set and some references could not run")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
