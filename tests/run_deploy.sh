#!/usr/bin/env bash
# deploy.sh, proven: every guard fires, and a refusal leaves the remote
# exactly as it was (a guard that has never fired certifies nothing).
# The script under test runs in a scratch repository against a scratch bare
# remote, with a five-line Makefile standing in for the build — so nothing
# here touches this repository, its remote, or the network. Needs git, make
# and bash only. The verdict is the exit code.
set -u
cd "$(dirname "$0")/.."
DEPLOY="$PWD/deploy.sh"
command -v git >/dev/null || { echo "deploy: git not installed, skipping the release-script test"; exit 0; }
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
# The owner's git configuration must not reach the scratch repos (a global
# tag.gpgSign would stop the run at a passphrase prompt).
export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_NOSYSTEM=1
export GIT_AUTHOR_NAME=deploy-test GIT_AUTHOR_EMAIL=deploy@test.invalid
export GIT_COMMITTER_NAME=deploy-test GIT_COMMITTER_EMAIL=deploy@test.invalid
unset GIT_DIR GIT_WORK_TREE DEPLOY_TEST_CMD

fails=0; guards=0; releases=0

fresh() {   # a remote, and a clone of it on main at version 1.2.3, level with it
    cd "$T"; rm -rf origin.git w other
    git init -q --bare -b main origin.git
    git init -q -b main w; cd w
    printf '#define COZY_VERSION "1.2.3"\n' > version.h
    printf '# changelog\n\n## 1.2.3 — the one under test\n\n## 1.2.2 — older\n' > CHANGELOG.md
    printf 'all:\n\t@true\nclean:\n\t@true\ntest:\n\t@sh -c "$${DEPLOY_TEST_CMD:-true}"\ntest-asan:\n\t@true\n' > Makefile
    cp "$DEPLOY" deploy.sh
    git add -A; git commit -q -m "1.2.3"
    git remote add origin "$T/origin.git"; git push -q -u origin main
}
remote_state() { git ls-remote origin | sort; }
bad() { echo "deploy FAIL ($1): $2" >&2; [[ -n "${3:-}" ]] && sed 's/^/    /' <<<"$3" >&2; fails=$((fails+1)); }

# refuses NAME PATTERN [deploy args]: non-zero exit, the message says PATTERN,
# and neither the remote nor the checkout's HEAD has moved.
refuses() {
    local name="$1" pat="$2"; shift 2
    local before head out rc
    before="$(remote_state)"; head="$(git rev-parse HEAD)"
    out="$(bash ./deploy.sh "$@" 2>&1)"; rc=$?
    if [[ $rc -eq 0 ]]; then bad "$name" "it went through; wanted a refusal" "$out"; return; fi
    grep -q -- "$pat" <<<"$out" || { bad "$name" "refused, but without saying '$pat'" "$out"; return; }
    [[ "$(remote_state)" == "$before" ]] || { bad "$name" "refused, but the remote changed"; return; }
    [[ "$(git rev-parse HEAD)" == "$head" ]] || { bad "$name" "refused, but HEAD moved"; return; }
    guards=$((guards+1))
}

# releases NAME [deploy args]: exit 0, the remote's v1.2.3 is an annotated tag
# on this HEAD, the remote's main is this HEAD, and the tree is untouched.
releases() {
    local name="$1"; shift
    local head out rc
    head="$(git rev-parse HEAD)"
    out="$(bash ./deploy.sh "$@" 2>&1)"; rc=$?
    if [[ $rc -ne 0 ]]; then bad "$name" "rc=$rc; wanted a release" "$out"; return; fi
    [[ "$(git ls-remote origin 'refs/tags/v1.2.3^{}' | cut -f1)" == "$head" ]] || { bad "$name" "remote v1.2.3 is not an annotated tag on HEAD" "$out"; return; }
    [[ "$(git ls-remote origin refs/heads/main | cut -f1)" == "$head" ]] || { bad "$name" "remote main is not HEAD"; return; }
    [[ "$(git rev-parse HEAD)" == "$head" && -z "$(git status --porcelain)" ]] || { bad "$name" "the checkout was modified"; return; }
    releases=$((releases+1))
}

