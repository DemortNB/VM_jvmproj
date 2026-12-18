; Сумма 1..100 циклом: переменные, сравнение, переход назад
.method main args=0 locals=2 stack=4 returns=void
    iconst 0
    istore 0            ; sum = 0
    iconst 1
    istore 1            ; i = 1
loop:
    iload 1
    iconst 100
    if_icmpgt done      ; if (i > 100) goto done
    iload 0
    iload 1
    iadd
    istore 0            ; sum += i
    iinc 1 1            ; i++
    goto loop
done:
    print_str "sum(1..100) = "
    iload 0
    print_int
    iconst '\n'
    print_char
    ret
.end
