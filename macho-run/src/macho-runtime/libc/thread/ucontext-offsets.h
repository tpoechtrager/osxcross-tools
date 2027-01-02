/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The register area of ucontext.S inside ucontext_t, for ucontext.c and ucontext.S. CONTEXT_STACK_SLOT is the size
   of a stack argument of makecontext in ints. */
#if defined(__x86_64__)
#define CONTEXT_OFFSET 56
#define CONTEXT_SP 48
#define CONTEXT_PC 56
#define CONTEXT_FP 8
#define CONTEXT_FUNCTION 0
#define CONTEXT_LINK 16
#define CONTEXT_ARGS 64
#define CONTEXT_REGISTER_ARGS 6
#define CONTEXT_STACK_SLOT 2
#elif defined(__arm64__)
#ifdef __LP64__
#define CONTEXT_OFFSET 64
#else
#define CONTEXT_OFFSET 32
#endif
#define CONTEXT_SP 96
#define CONTEXT_PC 88
#define CONTEXT_FP 80
#define CONTEXT_FUNCTION 0
#define CONTEXT_LINK 8
#define CONTEXT_ARGS 168
#define CONTEXT_REGISTER_ARGS 8
#define CONTEXT_STACK_SLOT 1
#elif defined(__arm__)
#define CONTEXT_OFFSET 32
#define CONTEXT_SP 32
#define CONTEXT_PC 36
#define CONTEXT_FP 12 /* r7 */
#define CONTEXT_FUNCTION 0
#define CONTEXT_LINK 4
#define CONTEXT_ARGS 104
#define CONTEXT_REGISTER_ARGS 4
#define CONTEXT_STACK_SLOT 1
#elif defined(__i386__)
#define CONTEXT_OFFSET 32
#define CONTEXT_SP 16
#define CONTEXT_PC 20
#define CONTEXT_FP 12
#define CONTEXT_FUNCTION 0
#define CONTEXT_LINK 4
#define CONTEXT_ARGS 32
#define CONTEXT_REGISTER_ARGS 0
#define CONTEXT_STACK_SLOT 1
#endif
