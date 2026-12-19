#!/usr/bin/env python3
"""cozy-qt, the REPL in a window, driven offscreen (0.2.11, design entry 55).

Five sessions, each typed into the window by its own test driver
(cozy-qt --test FILE), in a scratch directory:

  tests/gui/parity.txt   The same lines go to the terminal REPL (./cozy, its
        output on a pseudo-terminal so that stdout and stderr arrive in the
        order they were written), and what the window was given to draw must
        be what the terminal printed, character for character, from the first
        prompt to the end of input. Between the lines, checks of the panes.
  tests/gui/panes.txt    What only the window has: Break, Tab, the keys, a
        paste of several lines, the theme, quit.
  tests/gui/docs.txt     The Docs pane (0.2.12, entry 56): the books, help on
        a name, the pager's keys, find, links, and `more on`.
  tests/gui/packages.txt The Packages pane (0.2.13, entry 57): the list, the
        boxes that type load() and clear(), packeur, the filter.
  tests/gui/look.txt     The themes in the logo's colours and faces, and the
        cover that is the splash screen and About (0.2.14, entry 58).

And short ones written here: the books found from an installed binary,
COZY_MANUAL, closing the window while something runs, and the history file.

A line that starts with #! is a check the window makes while the REPL waits
at a prompt; it is not typed (gui/cozy_qt.cpp, testDirective). The window
counts the checks it made and this script counts the checks written: the two
numbers must be the same, so a driver that stopped checking is a failure.

Usage: python3 tests/run_gui.py [path to cozy-qt]. The verdict is the exit code."""
import os, pty, re, select, shutil, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
QT = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.join(ROOT, "cozy-qt")
COZY = os.path.join(ROOT, "cozy")
NOT_CHECKS = {"view", "break", "paste", "type", "ctrlc", "ctrld", "recall", "scroll", "closeafter", "stalebreak", "breakfirst", "wsscroll",
              "docopen", "dockeys", "docfind", "docfindkey", "doclink", "dochelp", "f1", "doctab", "resize", "docwidth",
              "pkgclick", "pkgfilter", "pkgopen", "pkgselect", "pkgpress", "pkgscroll", "look", "splashset"}   # the #! lines that act and check nothing
failures = []

def fail(msg):
    failures.append(msg)
    print("gui: FAIL: " + msg)

def typed_lines(script):
    """What the window's driver types for this script, in order."""
    out = []
    for line in script.split("\n"):
        if line.startswith("#! paste "):
            parts = line[len("#! paste "):].split("\\n")
            out += parts[:-1]                   # what follows the last newline stays on the line, untyped
        elif not line.startswith("#!"):
            out.append(line)
    return out

def env_for(home):
    e = dict(os.environ)
    e.update(HOME=home, NO_COLOR="1", TERM="dumb", COZY_PLOT_TERM="svg", QT_QPA_PLATFORM="offscreen",
             XDG_RUNTIME_DIR=home, XDG_CONFIG_HOME=os.path.join(home, ".config"), LC_ALL="C.UTF-8",
             COZY_QT_CONFIG=os.path.join(home, "cozy-config"))     # (a Mac keeps settings in the user's preferences whatever HOME says)
    for k in ("COZY_PAGER", "PAGER", "COZY_WORKBENCH"):
        e.pop(k, None)
    return e

def terminal(lines, cwd, home):
    """./cozy fed the lines through a pipe, its stdout and stderr on one pseudo-terminal."""
    m, s = pty.openpty()
    p = subprocess.Popen([COZY], stdin=subprocess.PIPE, stdout=s, stderr=s, cwd=cwd, env=env_for(home))
    os.close(s)
    p.stdin.write(("\n".join(lines) + "\n").encode()); p.stdin.close()
    out = b""
    while True:
        r, _, _ = select.select([m], [], [], 60)
        if not r:
            p.kill(); fail("the terminal session did not finish in 60 s"); break
        try:
            b = os.read(m, 65536)
        except OSError:
            break
        if not b: break
        out += b
    p.wait()
    os.close(m)
    return out.decode("utf-8", "replace").replace("\r", "")

