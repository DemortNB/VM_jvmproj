#!/bin/sh
# usage: run_tests.sh path/to/mjvm path/to/mjasm
VM=${1:-build/mjvm}; ASM=${2:-build/mjasm}
EX="$(dirname "$0")/../examples"
TMP=$(mktemp -d); fail=0
check() { # name expected actual
    if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1: expected [$2] got [$3]"; fail=1; fi
}
asm() { "$ASM" ${ASM_FIXTURE_FLAG:-} -o "$TMP/$(basename "$1" .asm).mjb" "$1" || { echo "FAIL assemble $1"; fail=1; }; }
for f in "$EX"/*.asm "$EX"/errors/*.asm; do asm "$f" 2>/dev/null; done

check hello    "Hello, MJVM!" "$("$VM" "$TMP/hello.mjb")"
check loop_sum "sum(1..100) = 5050" "$("$VM" "$TMP/loop_sum.mjb")"
check fact10   "n = 3628800" "$(echo 10 | "$VM" "$TMP/factorial.mjb")"
check primes   "2 3 5 7 11 13 17 19 23 29 " "$(echo 30 | "$VM" "$TMP/primes.mjb")"

for t in div_zero:3 underflow:2 recursion:3 infinite:3; do
    n=${t%%:*}; want=${t##*:}
    "$VM" --max-steps 100000 "$TMP/$n.mjb" >/dev/null 2>"$TMP/$n.err"; check "err_$n exit" "$want" "$?"
done
"$ASM" ${ASM_FIXTURE_FLAG:-} -o "$TMP/bad.mjb" "$EX/errors/bad_jump.asm" 2>/dev/null
"$VM" "$TMP/bad.mjb" 2>/dev/null; check "verify exit" 2 "$?"
printf 'garbage' > "$TMP/junk.mjb"; "$VM" "$TMP/junk.mjb" 2>/dev/null; check "badmagic exit" 2 "$?"
echo | "$VM" "$TMP/factorial.mjb" >/dev/null 2>&1; check "eof exit" 3 "$?"
rm -rf "$TMP"; exit $fail
