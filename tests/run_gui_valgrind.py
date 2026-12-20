#!/usr/bin/env python3
"""The window under valgrind (0.2.19).

The interpreter has `make test-asan`. The window had only the thread
sanitizer, which does not look for memory read after it was freed, and the
address sanitizer would not have seen the case that mattered either: from
0.2.13 to 0.2.18 a click on a package's box while the session was busy made
the list of packages again from inside the box's own signal, so the item was
freed while Qt was still in it, and the read that followed was made by Qt's
code, which no sanitizer build of ours instruments. Valgrind watches every
instruction of the process, Qt's included. Most runs did not fail: the freed
memory was handed straight to the new list. One run of the suite on the
owner's machine did (a segmentation fault in packages.txt, 2026-12-19).

This runs the window's scripts through `valgrind ./cozy-qt --test` and fails
on any access to memory that is not the program's to touch: a read or a
write of freed or unowned memory, a double or mismatched free, a jump to
nowhere. Uses of uninitialised values are not asked for (Qt's font and
image code is full of harmless ones, and the option doubles the speed).

A script's own checks are counted and not judged here: under valgrind the
program runs twenty times slower, and a check that waits 150 ms for a loop
to be under way can miss. tests/run_gui.py judges the checks, at full
speed. What is judged is that every script ran to its end (the driver's two
minutes for a script are made two hours, COZY_QT_TEST_SECONDS, and a script
that ran out of time fails this), and what valgrind saw on the way.

That it can see one: with PackagesPane::refuse put back to
`refresh(m_rows)`, packages.txt reports "Invalid read of size 8 ... inside a
block of size 96 free'd" with PackagesPane::refresh in the stack that freed
it (done by hand at 0.2.19; the changelog has the report).

The verdict is the exit code. `make test-gui-valgrind`; part of the rite and
of CI, not of `make test`: it takes half an hour. To run some of the scripts,
name them: `python3 tests/run_gui_valgrind.py packages.txt editor.txt`."""
import concurrent.futures, os, re, shutil, subprocess, sys, tempfile, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
QT = os.path.join(ROOT, "cozy-qt")
SCRIPTS = ("parity.txt", "panes.txt", "docs.txt", "packages.txt", "look.txt", "editor.txt", "window.txt", "prefs.txt")
BAD = re.compile(r"Invalid (read|write|free)|Mismatched free|Jump to the invalid address|Process terminating with default action of signal")

if not os.access(QT, os.X_OK):
    print("gui valgrind: cozy-qt is not built (make cozy-qt)"); sys.exit(1)
if not shutil.which("valgrind"):
    print("gui valgrind: valgrind is not installed (Debian/Ubuntu: sudo apt install valgrind)"); sys.exit(1)

def one(name):
    """One script under valgrind: (lines to print, reports + failures)."""
    out, bad = [], 0
    d = tempfile.mkdtemp(prefix="cozy_vg_")
    home = os.path.join(d, "home"); os.mkdir(home, 0o700)
    open(os.path.join(d, "data_file.csv"), "w").write("a,b\n1,2\n")
    log = os.path.join(d, "valgrind.log")
    env = dict(os.environ, HOME=home, XDG_RUNTIME_DIR=home, XDG_CONFIG_HOME=os.path.join(home, ".config"), NO_COLOR="1", TERM="dumb",
               COZY_PLOT_TERM="svg", QT_QPA_PLATFORM="offscreen", LC_ALL="C.UTF-8", COZY_QT_CONFIG=os.path.join(home, "cozy-config"),
               COZY_QT_TEST_SECONDS="7200")
    t = time.time()
    try:
        r = subprocess.run(["valgrind", "--error-limit=no", "--undef-value-errors=no", "--num-callers=24", "--fair-sched=try", f"--log-file={log}",
                            QT, "--test", os.path.join(ROOT, "tests", "gui", name), "--out", os.path.join(d, "out")],
                           cwd=d, env=env, capture_output=True, text=True, timeout=7500)
    except subprocess.TimeoutExpired:
        return [f"gui valgrind: FAIL: {name} did not finish in 7500 s"], 1
    verdict = [l for l in r.stderr.split("\n") if l.startswith("cozy-qt test: PASS") or l.startswith("cozy-qt test: FAIL,")]
    text = open(log, errors="replace").read() if os.path.exists(log) else ""
    reports = [rep for rep in re.split(r"\n==\d+== \n", text) if BAD.search(rep)]
    if not verdict or "timed out at script line" in r.stderr:
        out.append(f"gui valgrind: FAIL: {name} did not run to its end (exit {r.returncode})")
        out += ["    " + l for l in r.stderr.strip().split("\n")[-6:]]
        bad += 1
    for l in r.stderr.split("\n"):
        if l.startswith("cozy-qt test: FAIL line"): out.append("    (a check of its own, not judged here) " + l[:200])
    for rep in reports[:2]:
        out += [re.sub(r"^==\d+== ?", "    ", l) for l in rep.split("\n")[:40]]
    said = verdict[-1][len("cozy-qt test: "):] if verdict else "no verdict"
    out.append(f"gui valgrind: {name}: {len(reports)} accesses to memory that is not the program's; its own checks under valgrind: {said} ({time.time() - t:.0f} s)")
    if not reports and verdict: shutil.rmtree(d, ignore_errors=True)
    return out, bad + len(reports)

# One script to a processor: the longest (docs.txt, which lays the books out,
# 25 minutes on the machine this was written on) sets the time of the whole.
names = [n for n in SCRIPTS if not sys.argv[1:] or n in sys.argv[1:]]
bad = 0
with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, min(4, os.cpu_count() or 1))) as pool:
    for out, n in pool.map(one, names):
        print("\n".join(out), flush=True)
        bad += n

if bad:
    print(f"gui valgrind: FAIL: {bad} report(s)"); sys.exit(1)
print("gui valgrind: no script of the window touches memory that is not its own (Qt's code is watched too)")
