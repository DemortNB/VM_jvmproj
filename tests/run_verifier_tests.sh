#!/bin/sh
set -eu
VM=$1; ASM=$2
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT HUP INT TERM
N=0
# Assembly intentionally does not verify in revision 1. Revision 2 uses
# --unchecked only to construct negative test fixtures.
build() { "$ASM" ${ASM_FIXTURE_FLAG:-} -o "$TMP/t.mjb" "$TMP/t.asm"; }
bad() {
    printf '%s\n' "$2" > "$TMP/t.asm"; build
    rc=0; "$VM" --verify-only "$TMP/t.mjb" > "$TMP/out" 2>"$TMP/err" || rc=$?
    if [ "$rc" != 2 ] || ! grep -F "$3" "$TMP/err" >/dev/null; then
        echo "FAIL $1: exit=$rc"; cat "$TMP/err"; exit 1
    fi
    N=$((N+1)); echo "ok $1"
}
good() {
    printf '%s\n' "$2" > "$TMP/t.asm"; build
    [ "$("$VM" --verify-only "$TMP/t.mjb")" = OK ]
    [ "$("$VM" "$TMP/t.mjb")" = "$3" ]
    N=$((N+1)); echo "ok $1"
}
bad underflow '.method main stack=0
pop
ret
.end' 'underflow'
bad overflow '.method main stack=1
iconst 1
dup
ret
.end' 'max_stack'
bad join-height '.method main stack=2
read_int
ifeq join
iconst 1
join: ret
.end' 'stack heights'
bad join-type '.method main stack=2
read_int
ifeq other
iconst 1
goto join
other: aconst_null
join: pop
ret
.end' 'stack types'
bad arithmetic '.method main stack=2
aconst_null
iconst 10
iadd
ret
.end' 'type mismatch'
bad local '.method main locals=1 stack=1
aconst_null
astore 0
iload 0
ret
.end' 'type mismatch'
bad local-join '.method main locals=1 stack=1
read_int
ifeq join
aconst_null
astore 0
join: iload 0
ret
.end' 'type mismatch'
bad call-underflow '.method main stack=1
call f
ret
.end
.method f args=1 locals=1
ret
.end' 'underflow'
bad call-type '.method main stack=1
iconst 9
call f
ret
.end
.method f args=1 locals=1 stack=1
aload 0
pop
ret
.end' 'type mismatch'
bad call-second-site '.method main stack=1
aconst_null
call f
iconst 1
call f
ret
.end
.method f args=1 locals=1 stack=1
aload 0
pop
ret
.end' 'type mismatch'
bad recursive-arg '.method main stack=1
iconst 1
call f
ret
.end
.method f args=1 locals=1 stack=1
iload 0
pop
aconst_null
call f
ret
.end' 'type mismatch'
bad return-type '.method main stack=1 returns=int
aconst_null
ireturn
.end' 'type mismatch'
bad return-underflow '.method main returns=int
ireturn
.end' 'underflow'
bad return-call '.method main stack=1
call f
print_int
ret
.end
.method f returns=ref stack=1
aconst_null
areturn
.end' 'type mismatch'
bad invalid-array '.method main stack=2
new 1
iconst 0
iaload
ret
.end' 'type mismatch'
bad growing-loop '.method main stack=4
loop: iconst 1
goto loop
.end' 'stack heights'
bad unreachable-method '.method main
ret
.end
.method unused
pop
ret
.end' 'underflow'
good stable-loop '.method main locals=1 stack=2
iconst 3
istore 0
loop: iinc 0 -1
iload 0
ifne loop
iconst 42
print_int
ret
.end' 42
good return-ref '.method main stack=1
call f
getfield 0
print_int
ret
.end
.method f returns=ref stack=3
new 1
dup
iconst 42
putfield 0
areturn
.end' 42
good dynamic-local-reuse '.method main locals=1 stack=1
aconst_null
astore 0
iconst 42
istore 0
iload 0
print_int
ret
.end' 42
good unreachable-instruction '.method main stack=1
goto done
pop
done: iconst 42
print_int
ret
.end' 42
echo "$N CFG verifier cases passed"