def window(name, cwd, home, more=(), qt=None, env=None):
    """cozy-qt --test: (verdict line, stream, console text)"""
    qt = qt or QT
    e = env_for(home); e.update(env or {})
    out = os.path.join(cwd, "out")
    path = name if os.path.isabs(name) else os.path.join(ROOT, "tests", "gui", name)
    try:
        r = subprocess.run([qt, "--test", path, "--out", out, *more],
                           cwd=cwd, env=e, capture_output=True, text=True, timeout=150)
    except subprocess.TimeoutExpired:
        fail(f"{name}: the window did not finish in 150 s"); return "", "", ""
    said = r.stderr.strip().split("\n")
    verdict = [l for l in said if l.startswith("cozy-qt test: PASS") or l.startswith("cozy-qt test: FAIL,")]
    for l in said:
        if l and l not in verdict and "XDG_RUNTIME_DIR" not in l and "propagateSizeHints" not in l and "font family" not in l: print("    " + l)
    m = re.match(r"cozy-qt test: (PASS|FAIL), (\d+) checks, (\d+) failed", verdict[-1] if verdict else "")
    if not m:
        fail(f"{name}: no verdict from the window (exit {r.returncode}): {r.stderr.strip()[-300:]}"); return "", "", ""
    if m.group(1) != "PASS" or r.returncode != 0:
        fail(f"{name}: {m.group(3)} of {m.group(2)} checks failed (exit {r.returncode})")
    written = sum(1 for l in open(path, encoding="utf-8") if l.startswith("#!") and l[2:].split()[0] not in NOT_CHECKS)
    if int(m.group(2)) != written or written < (25 if path.startswith(ROOT) else 1):
        fail(f"{name}: the window made {m.group(2)} checks, and {written} are written")
    rd = lambda f: open(os.path.join(out, f), encoding="utf-8").read() if os.path.exists(os.path.join(out, f)) else ""
    return verdict[-1], rd("stream.txt"), rd("console.txt")

def first_difference(a, b):
    n = min(len(a), len(b))
    k = next((i for i in range(n) if a[i] != b[i]), n)
    line = a.count("\n", 0, k) + 1
    return f"at character {k} (line {line}):\n      terminal: {a[max(0, k - 60):k + 60]!r}\n      window:   {b[max(0, k - 60):k + 60]!r}"

def scratch():
    d = tempfile.mkdtemp(prefix="cozy_gui_")
    home = os.path.join(d, "home"); os.mkdir(home, 0o700)
    open(os.path.join(d, "data_file.csv"), "w").write("a,b\n1,2\n")
    return d, home

if not os.access(QT, os.X_OK):
    print(f"gui: {QT} is not built"); sys.exit(1)

# ---- the same session at the terminal and in the window ----
script = open(os.path.join(ROOT, "tests", "gui", "parity.txt"), encoding="utf-8").read().rstrip("\n")
d1, h1 = scratch(); d2, h2 = scratch()
want = terminal(typed_lines(script), d1, h1)
if os.environ.get("COZY_GUI_SHOW"): print(want); sys.exit(0)        # the terminal's side, to read
verdict, got, console = window("parity.txt", d2, h2)
if got:
    start = got.find("cozy> ")
    banner, got = got[:start], got[start:]
    if "a heavier numerical language" not in banner or "tutor" not in banner:
        fail("the window's console does not open with the banner and its hint line")
    # the two sessions ran in two directories: the one place a path is printed
    want, got = want.replace(d1, "DIR"), got.replace(d2, "DIR")
    if want.count("cozy> ") < 30:
        fail(f"the terminal session shows {want.count('cozy> ')} prompts: the reference did not run")
    if want != got:
        fail("the window was not given what the terminal printed, " + first_difference(want, got))
    for line in typed_lines(script):            # the console shows the typed lines too
        if line.strip() and line not in console:
            fail(f"the console does not show the typed line {line!r}"); break
print(f"gui: parity.txt: {verdict or 'no verdict'}; {len(want)} characters and {want.count('cozy> ')} prompts compared with the terminal's")

# ---- what only the window has ----
d3, h3 = scratch()
verdict, got, console = window("panes.txt", d3, h3)
if verdict and "quit(3)" not in verdict:
    fail("panes.txt ends with quit(3), and the window did not report it: " + verdict)
print(f"gui: panes.txt: {verdict or 'no verdict'}")

# ---- the Docs pane: the books, help, and the pager `more on` and `manual` use ----
d4, h4 = scratch()
verdict, got, console = window("docs.txt", d4, h4)
print(f"gui: docs.txt: {verdict or 'no verdict'}")
if not failures: shutil.rmtree(d4, ignore_errors=True)

