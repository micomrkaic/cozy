#!/usr/bin/env python3
"""No test input may kill the session it runs in (0.2.20).

Two inputs of tests/118_pmap_native.test have a pmap worker killed by a shell
it starts, which names the worker as $PPID. pmap kills the other workers the
moment one dies. A shell whose worker has just been killed is an orphan, and
an orphan is adopted: by init on a server, and on a desktop by the session's
own manager (`systemd --user`), a process the user owns and can kill. From
0.1.83 to 0.2.19 the input read `kill -9 $PPID`, and when the adopted shell
came to read $PPID it killed the session's manager: every program of the
owner's session died with it, several times in one day. CI and the
development sandbox never showed it: there the adopter is a process the test
may not signal.

How often the race is lost depends on the machine and on its state. Measured
here at 0.2.20 with the unguarded input, under a process that adopts orphans:
91 of 200 runs under the sanitizer build and 3 of 200 under the plain one,
and an hour later, after the machine had restarted, 3 of 120 under the
sanitizer build. So a check that waits for the race is not a check, and this
has two parts.

1. On every platform, and certain: the shell command of each input that
   sends a signal is run as the child of a process that is NOT a Cozy binary,
   which is the orphan's position exactly. That process must not be
   signalled. `kill -9 $PPID` kills it every time.
2. On Linux, the inputs themselves, many times, under a process that adopts
   orphans as a session's manager does (PR_SET_CHILD_SUBREAPER). It must
   never be killed. This is the real path, and it catches only as often as
   the race is lost.

That a guarded shell still kills its worker is the golden test's own
expectation ("a worker process was killed"). The binary for part 2 is
$VMTEST, or ./vmtest. The verdict is the exit code."""
import ctypes, glob, os, re, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
os.chdir(ROOT)
BIN = os.environ.get("VMTEST", "./vmtest")
RUNS = int(os.environ.get("ORPHAN_RUNS", "30"))
SIGNALS = re.compile(r"(^|[^a-z])(kill|pkill|killall)([^a-z]|$)")

if len(sys.argv) > 2 and sys.argv[1] == "--parent":
    # part 1's parent: not a Cozy binary. The shell is its child, as an adopted orphan is its adopter's.
    subprocess.run(["sh", "-c", sys.argv[2]], capture_output=True, timeout=60)
    sys.exit(0)
if len(sys.argv) > 2 and sys.argv[1] == "--adopt":
    # part 2's stand-in for the session's manager: adopt orphans, run the input once, give a late orphan its turn
    ctypes.CDLL("libc.so.6", use_errno=True).prctl(36, 1, 0, 0, 0)            # PR_SET_CHILD_SUBREAPER
    subprocess.run([BIN], input=sys.argv[2] + "\n", capture_output=True, text=True, timeout=120)
    time.sleep(0.3)
    sys.exit(0)

inputs = []
for f in sorted(glob.glob("tests/*.test")):
    for line in open(f, encoding="utf-8"):
        line = line.rstrip("\n")
        if line.startswith("#") or line.startswith("=>") or not line.strip(): continue
        if SIGNALS.search(line): inputs.append((f, line[3:] if line.startswith(".. ") else line))
if not inputs:
    print("orphan: no input of tests/*.test sends a signal"); sys.exit(0)

def ended(args):
    r = subprocess.run([sys.executable, os.path.abspath(__file__)] + args)
    return r.returncode

bad = []
shells = 0
for f, line in inputs:
    cmds = [c for c in re.findall(r'system\("((?:[^"\\]|\\.)*)"\)', line) if SIGNALS.search(c)]
    if not cmds: bad.append(f"{f}: an input sends a signal and not from a system(\"...\") this script can read: {line[:100]}")
    for c in cmds:
        shells += 1
        rc = ended(["--parent", c])
        if rc != 0: bad.append(f"{f}: the shell `{c[:90]}`, started by a process that is not a Cozy binary, ended that process (exit {rc})")

note = "part 2 skipped: a process that adopts orphans is made with Linux's prctl"
if sys.platform.startswith("linux") and not bad:
    if not os.access(BIN, os.X_OK):
        print(f"orphan: {BIN} is not built"); sys.exit(1)
    killed = other = 0
    for f, line in inputs:
        for _ in range(RUNS):
            rc = ended(["--adopt", line])
            if rc == -9: killed += 1
            elif rc != 0: other += 1
    if killed or other:
        bad.append(f"the process that adopts orphans was killed in {killed} of {len(inputs) * RUNS} runs of the inputs ({BIN})"
                   + (f", and ended otherwise in {other}" if other else ""))
    note = f"and {RUNS} runs of each input under a process that adopts orphans ({BIN}) never signalled it"

if bad:
    print("orphan: FAIL:\n    " + "\n    ".join(bad)); sys.exit(1)
print(f"orphan: {len(inputs)} inputs send a signal; their {shells} shells, started by a process that is not a Cozy binary, leave it alone; {note}")
