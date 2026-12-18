.method helper args=2 locals=2 stack=2 returns=int
    iload 0
    iload 1
    idiv
    ireturn
.end
.method main args=0 locals=0 stack=2 returns=void
    iconst 10
    iconst 0
    call helper
    print_int
    ret
.end
