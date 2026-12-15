#!/usr/bin/env bash
# Scripts and lookfor: the things whose output is several lines, which the
# one-line goldens cannot hold.
#   - a script echoes every statement that does not end in ';', the same from
#     the shell (cozy file.cz) and from a session (run("file.cz"));
#   - quiet on request, the same two ways, and inherited by nested files;
#   - load stays quiet; a run script's names are the workspace's own;
#   - lookfor lists builtins, package functions (with their package) and the
#     sections of the books, and the prompt takes the words bare.
# The verdict is the exit code.
set -u
cd "$(dirname "$0")/.."
# make test-asan runs this with VMTEST=./vmtest-asan: the session checks go
# through the sanitizer build (a sanitizer report is extra output, so a
# failure), and the checks that need the ./cozy binary are left to make test.
WITH_COZY=1; [[ -n "${VMTEST:-}" ]] && WITH_COZY=0
VMTEST="${VMTEST:-./vmtest}"
[[ -x "$VMTEST" ]] || { echo "script: $VMTEST not built" >&2; exit 2; }
[[ $WITH_COZY == 0 || -x ./cozy ]] || { echo "script: ./cozy not built" >&2; exit 2; }
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
fails=0; n=0
S=tests/data/script.cz
want() {   # want NAME EXPECTED ACTUAL   (exact, whole output)
    n=$((n+1))
    [[ "$2" == "$3" ]] && return
    echo "script FAIL ($1)" >&2; echo "  want: $(printf '%s' "$2" | sed 's/$/\\n/' | tr -d '\n')" >&2
    echo "  got:  $(printf '%s' "$3" | sed 's/$/\\n/' | tr -d '\n')" >&2; fails=$((fails+1))
}
has() {    # has NAME PATTERN ACTUAL    (a fixed string somewhere in the output)
    n=$((n+1))
    grep -qF -- "$2" <<<"$3" && return
    echo "script FAIL ($1): no '$2' in:" >&2; sed 's/^/    /' <<<"$3" >&2; fails=$((fails+1))
}
hasnt() { n=$((n+1)); grep -qF -- "$2" <<<"$3" || return 0; echo "script FAIL ($1): unexpected '$2'" >&2; fails=$((fails+1)); }
vm() { printf '%s\n' "$1" | "$VMTEST" 2>&1; }

ECHOED=$'42\nb is 43'
[[ $WITH_COZY == 1 ]] && want "cozy file.cz echoes"            "$ECHOED"   "$(./cozy $S 2>&1)"
[[ $WITH_COZY == 1 ]] && want "cozy --quiet file.cz"           "b is 43"   "$(./cozy --quiet $S 2>&1)"
[[ $WITH_COZY == 1 ]] && want "cozy -q file.cz"                "b is 43"   "$(./cozy -q $S 2>&1)"
want "run echoes, as the shell does"  "$ECHOED"   "$(vm "run(\"$S\")")"
want "run, quiet"                     "b is 43"   "$(vm "run(\"$S\", \"quiet\")")"
want "load is quiet"                  "b is 43"   "$(vm "load(\"$S\")")"
want "run sets ans, as typing would"  $'42\nb is 43\n84' "$(vm "run(\"$S\"); a + a")"
want "after run, the names are there" $'b is 43\n85'     "$(vm "run(\"$S\", \"quiet\"); a + b")"

# nesting: quiet is inherited downward, echo is not forced upward
printf 'let outer = 1\nrun("%s")\n' "$PWD/$S" > "$T/outer.cz"
[[ $WITH_COZY == 1 ]] && want "a script that runs a script"    $'1\n42\nb is 43' "$(./cozy "$T/outer.cz" 2>&1)"
[[ $WITH_COZY == 1 ]] && want "--quiet reaches the inner run"  "b is 43"         "$(./cozy --quiet "$T/outer.cz" 2>&1)"
want "run quiet reaches the inner"    "b is 43"         "$(vm "run(\"$T/outer.cz\", \"quiet\")")"
want "load reaches the inner run"     "b is 43"         "$(vm "load(\"$T/outer.cz\")")"
want "quiet does not outlive the run" $'b is 43\n42\nb is 43' "$(vm "run(\"$S\", \"quiet\"); run(\"$S\")")"
printf 'let ok = 1;\nlet bad = nosuchname + 1\n' > "$T/err.cz"
want "nor an error inside a quiet run" $'42\nb is 43' "$(printf 'run("%s", "quiet")\nrun("%s")\n' "$T/err.cz" "$S" | ./vmtest 2>/dev/null)"
want "nor an error inside a load"      $'42\nb is 43' "$(printf 'load("%s")\nrun("%s")\n' "$T/err.cz" "$S" | ./vmtest 2>/dev/null)"

# who: a loaded file's names are grouped under it; a run script's are plain workspace names
out="$(vm "load(\"$S\"); who")";  has "who groups a loaded file" "script" "$out"
out="$(vm "run(\"$S\", \"quiet\"); who")"
has   "who lists a run script's names" "a " "$out"
hasnt "who does not group a run script" "script.cz" "$out"

