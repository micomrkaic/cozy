#!/usr/bin/env python3
"""Suite lint (0.1.70): what `make test` may ask the machine for by name.

The suite's own requirements are bash, sh, python3 and timeout. Anything else
(node, emacs, gnuplot, a browser) is optional, and an optional tool named on
a recipe line is not optional: make fails with "No such file or directory"
before any script can decide to skip. So every recipe line of `test` must
start with one of the four, and an optional tool is reached through a script
that looks for it first. Two checks:

  1. each recipe line of the Makefile's `test` target starts (after @, after
     VAR=value words, after `timeout N`) with bash, sh or python3;
  2. tests/run_browser.sh, run with an empty PATH, skips with exit 0, and
     with COZY_REQUIRE_BROWSER set fails with exit 1;
  3. tests/run_gui.sh, with no cozy-qt to run, skips with exit 0, and with
     COZY_REQUIRE_GUI set fails with exit 1 (0.2.11).

The verdict is the exit code."""
import os, re, shutil, subprocess, sys

ALLOWED = {"bash", "sh", "python3"}

def fail(msg):
    print("suite tools: " + msg); sys.exit(1)

lines, inside = [], False
for raw in open("Makefile", encoding="utf-8").read().split("\n"):
    if raw.startswith("test:"):
        inside = True; continue
    if inside:
        if not raw.startswith("\t"): break
        lines.append(raw.strip())
if not lines: fail("cannot find the test recipe in the Makefile")

for line in lines:
    cmd = line.lstrip("@")
    cmd = re.sub(r'^(?:\w+=(?:"[^"]*"|\S*)\s+)+', "", cmd)     # VAR=value prefixes
    words = cmd.split()
    if words and words[0] == "timeout": words = words[2:]
    if not words or words[0] not in ALLOWED:
        fail(f"the test recipe names '{words[0] if words else '?'}' directly:\n    {line}\n"
             "  a tool the suite does not require must be reached through a script that checks for it "
             "(tests/run_browser.sh, tests/run_emacs.sh, tests/run_gui.sh)")

bash = shutil.which("bash")
for require, want in (("", 0), ("1", 1)):
    env = {"PATH": ""}
    if require: env["COZY_REQUIRE_BROWSER"] = require
    r = subprocess.run([bash, "tests/run_browser.sh"], env=env, capture_output=True, text=True)
    if r.returncode != want or "node not installed" not in r.stdout:
        fail(f"tests/run_browser.sh without node{' and COZY_REQUIRE_BROWSER set' if require else ''}: "
             f"exit {r.returncode} (want {want}), said: {r.stdout.strip() or r.stderr.strip()}")

# the window: with no cozy-qt built it skips, and fails where one is required
for require, want in (("", 0), ("1", 1)):
    env = {"PATH": os.environ.get("PATH", ""), "COZY_QT": "/nonexistent/cozy-qt"}
    if require: env["COZY_REQUIRE_GUI"] = require
    r = subprocess.run([bash, "tests/run_gui.sh"], env=env, capture_output=True, text=True)
    if r.returncode != want or "cozy-qt is not built" not in r.stdout:
        fail(f"tests/run_gui.sh without cozy-qt{' and COZY_REQUIRE_GUI set' if require else ''}: "
             f"exit {r.returncode} (want {want}), said: {r.stdout.strip() or r.stderr.strip()}")

print(f"suite tools: the test recipe ({len(lines)} lines) asks only for bash, sh, python3, timeout; "
      "without node the browser tests skip, and fail where a browser is required; "
      "without cozy-qt the window's test skips, and fails where the window is required")
