#!/usr/bin/env bash
# Cozy regression runner.
#
# Each .test file is a flat list of cases. A case is one input line followed by
# its expectation line:
#
#     <input>
#     => <exact stdout>        value test: stdout must equal this, stderr empty
#     <input>
#     => !<substring>          error test: stdout empty, stderr must contain this
#
# SESSION BLOCKS (0.0.28, the charter's session-block debt): an input line
# beginning with '.. ' continues the PREVIOUS case's session — state (lets,
# loads, ans, the rng) carries across the chain. The runner replays the
# chain's prefix into one vmtest process (vmtest holds one Interp across
# stdin), and this case's expectation applies to the last line's output.
# Error cases work mid-chain: earlier chain lines were already verified
# clean, so stderr belongs to the current line.
#
# '#' lines and blank lines are ignored. Inputs are fed to ./vmtest, which reads
# a line, evaluates it, and prints the value of the last (non-';'-suppressed)
# statement — so one input line yields one output line.
#
# Modes:
#   run.sh                 golden comparison; exits nonzero if any test fails
#   run.sh --asan          run every input through ./vmtest-asan and fail on any
#                          AddressSanitizer / LeakSanitizer / UBSan diagnostic
set -u
cd "$(dirname "$0")/.."                      # project root

ASAN=0
[[ "${1:-}" == "--asan" ]] && ASAN=1
VMTEST="${VMTEST:-./vmtest}"
[[ $ASAN == 1 ]] && VMTEST="${VMTEST_ASAN:-./vmtest-asan}"

if [[ ! -x "$VMTEST" ]]; then echo "runner: $VMTEST not built" >&2; exit 2; fi