# errors say which file
has "an error names the script" "run: error in '$T/err.cz': undefined name 'nosuchname'" "$(vm "run(\"$T/err.cz\")")"
printf 'run("%s")\n' "$T/err.cz" > "$T/wrap.cz"
out="$(vm "run(\"$T/wrap.cz\")")"
has   "a nested error names the inner file" "run: error in '$T/err.cz'" "$out"
hasnt "and is not wrapped twice"            "wrap.cz" "$out"
[[ $WITH_COZY == 1 ]] && has "the usage text names the flag" "--quiet" "$(./cozy --help)"

# lookfor
out="$(vm 'lookfor("standard deviation")')"
has "lookfor: the builtins group"   "builtins"                "$out"
has "lookfor: finds std"            "    std "                "$out"
has "lookfor: the books group"      "books"                   "$out"
out="$(vm 'lookfor("POLYNOMIAL")')"
has "lookfor: case does not matter, and a package function is tagged" "[poly]" "$out"
has "lookfor: says how to get it"   'load("name") first'      "$out"
out="$(vm 'lookfor("omit")')"
for f in sum mean var std median min max sumsq demean; do has "lookfor omit lists $f" "    $f " "$out"; done
# (the word was "mean" until 0.1.80: by then thirty package functions said
# "mean" somewhere, the listing is capped, and each new docstring that used
# the word pushed movavg off the end and failed this line)
has   "lookfor: one word finds movavg (a trailing mean)" "movavg" "$(vm 'lookfor("trailing")')"
out="$(vm 'lookfor("mean dimension")')"
has   "lookfor: several words must all appear"   "    mean " "$out"
hasnt "lookfor: ... so one word's hits drop out" "movavg"   "$out"
has "lookfor: a book section by its text" "manual" "$(vm 'lookfor("conversation")' ; vm 'lookfor("semicolon")')"
has "lookfor: nothing found says so" 'nothing mentions "zzzqqqxx"' "$(vm 'lookfor("zzzqqqxx")')"
has "lookfor with no argument explains itself" "finds things by what they do" "$(vm 'lookfor')"
out="$(vm 'lookfor("matrix")')"
has "lookfor: a long list is capped and says so" "more: add a word to narrow it" "$out"
# found from another directory: the books travel with the binary
has "lookfor finds the books from elsewhere" "manual" "$(cd "$T" && printf 'lookfor("semicolon")\n' | "$OLDPWD/$VMTEST" 2>&1)"
# the prompt takes the words bare; an assignment to a variable of that name is not a search
if [[ $WITH_COZY == 1 ]]; then
    out="$(printf 'lookfor standard deviation\n' | ./cozy 2>&1)"
    has "prompt: lookfor words" "    std " "$out"
    out="$(printf 'let lookfor = 3\nlookfor\n' | ./cozy 2>&1)"
    has "prompt: a variable named lookfor still works" "3" "$out"
    # help and who take names bare too (0.1.75)
    out="$(printf 'load("dist");\nhelp norm.pdf\n' | ./cozy 2>&1)"
    has   "prompt: help name.field" "  norm.pdf(x, mu, sigma)" "$out"
    out="$(printf 'load("dist");\nhelp dist\n' | ./cozy 2>&1)"
    has   "prompt: help pkg lists its records" "    norm             pdf cdf inv rand logpdf" "$out"
    out="$(printf 'load("dist");\nwho dist sorted\n' | ./cozy 2>&1)"
    has   "prompt: who pkg" "  betadist     record     (5 fields)" "$out"
    out="$(printf 'help "sqrt" ;\n' | ./cozy 2>&1)"
    has   "prompt: help with a quoted name and a semicolon" "  sqrt(x)" "$out"
    out="$(printf 'let who = 3\nwho\nwho + 1\n' | ./cozy 2>&1)"
    has   "prompt: a variable named who still works" "4" "$out"
fi
# a package's function is named as it is called: by help, in a package's listing, in a trace (0.1.75)
out="$(vm 'load("dist"); help(norm.pdf)')"
has   "help: the name a package function is called by" "  norm.pdf(x, mu, sigma)" "$out"
has   "help: the description without the repeated signature" "      normal density at x." "$out"
hasnt "help: not the name its file gave it" "dist_norm_pdf" "$out"
out="$(vm 'load("dist"); let f = mcmc.metropolis; help(f)')"
has   "help: also when held in a variable" "  mcmc.metropolis(logp, x0, n, opts = {})" "$out"
out="$(vm 'load("dist"); help(eval("dist_phi", "dist"))')"
has   "help: a helper says it is one" "package helper, not exported, 1 argument  (packages/dist.cz)" "$out"
out="$(vm 'load("dist"); help("dist")')"
has   "help(pkg): the record a builtin's name covers is listed" "    norm             pdf cdf inv rand logpdf" "$out"
has   "help(pkg): says how to reach one function" "help(norm.pdf) for one function of a record" "$out"
out="$(vm 'load("dsge"); dsge.bk(dsge.rbc())')"
has   "trace: public name, file and line" "    in dsge.bk (packages/dsge.cz line " "$out"
has   "trace: a helper by its own name" "    in dg_ss (packages/dsge.cz line " "$out"


if [[ $fails -ne 0 ]]; then echo "script: $fails of $n FAILED" >&2; exit 1; fi
echo "script: $n checks — files echo from shell and session alike, quiet on request; lookfor finds by description; help, who and traces name a package function as it is called"
