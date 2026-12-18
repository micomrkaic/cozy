#!/usr/bin/env bash
# cozy-qt, the REPL in a window (0.2.11): tests/run_gui.py drives it
# offscreen. The window is built only where Qt 6 is installed, so on a
# machine without it there is no ./cozy-qt and nothing to test: skip, or
# FAIL where COZY_REQUIRE_GUI says the window is required (CI). The question
# is asked here, before anything is started, for the reason
# tests/run_browser.sh gives; tools/check_suite_tools.py (in make test) runs
# this script with no cozy-qt to find and checks both verdicts.
cd "${0%/*}/.." || exit 1
QT="${COZY_QT:-./cozy-qt}"
if [ ! -x "$QT" ]; then
    if [ -n "${COZY_REQUIRE_GUI:-}" ]; then
        echo "gui tests: cozy-qt is not built (Qt 6 not installed?), and COZY_REQUIRE_GUI is set: FAIL"
        exit 1
    fi
    echo "gui tests: cozy-qt is not built (it needs Qt 6), skipping (the window)"
    exit 0
fi
timeout 600 python3 tests/run_gui.py "$QT"
