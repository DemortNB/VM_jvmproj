; Ввод n, рекурсивный факториал (вызов методов, аргументы и возврат значения)
.method fact args=1 locals=1 stack=3 returns=int
    iload 0
    ifgt rec            ; if (n > 0) goto rec
    iconst 1
    ireturn
rec:
    iload 0
    iload 0
    iconst 1
    isub
    call fact           ; fact(n-1)
    imul                ; n * fact(n-1)
    ireturn
.end

.method main args=0 locals=1 stack=2 returns=void
    print_str "n = "
    read_int
    istore 0
    iload 0
    call fact
    print_int
    iconst '\n'
    print_char
    ret
.end
