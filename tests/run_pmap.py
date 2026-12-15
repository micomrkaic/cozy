#!/usr/bin/env python3
"""pmap from outside the session (0.1.83): what a golden line cannot see.

  what the workers print arrives in the order of the elements, whichever
  finishes first, and equals what map prints; a raise is preceded by what
  its call had printed;
  Ctrl-C at a terminal ends the workers and gives the prompt back, and the
  session goes on; an interrupt sent to the session alone does the same;
  a worker killed from outside is reported;
  in every case no worker is left running.

Skips (exit 0) where there is no pty. The verdict is the exit code.

    python3 tests/run_pmap.py
"""
import os
import re
import select
import shutil
import signal
import subprocess
import sys
import tempfile
import time

try:
    import pty
except ImportError:
    print("pmap: no pty on this platform, skipping"); sys.exit(0)
if not os.path.exists("./cozy"):
    print("pmap: ./cozy is not built"); sys.exit(1)

fails = 0
stage = "starting"
started = []                       # sessions this script started, to end if it is itself stopped

def on_alarm(sig, frame):
    # the whole test is bounded: a hang says where it was, and takes its sessions with it
    print(f"pmap FAIL: timed out while checking: {stage}")
    for p in started:
        try:
            os.killpg(p, signal.SIGKILL)
        except OSError:
            try:
                os.kill(p, signal.SIGKILL)
            except OSError:
                pass
    os._exit(1)
signal.signal(signal.SIGALRM, on_alarm)
signal.alarm(240)

def check(cond, what):
    global fails
    if not cond:
        fails += 1
        print("pmap FAIL:", what)

def children(pid):
    out = subprocess.run(["ps", "-A", "-o", "pid=,ppid="], capture_output=True, text=True).stdout
    return [int(a) for a, b in (l.split() for l in out.splitlines() if len(l.split()) == 2) if int(b) == pid]

def alive(pids):
    left = []
    for p in pids:
        try:
            os.kill(p, 0); left.append(p)
        except OSError:
            pass
    return left

def wait_for(pred, timeout):
    end = time.time() + timeout
    while time.time() < end:
        v = pred()
        if v:
            return v
        time.sleep(0.05)
    return pred()

def read_until(fd, needle, timeout):
    buf = b""; end = time.time() + timeout
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.1)
        if r:
            try:
                d = os.read(fd, 65536)
            except OSError:
                break
            if not d:
                break
            buf += d
            if needle in buf:
                return buf
    return buf

