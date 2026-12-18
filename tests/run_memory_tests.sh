#!/bin/sh
set -eu
VM=$1; ASM=$2
EX="$(dirname "$0")/../examples"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT HUP INT TERM
passed=0
check() {
    if [ "$2" != "$3" ]; then printf 'FAIL %s: expected [%s] got [%s]\n' "$1" "$2" "$3" >&2; exit 1; fi
    passed=$((passed + 1)); printf 'ok %s\n' "$1"
}
contains() {
    if ! grep -F -- "$2" "$3" >/dev/null; then echo "FAIL $1: missing $2" >&2; cat "$3" >&2; exit 1; fi
    passed=$((passed + 1)); printf 'ok %s\n' "$1"
}
assemble() { "$ASM" ${ASM_FIXTURE_FLAG:-} -o "$TMP/test.mjb" "$1"; }
run_error() {
    expected=$1; shift
    rc=0; "$VM" "$@" "$TMP/test.mjb" >"$TMP/out" 2>"$TMP/err" || rc=$?
    check "$expected exit" 3 "$rc"
    contains "$expected kind" "[$expected]" "$TMP/err"
    contains "$expected context" "in method 'main'" "$TMP/err"
}
run_verify_error() {
    rc=0; "$VM" "$TMP/test.mjb" >"$TMP/out" 2>"$TMP/err" || rc=$?
    check 'static type error exit' 2 "$rc"
    contains 'static type diagnostic' '[VerifyError]' "$TMP/err"
    contains 'static type mismatch' 'type mismatch' "$TMP/err"
}
program() { printf '.method main args=0 locals=2 stack=5 returns=void\n%s\nret\n.end\n' "$1" >"$TMP/test.asm"; assemble "$TMP/test.asm"; }
assemble "$EX/heap_gc.asm"
check 'graph and automatic GC' 42 "$("$VM" --heap-slots 12 --gc-log "$TMP/test.mjb" 2>"$TMP/log")"
contains 'automatic collection' 'reason=allocation] slots=12->9/12 objects=3->2 reclaimed=3 moved=2' "$TMP/log"
contains 'unreachable cycle reclaimed' 'slots=9->0/12 objects=2->0 reclaimed=9 moved=0' "$TMP/log"
"$VM" -d "$TMP/test.mjb" >"$TMP/disasm"
contains 'disasm version' 'MJVM version 2' "$TMP/disasm"
contains 'disasm operand' 'putfield 1' "$TMP/disasm"
contains 'disasm new' 'new 2' "$TMP/disasm"
"$VM" -t --heap-slots 12 "$TMP/test.mjb" >"$TMP/out" 2>"$TMP/trace"
check 'trace stdout' 42 "$(cat "$TMP/out")"
contains 'trace step/depth' 'step=1 depth=1 main@0' "$TMP/trace"
contains 'trace reference tags' 'ref#1' "$TMP/trace"
contains 'trace locals' 'locals=[' "$TMP/trace"
contains 'trace heap' 'heap=' "$TMP/trace"
assemble "$EX/arrays.asm"
check 'array roots and contents' '3 73' "$("$VM" --heap-slots 10 "$TMP/test.mjb")"
assemble "$EX/ref_calls.asm"
check 'recursive calls and reference return' '99 77' "$("$VM" --heap-slots 23 --gc-log "$TMP/test.mjb" 2>"$TMP/log")"
contains 'all frames retained' 'objects=6->6' "$TMP/log"
"$VM" -d "$TMP/test.mjb" >"$TMP/disasm"
contains 'disasm reference return' 'returns=ref' "$TMP/disasm"
contains 'disasm areturn' 'areturn' "$TMP/disasm"
# Reference in argument, same handle copied into two fields, equality after GC.
program 'new 2
astore 0
new 0
astore 1
aload 0
aload 1
putfield 0
aload 0
aload 1
putfield 1
aconst_null
astore 1
gc
aload 0
getfield 0
aload 0
getfield 1
if_acmpne bad
aload 0
getfield 0
ifnull bad
iconst 1
print_int
goto done
bad: iconst 0
print_int
done: nop'
check 'shared reference identity' 1 "$("$VM" --heap-slots 8 --gc-log "$TMP/test.mjb" 2>"$TMP/log")"
contains 'shared object copied once' 'objects=2->2 reclaimed=0 moved=2' "$TMP/log"
# Integer equal to handle 1 must not preserve the object; stale popped slots ignored.
program 'new 0
pop
iconst 1
istore 0
gc
new 0
pop
gc'
"$VM" --heap-slots 3 --gc-log "$TMP/test.mjb" 2>"$TMP/log"
contains 'precise roots ignore integers and popped slots' 'slots=3->0/3 objects=1->0' "$TMP/log"
# A returned frame must not remain a root. Argument becomes first local without copy.
cat >"$TMP/test.asm" <<'ASMEOF'
.method main args=0 locals=0 stack=1 returns=void
    new 0
    call consume
    gc
    ret
.end
.method consume args=1 locals=1 stack=1 returns=void
    gc
    aload 0
    ifnonnull done
    aconst_null
    getfield 0
    pop
