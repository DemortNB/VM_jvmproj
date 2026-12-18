#!/bin/sh
set -eu
VM=$1; ASM=$2
EX="$(dirname "$0")/../examples"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT HUP INT TERM
N=0
pass() { N=$((N+1)); echo "ok $1"; }
bad() {
    printf '%s\n' "$2" > "$T/bad.asm"
    printf 'unchanged' > "$T/out.mjb"
    rc=0; "$ASM" -o "$T/out.mjb" "$T/bad.asm" >"$T/out" 2>"$T/err" || rc=$?
    if [ "$rc" != 1 ] || ! grep -F "$3" "$T/err" >/dev/null || [ "$(cat "$T/out.mjb")" != unchanged ]; then
        echo "FAIL $1: exit=$rc"; cat "$T/err"; exit 1
    fi
    pass "$1"
}
roundtrip() {
    "$ASM" -o "$T/first.mjb" "$1"
    "$VM" --emit-asm "$T/first.mjb" > "$T/source.asm"
    "$ASM" -o "$T/second.mjb" "$T/source.asm"
    cmp "$T/first.mjb" "$T/second.mjb"
    pass "byte-identical roundtrip $(basename "$1")"
}
bad 'verification before write, source line' '.method main stack=0
pop
ret
.end' 'bad.asm:2: error: method'
bad 'invalid jump' '.method main
goto +1
.end' 'not an instruction start'
bad 'known wrong type' '.method main stack=2
aconst_null
iconst 1
iadd
ret
.end' 'type mismatch'
bad 'duplicate attribute' '.method main stack=1 stack=2
ret
.end' 'duplicate attribute'
bad 'duplicate entry' '.entry main
.entry main
.method main
ret
.end' 'duplicate .entry'
bad 'local count' '.method main args=2 locals=1
ret
.end' 'locals must be'
bad 'constant index type' '.const str "a"
.method main stack=1
ldc #0
ret
.end' 'wrong type'
bad 'version 1 ref result' '.version 1
.method main
ret
.end
.method f returns=ref
halt
.end' 'version 1 cannot return reference'
for f in "$EX"/*.asm; do roundtrip "$f"; done
cat > "$T/literals.asm" <<'ASM'
.version 2
.const int 123
.const int 123
.const str "unused"
.const str "a\r\0\n\t\"\\\x01\xFF"
.entry start
.method unused stack=0
ret
.end
.method start stack=2
ldc 4294967295
iconst 4294967295
if_icmpeq eq
iconst 0
print_int
ret
eq: print_str #3
ret
.end
ASM
roundtrip "$T/literals.asm"
"$VM" "$T/second.mjb" > "$T/raw"
printf 'a\r\000\n\t"\\\001\377' > "$T/expected"
cmp "$T/raw" "$T/expected"
pass 'binary string escapes'
"$VM" -d "$T/second.mjb" > "$T/listing"
grep -F '\r\0\n\t' "$T/listing" >/dev/null
pass 'diagnostic escape'
cat > "$T/legacy.asm" <<'ASM'
.version 1
.method main stack=1
iconst -2147483648
print_int
ret
.end
ASM
roundtrip "$T/legacy.asm"
[ "$("$VM" "$T/second.mjb")" = -2147483648 ]
pass 'legacy output'
# Negative fixture flag does not disable VM validation.
printf '.method main stack=0\npop\nret\n.end\n' > "$T/bad.asm"
"$ASM" --unchecked -o "$T/bad.mjb" "$T/bad.asm"
rc=0; "$VM" "$T/bad.mjb" >/dev/null 2>"$T/err" || rc=$?
[ "$rc" = 2 ]
pass 'unchecked never bypasses loader'
echo "$N assembler/disassembler cases passed"