# ---- installed, the books and their pictures are in ../share/cozy from the
# binary, and a book that is not there is said to be missing (by the REPL in
# the console, and by the pane when its menu asks) ----
d, h = scratch()
os.makedirs(os.path.join(d, "prefix", "bin")); os.makedirs(os.path.join(d, "prefix", "share", "cozy", "docs"))
shutil.copy(QT, os.path.join(d, "prefix", "bin", "cozy-qt"))
for f in ("MANUAL.md", "BOOK.md"): shutil.copy(os.path.join(ROOT, f), os.path.join(d, "prefix", "share", "cozy", f))
for sub in ("brand", "vignettes"): shutil.copytree(os.path.join(ROOT, "docs", sub), os.path.join(d, "prefix", "share", "cozy", "docs", sub))
inst = os.path.join(d, "installed.txt")
open(inst, "w").write("manual\n#! doc Manual\n#! docpics 1\n#! dochas 18. Grammar summary\nmanual book\n#! doc Book of examples\n#! docpics 20\n"
                      "manual packages\n#! console manual: PACKAGES.md not found\n#! doc Book of examples\n"
                      "#! docopen 3\n#! doc Packages\n#! dochas PACKAGES.md was not found\n#! doctoc no\n")
verdict, _, _ = window(inst, d, h, qt=os.path.join(d, "prefix", "bin", "cozy-qt"))
print(f"gui: installed: the books are found in ../share/cozy, and one that is missing is said to be ({verdict or 'no verdict'})")
if not failures: shutil.rmtree(d, ignore_errors=True)

# ---- the Packages pane: packeur's list, with boxes that type load() and clear() ----
d5, h5 = scratch()
verdict, got, console = window("packages.txt", d5, h5)
print(f"gui: packages.txt: {verdict or 'no verdict'}")
if not failures: shutil.rmtree(d5, ignore_errors=True)

# ---- installed, a package's label is another (../share/cozy/packages/...),
# and that is what clear() must be given; a package with no section in the
# book says what its file says; one that does not load leaves its box empty ----
d, h = scratch()
os.makedirs(os.path.join(d, "prefix", "bin")); os.makedirs(os.path.join(d, "prefix", "share", "cozy"))
shutil.copy(QT, os.path.join(d, "prefix", "bin", "cozy-qt"))
shutil.copytree(os.path.join(ROOT, "packages"), os.path.join(d, "prefix", "share", "cozy", "packages"))
open(os.path.join(d, "prefix", "share", "cozy", "packages", "broken.cz"), "w").write("# broken.cz \u2014 a package that does not load.\nlet x = (\n")
inst = os.path.join(d, "installed.txt")
open(inst, "w").write("#! pkgcount 22 22\n#! pkglabel dist ../share/cozy/packages/dist.cz\n"
                      "#! pkgabout dist probability distributions and MCMC for Cozy\n#! pkgabout broken a package that does not load\n#! pkgabout ts time-series tools for dated (and plain) columns\n"
                      "#! pkgclick dist\n#! console cozy> load(\"dist\")\n#! pkg dist yes 17\n"
                      "#! pkgclick dist\n#! console cozy> clear(\"../share/cozy/packages/dist.cz\")\n#! pkg dist no\n"
                      "#! pkgclick broken\n#! console cozy> load(\"broken\")\n#! pkg broken no\n#! pkgnote 22 packages, 0 loaded\n")
verdict, _, _ = window(inst, d, h, qt=os.path.join(d, "prefix", "bin", "cozy-qt"))
print(f"gui: installed packages: unloaded by their installed label; a package that does not load leaves its box empty ({verdict or 'no verdict'})")
if not failures: shutil.rmtree(d, ignore_errors=True)

# ---- the look: the two themes in the logo's colours and faces, the cover ----
d6, h6 = scratch()
verdict, got, console = window("look.txt", d6, h6)
print(f"gui: look.txt: {verdict or 'no verdict'}")
if not failures: shutil.rmtree(d6, ignore_errors=True)

# the cover is up while the session starts and gone a moment after the first
# prompt (--splash: a test shows it only when asked to)
d, h = scratch()
sp = os.path.join(d, "splash.txt")
open(sp, "w").write('#! splash up\nsystem("sleep 2")\n#! splash gone\n')
verdict, _, _ = window(sp, d, h, ["--splash"])
open(sp, "w").write('#! splash gone\n')
verdict2, _, _ = window(sp, d, h, ["--splash", "--no-splash"])
print(f"gui: the cover is shown while the session starts, and goes ({verdict or 'no verdict'}); --no-splash keeps it away ({verdict2 or 'no verdict'})")
if not failures: shutil.rmtree(d, ignore_errors=True)

