/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// objc_msgSend and its variants for arm64 and arm64_32. Each one saves the argument registers (x0-x8, q0-q7),
// asks _mrun_objc_lookup (objc-runtime.c) for the method, restores the registers and jumps to it.
// _mrun_objc_lookup gets the address of the saved receiver, which a forwarding target replaces (on arm64_32 the
// receiver is the low half of the saved x0).
//
// Frame: q0-q7 at sp+0..112, x0-x8 at sp+128..192.

.macro SAVE
  stp x29, x30, [sp, #-16]!
  mov x29, sp
  sub sp, sp, #208
  stp q0, q1, [sp, #0]
  stp q2, q3, [sp, #32]
  stp q4, q5, [sp, #64]
  stp q6, q7, [sp, #96]
  stp x0, x1, [sp, #128]
  stp x2, x3, [sp, #144]
  stp x4, x5, [sp, #160]
  stp x6, x7, [sp, #176]
  str x8, [sp, #192]
.endm

// Jumps to and loads of signed pointers (arm64e). The IMP comes from C and is signed as a function pointer.
.macro JUMP_FUNCTION reg
#ifdef __arm64e__
  braaz \reg
#else
  br \reg
#endif
.endm

// Restores the registers and jumps to the IMP in x0.
.macro RESTORE_JUMP
  mov x17, x0
  ldp q0, q1, [sp, #0]
  ldp q2, q3, [sp, #32]
  ldp q4, q5, [sp, #64]
  ldp q6, q7, [sp, #96]
  ldp x0, x1, [sp, #128]
  ldp x2, x3, [sp, #144]
  ldp x4, x5, [sp, #160]
  ldp x6, x7, [sp, #176]
  ldr x8, [sp, #192]
  mov sp, x29
  ldp x29, x30, [sp], #16
  JUMP_FUNCTION x17
.endm

  .text

  .globl _objc_msgSend
  .p2align 2
_objc_msgSend:
#ifdef __LP64__
  cbz x0, Lnil
#else
  cbz w0, Lnil
#endif
  SAVE
  add x0, sp, #128
  mov x2, #0
  bl __mrun_objc_lookup
  RESTORE_JUMP
Lnil:
  mov x0, #0
  mov x1, #0
  movi d0, #0
  movi d1, #0
  movi d2, #0
  movi d3, #0
  ret

// x0 points to struct objc_super { id receiver; Class class; }. objc_msgSendSuper starts the search in class,
// objc_msgSendSuper2 (what Clang calls) in the superclass of class.
  .globl _objc_msgSendSuper
  .p2align 2
_objc_msgSendSuper:
#ifdef __LP64__
  ldp x0, x16, [x0]
#else
  ldp w0, w16, [x0]
#endif
  b Lsuper

  .globl _objc_msgSendSuper2
  .p2align 2
_objc_msgSendSuper2:
#ifdef __LP64__
  ldp x0, x16, [x0]
#ifdef __arm64e__
  add x17, x16, #8 // the superclass: __ptrauth_objc_super_pointer
  ldr x16, [x17]
  movk x17, #0xb5ab, lsl #48
  autda x16, x17
#else
  ldr x16, [x16, #8]
#endif
#else
  ldp w0, w16, [x0]
  ldr w16, [x16, #4]
#endif
Lsuper:
  SAVE
  add x0, sp, #128
  mov x2, x16
  bl __mrun_objc_lookup
  RESTORE_JUMP

// method_invoke(receiver, method, args...) calls the method's IMP with its selector in place of the method. A
// struct result in memory has its address in x8, so there is no separate _stret.
  .globl _method_invoke
  .p2align 2
_method_invoke:
#ifdef __arm64e__
  add x17, x1, #16 // the IMP: __ptrauth_objc_method_list_imp
  ldr x16, [x17]
  ldr x1, [x1]
  braa x16, x17
#elif defined(__LP64__)
  ldr x17, [x1, #16]
  ldr x1, [x1]
#else // arm64_32: a method is three 32-bit pointers
  ldr w17, [x1, #8]
  ldr w1, [x1]
#endif
  br x17

  .globl __objc_msgForward
  .p2align 2
__objc_msgForward:
  b _objc_msgSend

// ARC entry points of newer Clang for arm64 that take the object in xN instead of x0. They are objc_retain(xN) and
// objc_release(xN), as in the fallback path of objc4's retain-release-helpers-arm64.s.
.macro RETAIN_XN n
  .globl _objc_retain_x\n
  .p2align 2
_objc_retain_x\n:
  mov x0, x\n
  b _objc_retain
.endm

.macro RELEASE_XN n
  .globl _objc_release_x\n
  .p2align 2
_objc_release_x\n:
  mov x0, x\n
  b _objc_release
.endm

#ifdef __LP64__
  RETAIN_XN 1
  RETAIN_XN 2
  RETAIN_XN 3
  RETAIN_XN 4
  RETAIN_XN 5
  RETAIN_XN 6
  RETAIN_XN 7
  RETAIN_XN 8
  RETAIN_XN 9
  RETAIN_XN 10
  RETAIN_XN 11
  RETAIN_XN 12
  RETAIN_XN 13
  RETAIN_XN 14
  RETAIN_XN 15
  RETAIN_XN 19
  RETAIN_XN 20
  RETAIN_XN 21
  RETAIN_XN 22
  RETAIN_XN 23
  RETAIN_XN 24
  RETAIN_XN 25
  RETAIN_XN 26
  RETAIN_XN 27
  RETAIN_XN 28
  RELEASE_XN 1
  RELEASE_XN 2
  RELEASE_XN 3
  RELEASE_XN 4
  RELEASE_XN 5
  RELEASE_XN 6
  RELEASE_XN 7
  RELEASE_XN 8
  RELEASE_XN 9
  RELEASE_XN 10
  RELEASE_XN 11
  RELEASE_XN 12
  RELEASE_XN 13
  RELEASE_XN 14
  RELEASE_XN 15
  RELEASE_XN 19
  RELEASE_XN 20
  RELEASE_XN 21
  RELEASE_XN 22
  RELEASE_XN 23
  RELEASE_XN 24
  RELEASE_XN 25
  RELEASE_XN 26
  RELEASE_XN 27
  RELEASE_XN 28
#endif

// imp_implementationWithBlock (objc-runtime.c): trampoline i is called as a method (self, _cmd, args...) and calls
// the block in _mrun_objc_block_table[i] as block(self, args...): _cmd is replaced by self, self by the block.
// Each trampoline is 32 bytes long. On arm64_32 pointers and the invoke field (offset 12) are 32 bits wide.
  .globl __mrun_objc_block_trampolines
  .p2align 5
__mrun_objc_block_trampolines:
  .set ti, 0
  .rept 512
  mov x1, x0
  adrp x16, __mrun_objc_block_table@PAGE
  add x16, x16, __mrun_objc_block_table@PAGEOFF
#ifdef __LP64__
  ldr x0, [x16, #8*ti]
#ifdef __arm64e__
  add x17, x0, #16
  ldr x16, [x17]
  braa x16, x17
#else
  ldr x16, [x0, #16]
  br x16
#endif
#else
  ldr w0, [x16, #4*ti]
  ldr w16, [x0, #12]
  br x16
#endif
  .p2align 5
  .set ti, ti+1
  .endr