def run(src):
    # a session of its own group: if it has to be stopped, its workers go with it and its pipes close
    p = subprocess.Popen(["./cozy"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                         text=True, start_new_session=True)
    started.append(p.pid)
    try:
        out, err = p.communicate(src, timeout=60)
    except subprocess.TimeoutExpired:
        os.killpg(p.pid, signal.SIGKILL)
        out, err = p.communicate()
        check(False, f"a session did not end ({stage}); it had printed {out!r} {err!r}")
    p.stdout_text, p.stderr_text = out, err
    return p

def end_pty(pid, fd):
    """Ctrl-D, then read the terminal until the session has gone: on macOS a process cannot finish exiting
    while what it wrote to a pty is unread, so waiting without reading waits for ever."""
    try:
        os.write(fd, b"\x04")
    except OSError:
        pass
    end = time.time() + 5
    gone = False
    while time.time() < end and not gone:
        read_until(fd, b"\x00never\x00", 0.1)
        try:
            gone = os.waitpid(pid, os.WNOHANG)[0] != 0
        except ChildProcessError:
            gone = True
    if not gone:
        try:
            os.kill(pid, signal.SIGKILL); os.waitpid(pid, 0)
        except OSError:
            pass
    os.close(fd)
    return gone

# --- output: in the order of the elements, and map's ---------------------------------
# the early elements take longest, so their workers finish last
body = 'fn x -> ( system("sleep " + str((7 - x) / 20)); print("element", x); print("  its square", x * x); x )'
stage = "the order of the workers' output"
pm = run(f'let r = pmap({body}, [1, 2, 3, 4, 5, 6], 6);\n').stdout_text
mp = run(f'let r = map({body}, [1, 2, 3, 4, 5, 6]);\n').stdout_text
check("element 1\n  its square 1\nelement 2" in pm and pm.count("element") == 6, "the workers' output arrives whole: " + repr(pm))
check(pm == mp, "pmap prints what map prints, in map's order:\n" + pm + "---\n" + mp)
stage = "output before a raise"
r = run('pmap(fn x -> ( print("before", x); if x == 4 then error("four") else x end ), [1, 2, 3, 4, 5, 6], 3);\n')
check(r.stdout_text.count("before") == 4 and "before 4" in r.stdout_text and "before 5" not in r.stdout_text,
      "a raise is preceded by what the calls up to it printed, and by nothing after: " + repr(r.stdout_text))
check("pmap: element 4: four" in r.stderr_text + r.stdout_text, "the raise names its element: " + repr(r.stderr_text))

slow = "let slow = fn x -> ( let s = 0; for j = 1 : 40 do for i = 1 : 90000000 do s = s + i end end; s + x )\n"

# --- Ctrl-C at a terminal ---------------------------------------------------------------
stage = "Ctrl-C at a terminal"
ANSI = re.compile(r"\x1b\[[0-9;?]*[a-zA-Z]|\x1b\][^\x07]*\x07|\x1b[=>]|\r")

class Session:
    """./cozy at a pseudo-terminal, typed at as a person types (tests/run_lineedit.py's way: a key at a
    time; the line editor is asking the terminal questions and a burst of input lands among the answers)."""
    def __init__(self, home):
        self.pid, self.fd = pty.fork()
        if self.pid == 0:
            os.environ.update(HOME=home, TERM="xterm-256color", NO_COLOR="1")
            os.environ.pop("LINES", None); os.environ.pop("COLUMNS", None)
            os.execv("./cozy", ["./cozy"])
        started.append(self.pid)
        self.buf = ""
        self.wait("cozy> ", 10)
    def pump(self, timeout):
        r, _, _ = select.select([self.fd], [], [], timeout)
        if not r:
            return False
        try:
            data = os.read(self.fd, 65536)
        except OSError:
            return False
        self.buf += data.decode(errors="replace")
        return bool(data)
    def text(self):
        return ANSI.sub("", self.buf)
    def mark(self):
        return len(self.text())
    def wait(self, want, timeout, since=0):
        end = time.time() + timeout
        while time.time() < end:
            if want in self.text()[since:]:
                return True
            self.pump(0.05)
        return want in self.text()[since:]
    def settle(self, quiet=0.2, timeout=3.0):
        end = time.time() + timeout
        while time.time() < end and self.pump(quiet):
            pass
    def type(self, keys):
        # the screen is read as the keys go in: the editor redraws the line for each one, and on macOS a
        # terminal nobody reads holds about a kilobyte before the session stops, waiting to write more
        for ch in keys:
            os.write(self.fd, ch.encode()); self.pump(0.02)
    def until(self, pred, timeout):
        """wait for pred() to be true, reading the screen meanwhile"""
        end = time.time() + timeout
        while time.time() < end:
            v = pred()
            if v:
                return v
            self.pump(0.05)
        return pred()
    def enter(self, line, want, timeout=10):
        m = self.mark()
        self.type(line + "\n")
        ok = self.wait(want, timeout, m)
        self.settle()
        return ok, self.text()[m:]

home = tempfile.mkdtemp(prefix="cozy-pmap-")
s = Session(home)
ok, got = s.enter("let w = fn x -> ( let s = 0; for j = 1 : 40 do for i = 1 : 90000000 do s = s + i end end; s );", "cozy> ")
check(ok, "the session takes a definition: " + repr(got[-200:]))
m = s.mark()
s.type("pmap(w, 1 : 8, 2)\n")
kids = s.until(lambda: children(s.pid) if len(children(s.pid)) == 2 else None, 10) or []
check(len(kids) == 2, f"two workers were started (found {len(kids)}); the terminal shows {s.text()[m:][-200:]!r}")
s.type("\x03")
check(s.wait("cozy> ", 10, m + len("pmap(w, 1 : 8, 2)")), "Ctrl-C gives the prompt back: " + repr(s.text()[m:][-200:]))
check(s.until(lambda: not alive(kids), 5), "Ctrl-C leaves no worker running")
s.settle()
ok, got = s.enter("100 + 11", "111")
check(ok, "the session goes on after the interrupt: " + repr(got[-200:]))
ok, got = s.enter("pmap(fn x -> x * 2, [1, 2, 3])", "[2, 4, 6]")
check(ok, "and pmap works again: " + repr(got[-200:]))
check(end_pty(s.pid, s.fd), "Ctrl-D ends the session")
shutil.rmtree(home, ignore_errors=True)

# --- an interrupt sent to the session alone (the workers do not get it) ----------------------
with tempfile.NamedTemporaryFile("w", suffix=".cz", delete=False) as f:
    f.write(slow + 'pmap(slow, [1, 2, 3, 4, 5, 6, 7, 8], 2)\nprint("not reached")\n')
    script = f.name
stage = "an interrupt sent to the session alone"
p = subprocess.Popen(["./cozy", script], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, start_new_session=True)
started.append(p.pid)
kids = wait_for(lambda: children(p.pid) if len(children(p.pid)) == 2 else None, 10) or []
check(len(kids) == 2, f"the script started two workers (found {len(kids)})")
os.kill(p.pid, signal.SIGINT)
try:
    out, _ = p.communicate(timeout=10)
except subprocess.TimeoutExpired:
    os.killpg(p.pid, signal.SIGKILL); out, _ = p.communicate(); check(False, "an interrupted script ends")
check(b"not reached" not in out and p.returncode != 0, f"the interrupt ends the script (status {p.returncode})")
check(wait_for(lambda: not alive(kids), 5), "and its workers with it")

# --- a worker killed from outside -------------------------------------------------------------
stage = "a worker killed from outside"
p = subprocess.Popen(["./cozy", script], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, start_new_session=True)
started.append(p.pid)
kids = wait_for(lambda: children(p.pid) if len(children(p.pid)) == 2 else None, 10) or []
if kids:
    os.kill(kids[0], signal.SIGTERM)
try:
    out, _ = p.communicate(timeout=20)
except subprocess.TimeoutExpired:
    os.killpg(p.pid, signal.SIGKILL); out, _ = p.communicate(); check(False, "a session whose worker was killed does not wait for the others")
check(b"pmap: a worker process was killed (signal 15) before it finished" in out, "a killed worker is reported: " + repr(out[-200:]))
check(wait_for(lambda: not alive(kids), 5), "and the other worker is stopped")
os.unlink(script)
signal.alarm(0)

if fails:
    print(f"pmap: {fails} FAILED"); sys.exit(1)
print("pmap: output in order, interrupts, a killed worker: all as specified, and no worker left behind")
