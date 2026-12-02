#!/usr/bin/env bash
# deploy.sh — verify this checkout and tag it as a release.
#   usage: ./deploy.sh [--no-test]
#
# The repository is the source of truth. Work reaches main as commits (pull
# requests, merged); the commit that carries a version bump is the release.
# This script proves that commit on this machine and names it:
#   1. guards  on main, clean tree, CHANGELOG's top entry is version.h's
#              version, nothing on origin/main that this checkout lacks, and
#              the tag vX.Y.Z (X.Y.Z from version.h) is free;
#   2. build   from clean, with the best backends this machine has;
#   3. test    the full suite on that configuration, then the sanitizers;
#   4. tag     push main if it is ahead (fast-forward only), tag, push the tag.
# It never rewrites the tree, never commits, never merges. If the remote has
# moved it stops and says so: pull, rerun.
#
# Superseded at 0.1.63: until then this script took a tarball
# (./deploy.sh cozy-vX.Y.Z.tar.gz), made the tree EXACTLY that snapshot with
# rsync --delete, committed it, and on a rejected push merged with -s ours.
# That was right while the tarball was the complete intended state. Once
# development moved into the repository, the same two commands would have
# replaced main with whatever old snapshot was handed in. See LESSONS, "The
# snapshot that outlived its law".
#
# Tag listing: versions past 1.9 sort wrongly as strings (v1.10 before v1.9).
# One-time fix in a clone:  git config tag.sort version:refname
# (and 'sort -V' for shell work on release files).
set -euo pipefail

die() { echo "deploy: $*" >&2; exit 1; }

RUN_TESTS=1
for arg; do
    case "$arg" in
        --no-test) RUN_TESTS=0 ;;
        -h|--help) sed -n '2,15p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *.tar.gz|*.tgz)
            die "tarballs are no longer deployed (since 0.1.63) — the repository is the source of truth.
        Merge the work to main, pull, and run ./deploy.sh with no file." ;;
        *) die "unknown argument: $arg   (usage: ./deploy.sh [--no-test])" ;;
    esac
done

# 1. Guards — all of them before the build, so a refusal costs seconds.
[[ -e .git && -f version.h ]] || die "run from the repo root (no .git or no version.h here)"

VERSION=$(sed -n 's/.*COZY_VERSION "\([0-9.]*\)".*/\1/p' version.h)
[[ -n "$VERSION" ]] || die "could not read COZY_VERSION from version.h"
TAG="v$VERSION"

BRANCH=$(git symbolic-ref --short -q HEAD || true)
[[ "$BRANCH" == "main" ]] || die "releases are tagged from main; this checkout is on '${BRANCH:-a detached HEAD}'"

if [[ -n "$(git status --porcelain)" ]]; then
    git status --short >&2
    die "the working tree has uncommitted or untracked files — a release is a commit, not a directory.
        Commit them (or remove them) and rerun."
fi

TOP=$(sed -n 's/^## \([0-9][0-9.]*\).*/\1/p' CHANGELOG.md | head -1)
[[ "$TOP" == "$VERSION" ]] || die "version.h says $VERSION but CHANGELOG.md's top entry is ${TOP:-missing} — write the entry first"

git fetch -q --tags origin main || die "cannot reach origin — a release needs the remote"
if ! git merge-base --is-ancestor origin/main HEAD; then
    git log --oneline HEAD..origin/main | sed 's/^/deploy:   missing here: /' >&2
    die "origin/main has commits this checkout lacks.  git pull --ff-only, then rerun."
fi

if git rev-parse -q --verify "refs/tags/$TAG" >/dev/null; then
    die "tag $TAG already exists ($(git rev-parse --short "$TAG^{commit}")) — this version is released; bump version.h for new work"
fi

echo "deploy: releasing $TAG at $(git rev-parse --short HEAD)"

# 2. Build and verify before anything touches the remote.
if [[ $RUN_TESTS == 1 ]]; then
    # Darwin always has Accelerate. On Linux, link-test for OpenBLAS: present ->
    # use it; absent -> fall back to tier0 and SAY SO (a deploy that silently
    # builds the slow configuration is how v0.1.1 went out "all native").
    BACKEND=tier0
    if [ "$(uname -s)" = "Darwin" ]; then
        BACKEND=accelerate
    elif echo 'int main(void){return 0;}' | cc -x c - -lopenblas -o /dev/null 2>/dev/null; then
        BACKEND=openblas
    else
        echo "deploy: NOTE — no OpenBLAS found; building tier0 (hand-rolled kernels)."
        echo "        For LAPACK speed: sudo apt install libopenblas-dev"
    fi
    OPTIM=none
    NLOPT_PROBE_INC=""
    if [ "$(uname -s)" = "Darwin" ]; then
        bp="$(brew --prefix 2>/dev/null || true)"
        [ -n "$bp" ] && NLOPT_PROBE_INC="-I$bp/include"
    fi
    if cc $NLOPT_PROBE_INC -E -xc -include nlopt.h /dev/null >/dev/null 2>&1; then
        OPTIM=nlopt
    else
        echo "deploy: NOTE — no NLopt found; optimization runs the pure tier0 path."
        echo "        For the professional backend: sudo apt install libnlopt-dev  (macOS: brew install nlopt)"
    fi
    echo "deploy: building BACKEND=$BACKEND OPTIM=$OPTIM"
    make clean >/dev/null
    make BACKEND="$BACKEND" OPTIM="$OPTIM" -j"$(nproc 2>/dev/null || sysctl -n hw.ncpu)" >/dev/null
    make BACKEND="$BACKEND" OPTIM="$OPTIM" test
    make test-asan
    # What was tested must be what gets tagged: a suite that rewrites a tracked
    # file, or leaves a new one behind, has tested a tree that is not HEAD.
    if [[ -n "$(git status --porcelain)" ]]; then
        git status --short >&2
        die "the build or the suite changed the tree (above) — what passed is not the commit. Nothing was tagged."
    fi
    echo "deploy: all tests green"
else
    echo "deploy: tests SKIPPED (--no-test)"
fi

# 3. Publish: main first (only ever a fast-forward), then the tag.
if [[ "$(git rev-parse HEAD)" != "$(git rev-parse origin/main)" ]]; then
    git push origin HEAD:main || die "the push of main was rejected — the remote moved while this ran.
        Nothing was tagged.  git pull --ff-only, then rerun."
fi
git tag -a "$TAG" -m "Cozy $VERSION"
if ! git push origin "$TAG"; then
    git tag -d "$TAG" >/dev/null
    die "the push of $TAG was rejected; the local tag was removed. Nothing was released."
fi

echo "deploy: done — $TAG is live at $(git rev-parse --short HEAD)"