# --- arguments ---------------------------------------------------------------
fresh; refuses "a tarball, the old usage" "no longer deployed" "$T/cozy-v0.1.22.tar.gz"
fresh; refuses "unknown argument" "unknown argument" --force

# --- the tree ----------------------------------------------------------------
fresh; git checkout -q -b topic
       refuses "not on main" "tagged from main"
fresh; echo "edit" >> CHANGELOG.md
       refuses "modified tracked file" "uncommitted or untracked"
fresh; echo "stray" > notes.txt
       refuses "untracked file" "uncommitted or untracked"
fresh; printf '#define COZY_VERSION "1.2.4"\n' > version.h; git commit -q -am "bump, no changelog"
       refuses "changelog does not know the version" "top entry is 1.2.3"

# --- the remote --------------------------------------------------------------
fresh; git clone -q "$T/origin.git" "$T/other"
       ( cd "$T/other" && echo "elsewhere" > elsewhere.txt && git add -A && git commit -q -m "from another machine" && git push -q origin main )
       refuses "the remote is ahead" "has commits this checkout lacks"
fresh; releases "level with the remote"
       refuses "the tag exists" "this version is released"
       git tag -d v1.2.3 >/dev/null
       refuses "the tag exists only on the remote" "this version is released"

# --- the suite ---------------------------------------------------------------
fresh; DEPLOY_TEST_CMD="echo SUITE-RED; false" refuses "a red suite" "SUITE-RED"
fresh; DEPLOY_TEST_CMD="echo generated > stray.out" refuses "the suite leaves a file behind" "changed the tree"
       rm -f stray.out
fresh; DEPLOY_TEST_CMD="echo drift >> CHANGELOG.md" refuses "the suite rewrites a tracked file" "changed the tree"
fresh; DEPLOY_TEST_CMD=false releases "--no-test skips the suite" --no-test

# --- publishing --------------------------------------------------------------
fresh; echo "more" > more.txt; git add -A; git commit -q -m "a local commit"
       releases "main is ahead: fast-forward, then tag"
fresh; printf '#!/bin/sh\nexit 1\n' > "$T/origin.git/hooks/pre-receive"; chmod +x "$T/origin.git/hooks/pre-receive"
       refuses "the remote rejects the tag" "local tag was removed"
       git rev-parse -q --verify refs/tags/v1.2.3 >/dev/null && bad "the remote rejects the tag" "the local tag survived the rejected push"
       echo "more" > more.txt; git add -A; git commit -q -m "a local commit"
       refuses "the remote rejects main" "push of main was rejected"
       git rev-parse -q --verify refs/tags/v1.2.3 >/dev/null && bad "the remote rejects main" "a tag was made without main"

# The remote moves while the suite runs, and this checkout has a commit of its
# own: the two have diverged. The other machine's commit must survive — a
# rejected push, never a forced one, never a merge.
fresh; git clone -q "$T/origin.git" "$T/other"
       echo "more" > more.txt; git add -A; git commit -q -m "a local commit"
       out="$(DEPLOY_TEST_CMD="cd '$T/other' && echo race > race.txt && git add -A && git commit -q -m 'pushed during the suite' && git push -q origin main" bash ./deploy.sh 2>&1)"; rc=$?
       theirs="$(git -C "$T/other" rev-parse HEAD)"
       if   [[ $rc -eq 0 ]]; then bad "the remote moves during the suite" "it went through" "$out"
       elif ! grep -q "push of main was rejected" <<<"$out"; then bad "the remote moves during the suite" "no rejection message" "$out"
       elif [[ "$(git ls-remote origin refs/heads/main | cut -f1)" != "$theirs" ]]; then bad "the remote moves during the suite" "the other machine's commit was overwritten"
       elif [[ -n "$(git ls-remote --tags origin)" ]]; then bad "the remote moves during the suite" "a tag was pushed"
       else guards=$((guards+1)); fi

if [[ $fails -ne 0 ]]; then echo "deploy: $fails FAILED" >&2; exit 1; fi
echo "deploy: $guards refusals leave the remote untouched; $releases releases tag exactly HEAD"
