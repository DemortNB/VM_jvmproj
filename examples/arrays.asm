.method main args=0 locals=2 stack=3 returns=void
    iconst 3
    newarray
    astore 0
    aload 0
    iconst 1
    iconst 73
    iastore
    iconst 1
    anewarray
    astore 1
    aload 1
    iconst 0
    aload 0
    aastore
    aconst_null
    astore 0
    gc
    aload 1
    iconst 0
    aaload
    dup
    arraylength
    print_int
    print_str " "
    iconst 1
    iaload
    print_int
    print_str "\n"
    ret
.end
