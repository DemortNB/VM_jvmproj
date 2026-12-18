; --heap-slots 15 --gc-moves: dead blocks before and between live blocks.
.method main args=0 locals=1 stack=3 returns=void
    new 0
    pop                 ; dead block at 0:0, 3 slots
    new 2
    astore 0            ; root at 0:3, 5 slots
    new 0
    pop                 ; dead block at 0:8, 3 slots
    aload 0
    new 1               ; child at 0:11, 4 slots
    putfield 0
    aload 0
    aload 0
    putfield 1          ; self-cycle
    aload 0
    getfield 0
    iconst 41
    putfield 0
    gc                  ; root -> 1:0, child -> 1:5
    aload 0
    getfield 0
    dup
    getfield 0
    iconst 1
    iadd
    putfield 0          ; write to the new physical location
    gc                  ; move back to space 0, same offsets
    aload 0
    getfield 0
    getfield 0
    print_int
    print_str "\n"
    aconst_null
    astore 0
    gc                  ; collect even the self-cycle
    ret
.end
