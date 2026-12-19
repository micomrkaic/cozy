#!/usr/bin/env python3
"""The window under the thread sanitizer (0.2.11, design entry 55).

cozy-qt runs the REPL on one thread and draws on another. The rule that
keeps them apart is in gui/cozy_gui.h: the window reads the interpreter's
memory only while the REPL waits for a line. This runs the two test sessions
of tests/run_gui.py through cozy-qt-tsan (`make test-gui-tsan` builds it) and
reads the sanitizer's reports.

Qt itself is not built with the sanitizer, so the sanitizer cannot see Qt's
own locks and reports races inside Qt's event queue and thread pool that are
not races (two threads posting an event to the window, say). Those are
counted and not judged. A report is judged by where its two accesses were
MADE, the innermost frame of each that is not the sanitizer's own: if either
is in this repository's code (the interpreter, gui/cozy_gui.c, or
gui/cozy_qt.cpp's own lines), it fails this script. An access made inside
Qt, or in a Qt header compiled into the program, on behalf of a call from
here, is Qt's.

That it can see one: with the lock taken out of GridModel::cell
(gui/cozy_qt.cpp), a cell read while a loop assigned into the same array was
reported at once, value_retain against value_release (done by hand at 0.2.11;
design entry 55 has the report).

The verdict is the exit code."""
import glob, os, re, shutil, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
QT = os.path.join(ROOT, "cozy-qt-tsan")
FRAME = re.compile(r"^\s+#\d+ (.*)$")

def made_here(report):
    """Is either access of this report made by this repository's code?"""
    for part in re.split(r"\n(?=  (?:Previous )?(?:atomic )?(?:[Rr]ead|[Ww]rite) of size)", report):
        if not re.match(r"\s*(?:WARNING|(?:Previous )?(?:atomic )?(?:[Rr]ead|[Ww]rite) of size)", part): continue
        if part.lstrip().startswith("WARNING"):
            part = part.split("\n", 1)[1] if "\n" in part else ""
        for line in part.split("\n")[1:]:
            m = FRAME.match(line)
            if not m: break                     # the end of this access's stack
            f = m.group(1)
            if "libsanitizer" in f or "libtsan" in f: continue
            if "libQt6" in f or "/qt6/" in f or "/c++/" in f: break          # made in Qt, or in a header of Qt's or the library's
            if ROOT + "/" in f or re.search(r" (gui/)?[a-z_0-9]+\.(c|cpp):\d+", f): return True
            break
    return False

if not os.access(QT, os.X_OK):
    print("gui tsan: cozy-qt-tsan is not built (make test-gui-tsan)"); sys.exit(1)
if b"__tsan_init" not in open(QT, "rb").read():
    print("gui tsan: cozy-qt-tsan was not built with the thread sanitizer"); sys.exit(1)

bad = total = 0
# the two sessions of tests/run_gui.py, and the window closed while a loop
# runs, five times: there the REPL leaves by itself while the window is
# still drawing the prompt it asked for last (0.2.11: found by the macOS
# job as a crash, and here only by the sanitizer)
for name in ("parity.txt", "panes.txt", "docs.txt", "packages.txt", "editor.txt", "window.txt", "prefs.txt") + ("close",) * 5:
    d = tempfile.mkdtemp(prefix="cozy_tsan_")
    home = os.path.join(d, "home"); os.mkdir(home, 0o700)
    open(os.path.join(d, "data_file.csv"), "w").write("a,b\n1,2\n")
    if name == "close":
        name = os.path.join(d, "close.txt")
        open(name, "w").write("let x = [1, 2; 3, 4]\n#! view x\n#! closeafter 300\nwhile true do x[1, 1] = x[1, 1] + 1 end\n")
    env = dict(os.environ, HOME=home, XDG_RUNTIME_DIR=home, NO_COLOR="1", TERM="dumb", COZY_PLOT_TERM="svg",
               QT_QPA_PLATFORM="offscreen", LC_ALL="C.UTF-8",
               TSAN_OPTIONS=f"halt_on_error=0 exitcode=0 log_path={d}/tsan")
    try:
        r = subprocess.run([QT, "--test", os.path.join(ROOT, "tests", "gui", name), "--out", os.path.join(d, "out")],   # (join keeps an absolute name)
                           cwd=d, env=env, capture_output=True, text=True, timeout=500)
    except subprocess.TimeoutExpired:
        print(f"gui tsan: FAIL: {name} did not finish in 500 s"); sys.exit(1)
    verdict = [l for l in r.stderr.split("\n") if l.startswith("cozy-qt test: PASS") or l.startswith("cozy-qt test: FAIL,")]
    here = mine = 0
    for f in glob.glob(os.path.join(d, "tsan.*")):
        for rep in open(f, errors="replace").read().split("==================\n"):
            if "WARNING: ThreadSanitizer" not in rep: continue
            here += 1
            if made_here(rep):
                mine += 1
                if bad + mine <= 3: print(rep[:3000])
    # (the reports are read first: a session that fails its own checks may have raced on the way)
    if not verdict or not verdict[-1].startswith("cozy-qt test: PASS") or r.returncode != 0:
        print(f"gui tsan: FAIL: {os.path.basename(name)}: the session itself did not pass under the sanitizer (exit {r.returncode}); "
              f"{here} reports, {mine} of them made by this repository's code")
        print("\n".join("    " + l for l in r.stderr.strip().split("\n")[-8:]))
        sys.exit(1)
    print(f"gui tsan: {os.path.basename(name)}: {verdict[-1][len('cozy-qt test: '):]}; {here} reports, {mine} of them made by this repository's code")
    total += here; bad += mine
    shutil.rmtree(d, ignore_errors=True)

if bad:
    print(f"gui tsan: FAIL: {bad} report(s) of an access made by this repository's code"); sys.exit(1)
print(f"gui tsan: no thread reads the interpreter while another writes it ({total} reports inside Qt, which is not instrumented, not judged)")
