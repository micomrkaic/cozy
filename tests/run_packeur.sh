#!/bin/sh
# packeur harness: five key scenarios through the real binary, headless.
# NOTE: octal \033 in printf — dash does not understand \x1b.
set -e
BIN="${1:-./cozy}"
fail() { echo "packeur harness: FAIL ($1)"; exit 1; }

# 1. EOF cancels
out=$(printf 'packeur\n' | "$BIN" 2>&1)
echo "$out" | grep -q "packeur: cancelled" || fail "EOF-cancel"

# 2. Enter with no toggles: applies, changes nothing
out=$(printf 'packeur\n\n' | "$BIN" 2>&1)
echo "$out" | grep -q "packeur: loaded 0; cleared 0" || fail "enter-no-changes"

# 3. space toggles the first package, Enter loads it
out=$(printf 'packeur\n \nwho\n' | "$BIN" 2>&1)
echo "$out" | grep -q "packeur: loaded 1; cleared 0" || fail "toggle-load"

# 4. q cancels even after a toggle
out=$(printf 'packeur\n q\n' | "$BIN" 2>&1)
echo "$out" | grep -q "packeur: cancelled" || fail "q-cancel"

# 5. Installed: the binary in bin/, the packages in ../share/cozy/packages
# from it, nothing in the working directory. A loaded package's box is
# ticked, so toggling it unloads it. (Until 0.2.13 the box was looked up by
# the label a package has in a build tree, "packages/dist.cz"; installed,
# its label is "../share/cozy/packages/dist.cz", the box was empty, and the
# toggle loaded the package a second time.) dist is the fourth row: jjj.
T=$(mktemp -d)
mkdir -p "$T/bin" "$T/share/cozy" "$T/work"
cp "$BIN" "$T/bin/cozy"
cp -r packages "$T/share/cozy/"
out=$(cd "$T/work" && printf 'load("dist")\npackeur\njjj \n' | "$T/bin/cozy" 2>&1) || true
rm -rf "$T"
echo "$out" | grep -q "packeur: loaded 0; cleared 1" || fail "installed-unload"

echo "packeur harness: 5 scenarios OK"
