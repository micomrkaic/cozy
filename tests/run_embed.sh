#!/usr/bin/env bash
# The embedding library (cozy.h / embed.c): build libcozy.a, then compile and
# run the API test and the manual's example against it. The verdict is the
# exit code.
set -e
cd "$(dirname "$0")/.."
: "${CC:=cc}"
: "${STD:=c2x}"
make -s lib BACKEND="${BACKEND:-tier0}" OPTIM="${OPTIM:-none}" >/dev/null
EXTRA="${EMBED_LIBS:-}"
$CC -std=$STD -O1 -I. tests/embed_test.c build/libcozy.a -lm $EXTRA -o build/embed_test
./build/embed_test
# compile/call/sandbox API (tests/embed/), with and without the sanitizers
for t in test_api test_sandbox_noload test_sandbox_reach; do
    $CC -std=$STD -O1 -I. tests/embed/$t.c build/libcozy.a -lm $EXTRA -o build/embed_$t
    ./build/embed_$t
done
if [ -z "${EMBED_NO_ASAN:-}" ]; then
    make -s lib-asan BACKEND="${BACKEND:-tier0}" OPTIM="${OPTIM:-none}" >/dev/null
    for t in test_api test_sandbox_noload test_sandbox_reach; do
        $CC -std=$STD -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -I. tests/embed/$t.c build/libcozy-asan.a -lm $EXTRA -o build/embed_${t}_asan
        ./build/embed_${t}_asan >/dev/null
    done
    echo "embed: compile/call/sandbox tests pass under ASan and UBSan"
fi
$CC -std=c11 -O1 -I. doc/embed_example.c build/libcozy.a -lm $EXTRA -o build/embed_example
out=$(./build/embed_example)
echo "$out" | grep -q "inflation's response to a policy shock: -0.287729" || { echo "embed FAIL: the manual's example printed:"; echo "$out"; exit 1; }
echo "$out" | grep -q 'the model is "indeterminate"' || { echo "embed FAIL: the manual's example printed:"; echo "$out"; exit 1; }
echo "embed: the manual's example builds against build/libcozy.a and prints the closed form"
