; Run with --heap-slots 12 --gc-log. Root + child = 9 slots.
.method main args=0 locals=1 stack=3 returns=void
    new 2
    astore 0
    aload 0
    new 1
    putfield 0           ; root[0] -> child
    aload 0
    getfield 0
    iconst 42
    putfield 0           ; child[0] = 42
    aload 0
    aload 0
    putfield 1           ; root[1] -> root (cycle)
    new 0
    pop                  ; garbage, heap full
    new 0                ; automatic GC reclaims 3 slots
    pop
    gc                   ; explicit GC for demonstration
    aload 0
    getfield 0
    getfield 0
    print_int
    print_str "\n"
    aconst_null
    astore 0             ; lose the last root, even the cycle is garbage
    gc
    ret
.end