# No input may signal a process it did not start. `kill $PPID` in a shell is "whoever my parent is now", and a
# shell whose parent has just died is adopted: on a desktop, by the session's manager, which the user owns and
# can kill. From 0.1.83 to 0.2.19 one input did exactly that and ended the owner's session, several times in
# one day (PLAYBOOK, "the test that killed the session"). The one form allowed looks at what the parent is
# before it signals it.
GUARDED='case $(basename $(ps -o comm= -p $PPID)) in vmtest*|cozy*) kill -9 $PPID;; esac'
unsafe=$(grep -n -E '(^|[^a-z])(kill|pkill|killall)([^a-z]|$)' tests/*.test | grep -v -E '^[^:]*:[0-9]*:(#|=>)' | grep -v -F "$GUARDED")
if [[ -n "$unsafe" ]]; then
  echo "runner: refused. These inputs send a signal, and not by the guarded form (tests/run.sh says why):" >&2
  echo "$unsafe" | cut -c1-200 >&2
  exit 2
fi
for src in *.c *.h; do
  [[ "$src" == repl.c || "$src" == main.c ]] && continue
  [[ -e "$src" && "$src" -nt "$VMTEST" ]] && { echo "runner: WARNING: $src is newer than $VMTEST (stale binary? run 'make test' / 'make test-asan')" >&2; break; }
done

total=0 passed=0 failed=0
RED=$'\033[31m'; GRN=$'\033[32m'; DIM=$'\033[2m'; RST=$'\033[0m'
[[ -t 1 ]] || { RED=""; GRN=""; DIM=""; RST=""; }
errf="$(mktemp)"; trap 'rm -f "$errf"' EXIT

# each input gets GOLDEN_TIMEOUT seconds (300), where there is a timeout command (not on a stock macOS)
LIMIT=""
command -v timeout >/dev/null 2>&1 && LIMIT="timeout ${GOLDEN_TIMEOUT:-300}"

rstrip() { printf '%s' "$1" | sed -e 's/[[:space:]]*$//'; }

run_one() {
    local input=$1 exp=$2 file=$3 prefix=${4:-}
    total=$((total+1))
    local out err
    out="$(printf '%s' "$prefix$input
" | $LIMIT "$VMTEST" 2>"$errf")"
    # an input that did not end is a failure with its own words, in either mode (0.2.6: a golden of fsolve
    # stopped ending, and the suite waited with it)
    if [[ $? == 124 && -n "$LIMIT" ]]; then out=""; echo "cozy trap: no answer after ${GOLDEN_TIMEOUT:-300} seconds" >>"$errf"; fi
    err="$(cat "$errf")"
    local pn=0
    if [[ -n "$prefix" ]]; then
        pn=$(printf '%s' "$prefix" | grep -c '')            # prior chain lines
        local on; on=$(printf '%s' "$out" | grep -c '')
        if [[ "$exp" == '!'* ]]; then
            # error case mid-chain: current line must add NO stdout line
            if [[ $on -gt $pn ]]; then out="${out##*$'\n'}"; else out=""; fi
        else
            out="${out##*$'\n'}"                           # value case: last line
        fi
    fi

    if [[ $ASAN == 1 ]]; then                # memory-safety sweep only
        # 'cozy trap:' is what a self-check compiled into the sanitizer build prints before it aborts (0.2.5)
        if grep -qE 'AddressSanitizer|LeakSanitizer|runtime error:|cozy trap:|KINDTRAP' "$errf"; then
            failed=$((failed+1))
            printf '%sASAN%s %s\n      %s\n' "$RED" "$RST" "$file" "$input"
            grep -E 'SUMMARY|ERROR|runtime error:|cozy trap:|KINDTRAP' "$errf" | head -2 | sed 's/^/      /'
        else passed=$((passed+1)); fi
        return
    fi

    out="$(rstrip "$out")"
    local ok=0
    if [[ "$exp" == '!'* ]]; then            # error expected
        local sub="${exp#!}"
        [[ -z "$out" && "$err" == *"$sub"* ]] && ok=1
    else                                     # value expected
        [[ "$out" == "$exp" && -z "$err" ]] && ok=1
    fi

    if [[ $ok == 1 ]]; then passed=$((passed+1))
    else
        failed=$((failed+1))
        printf '%sFAIL%s %s\n      in:   %s\n      want: %s\n      got:  stdout=[%s] stderr=[%s]\n' \
               "$RED" "$RST" "$file" "$input" "$exp" "$out" "$(rstrip "$err")"
    fi
}

run_file() {
    local f=$1 input="" have=0 prefix=""
    # a file whose first line is "# native-only" is skipped under the wasm
    # rite (VMTEST_WASM=1): the browser build declines that feature by design
    if [[ "${VMTEST_WASM:-0}" == 1 ]] && head -1 "$f" | grep -q '^# native-only'; then
        echo "skip $f (native-only)"; return
    fi
    while IFS= read -r raw || [[ -n "$raw" ]]; do
        local line="${raw%$'\r'}"
        local t="${line#"${line%%[![:space:]]*}"}"      # ltrim
        [[ -z "$t" || "$t" == '#'* ]] && continue
        if [[ "$t" == '=>'* ]]; then
            local exp="${t#=>}"; exp="${exp# }"
            if [[ $have == 1 ]]; then run_one "$input" "$exp" "$(basename "$f")" "$prefix"; have=0
            else echo "runner: '=>' with no input in $f: $t" >&2; fi
        else
            if [[ "$t" == '.. '* ]]; then
                prefix="$prefix$input
"; input="${t#.. }"
            else
                prefix=""; input="$t"
            fi
            have=1
        fi
    done < "$f"
}

files=( tests/*.test )
[[ -e "${files[0]}" ]] || { echo "runner: no tests/*.test files" >&2; exit 2; }
for f in "${files[@]}"; do run_file "$f"; done

echo
if [[ $ASAN == 1 ]]; then
    if [[ $failed == 0 ]]; then printf '%sasan: %d inputs clean%s\n' "$GRN" "$total" "$RST"
    else printf '%sasan: %d/%d inputs flagged%s\n' "$RED" "$failed" "$total" "$RST"; fi
else
    if [[ $failed == 0 ]]; then printf '%s%d passed%s, %d total\n' "$GRN" "$passed" "$RST" "$total"
    else printf '%s%d passed, %d FAILED%s, %d total\n' "$RED" "$passed" "$failed" "$RST" "$total"; fi
fi
[[ $failed == 0 ]]