# a window nobody has set up is Cozy and shows the cover; what is chosen is
# kept for the next session (--persist, HOME a scratch)
d, h = scratch()
one = os.path.join(d, "one.txt"); two = os.path.join(d, "two.txt")
open(one, "w").write("#! lookis cozy\n#! splashwanted yes\n#! look cozy-dusk\n#! splashset off\n#! lookis cozy-dusk\n")
open(two, "w").write("#! lookis cozy-dusk\n#! splashwanted no\n#! look system\n")
window(one, d, h, ["--persist"])
verdict, _, _ = window(two, d, h, ["--persist"])
open(two, "w").write("#! lookis system\n#! splashwanted no\n")
verdict2, _, _ = window(two, d, h, ["--persist"])
ini = os.path.join(h, "cozy-config", "cozy", "cozy-qt.ini")
if not os.path.exists(ini) or "theme=system" not in open(ini).read():
    fail(f"the settings were not kept where COZY_QT_CONFIG says ({ini})")
if os.path.exists(os.path.join(h, ".config", "cozy")):
    fail("with COZY_QT_CONFIG set, settings were written to the platform's place as well")
print(f"gui: a new window is Cozy; the theme and the cover's tick are kept, where COZY_QT_CONFIG says ({verdict or 'no verdict'}; {verdict2 or 'no verdict'})")
if not failures: shutil.rmtree(d, ignore_errors=True)

# installed, the faces are in ../share/cozy/fonts and the wordmark in
# ../share/cozy/docs/brand; where neither is, the themes still work in the
# system's face
d, h = scratch()
os.makedirs(os.path.join(d, "prefix", "bin")); os.makedirs(os.path.join(d, "prefix", "share", "cozy", "docs"))
shutil.copy(QT, os.path.join(d, "prefix", "bin", "cozy-qt"))
shutil.copytree(os.path.join(ROOT, "brand", "fonts"), os.path.join(d, "prefix", "share", "cozy", "fonts"))
shutil.copytree(os.path.join(ROOT, "docs", "brand"), os.path.join(d, "prefix", "share", "cozy", "docs", "brand"))
inst = os.path.join(d, "installed.txt")
open(inst, "w").write("#! fonts yes\n#! look cozy\n#! lookis cozy\n#! cover cover.png\n")
verdict, _, _ = window(inst, d, h, qt=os.path.join(d, "prefix", "bin", "cozy-qt"))
os.makedirs(os.path.join(d, "bare", "bin"))
shutil.copy(QT, os.path.join(d, "bare", "bin", "cozy-qt"))
open(inst, "w").write("#! fonts no\n#! look cozy\n#! lookis cozy\n#! look cozy-dusk\n#! lookis cozy-dusk\n")
verdict2, _, _ = window(inst, d, h, qt=os.path.join(d, "bare", "bin", "cozy-qt"))
# all three files or none: with one of them missing the themes use the system's face
os.makedirs(os.path.join(d, "part", "bin")); os.makedirs(os.path.join(d, "part", "share", "cozy"))
shutil.copy(QT, os.path.join(d, "part", "bin", "cozy-qt"))
shutil.copytree(os.path.join(ROOT, "brand", "fonts"), os.path.join(d, "part", "share", "cozy", "fonts"))
os.remove(os.path.join(d, "part", "share", "cozy", "fonts", "Poppins-Light.ttf"))
open(inst, "w").write("#! fonts no\n#! look cozy\n#! lookis cozy\n")
verdict3, _, _ = window(inst, d, h, qt=os.path.join(d, "part", "bin", "cozy-qt"))
if not verdict3.startswith("cozy-qt test: PASS"): fail("with one of the three font files missing: " + (verdict3 or "no verdict"))
print(f"gui: installed, the faces and the wordmark are found in ../share/cozy ({verdict or 'no verdict'}); without them the themes use the system's face ({verdict2 or 'no verdict'})")
if not failures: shutil.rmtree(d, ignore_errors=True)

# ---- COZY_MANUAL names another file for the manual: the pane reads what `manual` reads ----
d, h = scratch()
open(os.path.join(d, "mine.md"), "w").write("# A manual of my own\n\nIt has one section.\n\n## The only section\n\nForty-two.\n\n```\ncozy> 6 * 7\n42\n```\n\n### A part\n\n#### A detail\n\nSmall print.\n")
own = os.path.join(d, "own.txt")
open(own, "w").write("manual\n#! doc Manual\n#! dochas Forty-two.\n#! docnot Grammar summary\n#! docheads 4 3\n#! doccode 1\nmanual book\n#! dochas Cozy by Example\n")
verdict, _, _ = window(own, d, h, env={"COZY_MANUAL": os.path.join(d, "mine.md")})
print(f"gui: COZY_MANUAL: the pane shows the file it names ({verdict or 'no verdict'})")
if not failures: shutil.rmtree(d, ignore_errors=True)