done: ret
.end
ASMEOF
assemble "$TMP/test.asm"
"$VM" --heap-slots 3 --gc-log "$TMP/test.mjb" 2>"$TMP/log"
contains 'argument root in callee' 'slots=3->3/3 objects=1->1' "$TMP/log"
contains 'popped frame not root' 'slots=3->0/3 objects=1->0' "$TMP/log"
# Nulls, wrong tags, wrong heap kind, negative size, out of range.
program 'aconst_null
getfield 0'; run_error NullReference
program 'new 0
iconst 1
iadd'; run_verify_error
program 'iconst 1
astore 0'; run_verify_error
program 'new 0
arraylength'; run_verify_error
program 'iconst 1
anewarray
iconst 0
iconst 42
aastore'; run_verify_error
program 'iconst 1
newarray
iconst 1
iaload'; run_error BoundsError
program 'iconst -1
newarray'; run_error BoundsError
program 'new 0
getfield 0'; run_error BoundsError
program 'new 4'; run_error OutOfMemory --heap-slots 6
program 'new 0
new 0'; run_error OutOfMemory --heap-slots 3 --gc-log
contains 'OOM after GC retry' 'reason=allocation] slots=3->3/3' "$TMP/err"
# Untyped fields may produce a runtime type error despite static verification.
program 'new 1
getfield 0
iconst 1
iadd'; run_error TypeError
# Repeated handle reuse, collections and allocation at exact capacity.
program 'iconst 1000
istore 0
loop: new 0
pop
iinc 0 -1
iload 0
ifne loop
gc'
"$VM" --heap-slots 3 --gc-log "$TMP/test.mjb" 2>"$TMP/log"
contains '1000 collections with a 3-slot heap' '[gc #1000 reason=explicit] slots=3->0/3' "$TMP/log"
program 'iconst 0
newarray
arraylength
print_int'
check 'zero length array' 0 "$("$VM" --heap-slots 3 "$TMP/test.mjb")"
program 'new 0'; run_error OutOfMemory --heap-slots 0
program 'iconst 1
newarray
iconst 0
aaload'; run_verify_error
program 'aconst_null
iload 0
istore 0
istore 1'; run_verify_error
# Force frame vector growth beyond its initial reserve (64).
cat >"$TMP/test.asm" <<'ASMEOF'
.method main stack=2
    new 0
    iconst 100
    call recurse
    gc
    pop
    ret
.end
.method recurse args=1 locals=1 stack=2
    iload 0
    ifeq base
    iload 0
    iconst 1
    isub
    call recurse
base: gc
    ret
.end
ASMEOF
assemble "$TMP/test.asm"
"$VM" --heap-slots 3 --gc-log "$TMP/test.mjb" 2>"$TMP/log"
contains 'deep frames preserve caller root' '[gc #102 reason=explicit] slots=3->3/3' "$TMP/log"
# New unsigned operand validation.
printf '.method main stack=1\nnew -1\nret\n.end\n' >"$TMP/test.asm"
rc=0; "$ASM" ${ASM_FIXTURE_FLAG:-} -o "$TMP/test.mjb" "$TMP/test.asm" 2>"$TMP/err" || rc=$?
check 'assembler invalid unsigned operand' 1 "$rc"
contains 'assembler operand diagnostic' 'operand must be 0..65535' "$TMP/err"
# Structural return-type mismatch must be caught before execution.
printf '.method main stack=1 returns=void\naconst_null\nareturn\n.end\n' >"$TMP/test.asm"
assemble "$TMP/test.asm"
rc=0; "$VM" "$TMP/test.mjb" 2>"$TMP/err" || rc=$?
check 'wrong return declaration rejected' 2 "$rc"
contains 'return verifier' 'ARETURN requires returns=ref' "$TMP/err"
# v1 header with identical legacy instruction layout; reject v2-only op in v1.
assemble "$EX/hello.asm"
printf '\001\000' | dd of="$TMP/test.mjb" bs=1 seek=4 conv=notrunc 2>/dev/null
check 'legacy v1 file' 'Hello, MJVM!' "$("$VM" "$TMP/test.mjb")"
assemble "$EX/heap_gc.asm"
printf '\001\000' | dd of="$TMP/test.mjb" bs=1 seek=4 conv=notrunc 2>/dev/null
rc=0; "$VM" "$TMP/test.mjb" 2>"$TMP/err" || rc=$?
check 'v2 opcode in v1 rejected' 2 "$rc"
contains 'v1 opcode diagnostic' 'unknown opcode' "$TMP/err"
# Physical movement through the real bytecode pipeline, including compaction.
assemble "$EX/gc_relocation.asm"
check 'relocation demo result' 42 "$("$VM" --heap-slots 15 --gc-moves "$TMP/test.mjb" 2>"$TMP/log")"
contains 'root shifts across dead prefix' '[gc-move #1] ref#2 from=0:3 to=1:0 slots=5' "$TMP/log"
contains 'child shifts across dead gap' '[gc-move #1] ref#4 from=0:11 to=1:5 slots=4' "$TMP/log"
contains 'real compaction statistics' 'moved=2 space=0->1 offset_changed=2' "$TMP/log"
contains 'same offset still changes physical space' '[gc-move #2] ref#2 from=1:0 to=0:0 slots=5' "$TMP/log"
contains 'cycle reclaimed after move' 'slots=9->0/15 objects=2->0' "$TMP/log"
check 'exactly four live relocation events' 4 "$(grep -c '^\[gc-move ' "$TMP/log")"
check 'default stdout unchanged' 42 "$("$VM" --heap-slots 15 "$TMP/test.mjb" 2>"$TMP/log")"
check 'default stderr silent' '' "$(cat "$TMP/log")"
"$VM" --heap-slots 15 --gc-log "$TMP/test.mjb" >"$TMP/out" 2>"$TMP/log"
check 'summary-only log has no move events' 0 "$(grep -c '^\[gc-move ' "$TMP/log" || true)"
printf '%s memory/tool checks passed\n' "$passed"
