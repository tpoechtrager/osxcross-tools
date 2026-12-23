/* The dylib of a64-patch-dl.c, built twice. The instructions of the two add another number and use other registers. */
#include <stdint.h>

uint64_t lib_sites(uint64_t *words);

#if STEP == 1
#define ADD "ldadd x9, x13, [x10]"
#else
#define ADD "ldadd x9, x11, [x10]"
#endif
#define STRING(x) #x
#define NUMBER(x) STRING(x)

/* 500 instructions of LSE, 500 loads of words[1], which has to be 7. Returns the number of other values. */
__asm__(".text\n"
        ".arch_extension lse\n"
        ".arch_extension rcpc\n"
        ".globl _lib_sites\n"
        ".p2align 2\n"
        "_lib_sites:\n"
        "  mov x9, #" NUMBER(STEP) "\n"
        "  mov x10, x0\n"
        "  add x12, x0, #8\n"
        "  mov x0, #0\n"
        "  mov x11, #0\n"
        "  mov x13, #0\n"
        ".rept 500\n"
        "  " ADD "\n"
        "  ldapr x14, [x12]\n"
        "  cmp x14, #7\n"
        "  cinc x0, x0, ne\n"
        ".endr\n"
#if STEP == 1
        "  cmp x11, #0\n"
#else
        "  cmp x13, #0\n"
#endif
        "  cinc x0, x0, ne\n"
        "  ret\n");