# ---- closing the window ends the session: at once when the REPL can be
# stopped (a loop), within the three seconds the window allows when it
# cannot (a shell command that sleeps) ----
import time
for what, line, limit in (("a loop", "while true do end", 3.0), ("a shell command", 'system("sleep 8")', 6.0)):
    d, h = scratch()
    open(os.path.join(d, "close.txt"), "w").write("let x = 1\n#! closeafter 300\n" + line + "\n")
    t0 = time.time()
    try:
        r = subprocess.run([QT, "--test", os.path.join(d, "close.txt")], cwd=d, env=env_for(h), capture_output=True, text=True, timeout=30)
        took = time.time() - t0
        if r.returncode != 0 or took > limit:
            fail(f"closing the window during {what}: exit {r.returncode} after {took:.1f} s (at most {limit:.0f} s allowed)")
        else: print(f"gui: closing the window during {what} ends the program in {took:.1f} s")
    except subprocess.TimeoutExpired:
        fail(f"closing the window during {what} did not end the program in 30 s")
    shutil.rmtree(d, ignore_errors=True)

# ---- history is the terminal's file, in the terminal's escapes: one
# session writes it, the next reads it back (--persist, HOME a scratch) ----
d, h = scratch()
first = os.path.join(d, "first.txt"); second = os.path.join(d, "second.txt")
open(first, "w").write('let kept = "a # and a \\\\ and a \ttab"\nlet two = fn a -> (\n  a + 1)\n#! history let two = fn a -> (\\n  a + 1)\n')
open(second, "w").write('#! history let two = fn a -> (\\n  a + 1)\n#! recall 2\n#! ws kept string (22 chars)\n#! recall 2\ntwo(41)\n#! console 42\n')
window(first, d, h, ["--persist"])
hist = os.path.join(h, ".cozy_history")
got = open(hist, encoding="utf-8").read() if os.path.exists(hist) else None
want = 'let kept = "a \\x23 and a \\\\\\\\ and a \\ttab"\nlet two = fn a -> (\\n  a + 1)\n'
if got != want:
    fail(f"the history file a window session leaves is {got!r}, wanted isocline's form {want!r}")
verdict, _, _ = window(second, d, h, ["--persist"])
print(f"gui: history: written in isocline's escapes and read back by the next session ({verdict or 'no verdict'})")
if not failures: shutil.rmtree(d, ignore_errors=True)

# ---- cozy --cute starts it, or says what is missing ----
d, h = scratch()
r = subprocess.run([COZY, "--cute", "--version"], cwd=d, env=env_for(h), capture_output=True, text=True, timeout=30)
ver = re.search(r'COZY_VERSION\s+"([^"]+)"', open(os.path.join(ROOT, "version.h")).read()).group(1)
if r.returncode != 0 or not r.stdout.startswith(f"cozy-qt {ver} (Qt "):
    fail(f"cozy --cute --version: exit {r.returncode}, said {r.stdout.strip()!r} {r.stderr.strip()!r}")
shutil.copy(COZY, os.path.join(d, "cozy"))
e = env_for(h); e["PATH"] = d
r = subprocess.run([os.path.join(d, "cozy"), "--cute"], cwd=d, env=e, capture_output=True, text=True, timeout=30)
if r.returncode != 1 or "cozy-qt is not installed" not in r.stderr or "qt6-base-dev" not in r.stderr:
    fail(f"cozy --cute with no cozy-qt to start: exit {r.returncode}, said {r.stderr.strip()!r}")
else: print("gui: cozy --cute starts cozy-qt, and without one says what to install")
shutil.rmtree(d, ignore_errors=True)

# ---- a test session touches nobody's history ----
if os.path.exists(os.path.join(h2, ".cozy_history")) or os.path.exists(os.path.join(h3, ".cozy_history")):
    fail("a test session wrote a history file")

keep = failures or os.environ.get("COZY_GUI_KEEP")            # the pictures the sessions took are in there
for d in (d1, d2, d3):
    if not keep: shutil.rmtree(d, ignore_errors=True)
if keep and not failures: print(f"gui: kept {d2}/out and {d3}/out")
if failures:
    print(f"gui: {len(failures)} failure(s); the scratch directories are kept: {d1} {d2} {d3}")
    sys.exit(1)
print("gui: the window shows what the terminal prints, and its panes, keys and Break answer")
