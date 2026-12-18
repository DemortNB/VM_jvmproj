; Простые числа до N (вложенные циклы, IREM, условия)
.method main args=0 locals=3 stack=4 returns=void
    read_int
    istore 0            ; n
    iconst 2
    istore 1            ; i = 2
outer:
    iload 1
    iload 0
    if_icmpgt finish
    iconst 2
    istore 2            ; d = 2
inner:
    iload 2
    iload 2
    imul
    iload 1
    if_icmpgt isprime   ; d*d > i  => простое
    iload 1
    iload 2
    irem
    ifeq next           ; i % d == 0 => составное
    iinc 2 1
    goto inner
isprime:
    iload 1
    print_int
    iconst ' '
    print_char
next:
    iinc 1 1
    goto outer
finish:
    iconst '\n'
    print_char
    ret
.end
