// The accesses to the memory of the program for the emulation, see emulate-aarch64.h. The functions keep sp and x30, so
// access_failed can return for each of them.
  .text
  .p2align  2
  .globl    access_begin
access_begin:

.macro load size, insn, value
  .globl    access_load\size
access_load\size:
  \insn     \value, [x0]
  str       x2, [x1]
  mov       w0, #0
  ret
.endm

.macro store size, insn, value
  .globl    access_store\size
access_store\size:
  \insn     \value, [x0]
  mov       w0, #0
  ret
.endm

// A value that differs is stored again: the instructions need the permission to write in this case too, and the pair of
// ldaxp is one atomic value only if stlxp succeeds.
.macro cas size, suffix, r, extend:vararg
  .globl    access_cas\size
access_cas\size:
  ldr       x3, [x1]
  dmb       ish
1:
  ldaxr\suffix \r\()4, [x0]
  cmp       \r\()4, \r\()3 \extend
  csel      x5, x2, x4, eq
  stlxr\suffix w6, \r\()5, [x0]
  cbnz      w6, 1b
  dmb       ish
  str       x4, [x1]
  cset      w0, ne
  ret
.endm

  load      1, ldarb, w2
  load      2, ldarh, w2
  load      4, ldar, w2
  load      8, ldar, x2

  store     1, stlrb, w1
  store     2, stlrh, w1
  store     4, stlr, w1
  store     8, stlr, x1

  cas       1, b, w, , uxtb
  cas       2, h, w, , uxth
  cas       4, , w
  cas       8, , x

  .globl    access_cas16
access_cas16:
  ldp       x4, x5, [x1]
  dmb       ish
1:
  ldaxp     x6, x7, [x0]
  cmp       x6, x4
  ccmp      x7, x5, #0, eq
  csel      x8, x2, x6, eq
  csel      x9, x3, x7, eq
  stlxp     w10, x8, x9, [x0]
  cbnz      w10, 1b
  dmb       ish
  stp       x6, x7, [x1]
  cset      w0, ne
  ret

  .globl    access_failed
access_failed:
  mov       w0, #2 // ACCESS_FAULT
  ret

  .globl    access_end
access_end:
