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
import select
import signal
import subprocess
import sys
import time

try:
    import pty
except ImportError:
    print("pmap: no pty on this platform, skipping"); sys.exit(0)
if not os.path.exists("./cozy"):
    print("pmap: ./cozy is not built"); sys.exit(1)

fails = 0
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
    return subprocess.run(["./cozy"], input=src, capture_output=True, text=True, timeout=120)

# --- output: in the order of the elements, and map's ---------------------------------
# the early elements take longest, so their workers finish last
body = 'fn x -> ( system("sleep " + str((7 - x) / 20)); print("element", x); print("  its square", x * x); x )'
pm = run(f'let r = pmap({body}, [1, 2, 3, 4, 5, 6], 6);\n').stdout
mp = run(f'let r = map({body}, [1, 2, 3, 4, 5, 6]);\n').stdout
check("element 1\n  its square 1\nelement 2" in pm and pm.count("element") == 6, "the workers' output arrives whole: " + repr(pm))
check(pm == mp, "pmap prints what map prints, in map's order:\n" + pm + "---\n" + mp)
r = run('pmap(fn x -> ( print("before", x); if x == 4 then error("four") else x end ), [1, 2, 3, 4, 5, 6], 3);\n')
check(r.stdout.count("before") == 4 and "before 4" in r.stdout and "before 5" not in r.stdout,
      "a raise is preceded by what the calls up to it printed, and by nothing after: " + repr(r.stdout))
check("pmap: element 4: four" in r.stderr + r.stdout, "the raise names its element: " + repr(r.stderr))

slow = "let slow = fn x -> ( let s = 0; for j = 1 : 40 do for i = 1 : 90000000 do s = s + i end end; s + x )\n"

# --- Ctrl-C at a terminal ---------------------------------------------------------------
pid, fd = pty.fork()
if pid == 0:
    os.execv("./cozy", ["./cozy"])
read_until(fd, b"> ", 10)
os.write(fd, slow.encode()); read_until(fd, b"> ", 10)
os.write(fd, b"pmap(slow, [1, 2, 3, 4, 5, 6, 7, 8], 2)\n")
kids = wait_for(lambda: children(pid) if len(children(pid)) == 2 else None, 10) or []
check(len(kids) == 2, f"two workers were started (found {len(kids)})")
os.write(fd, b"\x03")
out = read_until(fd, b"> ", 10)
check(b"> " in out, "Ctrl-C gives the prompt back")
check(wait_for(lambda: not alive(kids), 5), "Ctrl-C leaves no worker running")
os.write(fd, b"100 + 11\n")
check(b"111" in read_until(fd, b"111", 10), "the session goes on after the interrupt")
os.write(fd, b"pmap(fn x -> x * 2, [1, 2, 3])\n")
check(b"[2, 4, 6]" in read_until(fd, b"[2, 4, 6]", 10), "and pmap works again")
os.write(fd, b"\x04")
try:
    os.waitpid(pid, 0)
except ChildProcessError:
    pass
os.close(fd)

# --- an interrupt sent to the session alone (the workers do not get it) ----------------------
import tempfile
with tempfile.NamedTemporaryFile("w", suffix=".cz", delete=False) as f:
    f.write(slow + 'pmap(slow, [1, 2, 3, 4, 5, 6, 7, 8], 2)\nprint("not reached")\n')
    script = f.name
p = subprocess.Popen(["./cozy", script], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, start_new_session=True)
kids = wait_for(lambda: children(p.pid) if len(children(p.pid)) == 2 else None, 10) or []
check(len(kids) == 2, f"the script started two workers (found {len(kids)})")
os.kill(p.pid, signal.SIGINT)
try:
    out, _ = p.communicate(timeout=10)
except subprocess.TimeoutExpired:
    p.kill(); out, _ = p.communicate(); check(False, "an interrupted script ends")
check(b"not reached" not in out and p.returncode != 0, f"the interrupt ends the script (status {p.returncode})")
check(wait_for(lambda: not alive(kids), 5), "and its workers with it")

# --- a worker killed from outside -------------------------------------------------------------
p = subprocess.Popen(["./cozy", script], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, start_new_session=True)
kids = wait_for(lambda: children(p.pid) if len(children(p.pid)) == 2 else None, 10) or []
if kids:
    os.kill(kids[0], signal.SIGTERM)
try:
    out, _ = p.communicate(timeout=20)
except subprocess.TimeoutExpired:
    p.kill(); out, _ = p.communicate(); check(False, "a session whose worker was killed does not wait for the others")
check(b"pmap: a worker process was killed (signal 15) before it finished" in out, "a killed worker is reported: " + repr(out[-200:]))
check(wait_for(lambda: not alive(kids), 5), "and the other worker is stopped")
os.unlink(script)

if fails:
    print(f"pmap: {fails} FAILED"); sys.exit(1)
print("pmap: output in order, interrupts, a killed worker: all as specified, and no worker left behind")
