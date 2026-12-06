// Assembled without the prefix header, which is not assembler.
#if defined(__x86_64__)
    .globl _add
_add:
    leal (%rdi,%rsi), %eax
    ret
#elif defined(__arm64__)
    .globl _add
_add:
    add w0, w0, w1
    ret
#endif
