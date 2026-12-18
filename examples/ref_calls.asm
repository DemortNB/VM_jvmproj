; The caller's operand stack keeps the first object alive across recursive calls.
.method main args=0 locals=0 stack=3 returns=void
    new 1
    dup
    iconst 77
    putfield 0
    iconst 5
    call make
    gc
    getfield 0
    print_int
    print_str " "
    getfield 0
    print_int
    print_str "\n"
    ret
.end
.method make args=1 locals=2 stack=3 returns=ref
    iload 0
    ifeq base
    new 0
    astore 1
    iload 0
    iconst 1
    isub
    call make
    gc
    areturn
base:
    gc
    new 1
    dup
    iconst 99
    putfield 0
    areturn
.end
