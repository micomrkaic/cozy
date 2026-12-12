#!/usr/bin/env bash
# The browser tests: the nowcast page and the playground (both engines), in
# Chromium under Playwright, run by node. Each script skips politely when
# Playwright or a browser is missing — but it can only say so once node has
# started it. On a machine with no node at all, make itself died ("node: No
# such file or directory", the owner's X1 deploying 0.1.70) after the whole
# suite had passed. So the question is asked here, before the tool is:
# no node -> skip, or FAIL where COZY_REQUIRE_BROWSER says a browser is
# required (CI). tools/check_suite_tools.py (in make test) runs this script
# with an empty PATH and checks both verdicts.
cd "${0%/*}/.." || exit 1
if ! command -v node >/dev/null 2>&1; then
    if [ -n "${COZY_REQUIRE_BROWSER:-}" ]; then
        echo "browser tests: node not installed, and COZY_REQUIRE_BROWSER is set: FAIL"
        exit 1
    fi
    echo "browser tests: node not installed, skipping (nowcast page, playground)"
    exit 0
fi
node tests/run_nowcast_page.js && node tests/run_playground_page.js
