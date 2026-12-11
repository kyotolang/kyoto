        .text
        .globl kyoto_start
        .seh_proc kyoto_start
kyoto_start:
        subq $40, %rsp
        .seh_stackalloc 40
        .seh_endprologue
        callq main
        movl %eax, %ecx
        callq *__imp_ExitProcess(%rip)
        int3
        .seh_endproc

main:
        movl $42, %eax
        retq
