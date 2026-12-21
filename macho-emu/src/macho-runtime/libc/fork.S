// fork for 64-bit programs (see "vfork_child" in process.c): emu_fork_try asks the loader. When it answers -1000, the
// callee-saved registers, the stack pointer and the return address are saved, and fork returns 0 in the child.
// emu_fork_resume(pid) continues the parent there with pid as the result of fork.
#if defined(__x86_64__)
  .text
  .p2align  4
  .globl    _fork
_fork:
  subq      $8, %rsp
  callq     _emu_fork_try
  addq      $8, %rsp
  cmpq      $-1000, %rax
  jne       1f
  leaq      _emu_fork_ctx(%rip), %rdi
  movq      (%rsp), %rax
  movq      %rax, 0(%rdi)
  leaq      8(%rsp), %rax
  movq      %rax, 8(%rdi)
  movq      %rbx, 16(%rdi)
  movq      %rbp, 24(%rdi)
  movq      %r12, 32(%rdi)
  movq      %r13, 40(%rdi)
  movq      %r14, 48(%rdi)
  movq      %r15, 56(%rdi)
  subq      $8, %rsp
  callq     _emu_fork_begin
  addq      $8, %rsp
  xorl      %eax, %eax
1:
  retq

  .p2align  4
  .globl    _emu_fork_resume
_emu_fork_resume:
  leaq      _emu_fork_ctx(%rip), %rsi
  movq      %rdi, %rax
  movq      16(%rsi), %rbx
  movq      24(%rsi), %rbp
  movq      32(%rsi), %r12
  movq      40(%rsi), %r13
  movq      48(%rsi), %r14
  movq      56(%rsi), %r15
  movq      8(%rsi), %rsp
  jmpq      *0(%rsi)

  .data
  .p2align  4
_emu_fork_ctx:
  .space    64
#elif defined(__arm64__) && defined(__LP64__)
  .text
  .p2align  2
  .globl    _fork
_fork:
  stp       x29, x30, [sp, #-16]!
  bl        _emu_fork_try
  ldp       x29, x30, [sp], #16
  mov       x1, #-1000
  cmp       x0, x1
  b.ne      1f
  adrp      x1, _emu_fork_ctx@PAGE
  add       x1, x1, _emu_fork_ctx@PAGEOFF
  stp       x19, x20, [x1, #0]
  stp       x21, x22, [x1, #16]
  stp       x23, x24, [x1, #32]
  stp       x25, x26, [x1, #48]
  stp       x27, x28, [x1, #64]
  stp       x29, x30, [x1, #80]
  mov       x2, sp
  str       x2, [x1, #96]
  stp       d8, d9, [x1, #104]
  stp       d10, d11, [x1, #120]
  stp       d12, d13, [x1, #136]
  stp       d14, d15, [x1, #152]
  stp       x29, x30, [sp, #-16]!
  bl        _emu_fork_begin
  ldp       x29, x30, [sp], #16
  mov       x0, #0
1:
  ret

  .p2align  2
  .globl    _emu_fork_resume
_emu_fork_resume:
  adrp      x1, _emu_fork_ctx@PAGE
  add       x1, x1, _emu_fork_ctx@PAGEOFF
  ldp       x19, x20, [x1, #0]
  ldp       x21, x22, [x1, #16]
  ldp       x23, x24, [x1, #32]
  ldp       x25, x26, [x1, #48]
  ldp       x27, x28, [x1, #64]
  ldp       x29, x30, [x1, #80]
  ldr       x2, [x1, #96]
  mov       sp, x2
  ldp       d8, d9, [x1, #104]
  ldp       d10, d11, [x1, #120]
  ldp       d12, d13, [x1, #136]
  ldp       d14, d15, [x1, #152]
  ret

  .data
  .p2align  4
_emu_fork_ctx:
  .space    168
#endif
