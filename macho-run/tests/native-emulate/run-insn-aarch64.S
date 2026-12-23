// void run_insn(struct regs*): one instruction with all registers set, see emulate.c. The code is copied to memory that
// can be written, with the instruction at run_insn_slot. x28 and x29 are not available to the instruction.
  .text
  .p2align  2
  .globl    run_insn_begin, run_insn_slot, run_insn_end
run_insn_begin:
  stp       x29, x30, [sp, #-160]!
  stp       x19, x20, [sp, #16]
  stp       x21, x22, [sp, #32]
  stp       x23, x24, [sp, #48]
  stp       x25, x26, [sp, #64]
  stp       x27, x28, [sp, #80]
  stp       d8, d9, [sp, #96]
  stp       d10, d11, [sp, #112]
  stp       d12, d13, [sp, #128]
  stp       d14, d15, [sp, #144]
  mov       x28, x0
  mov       x29, sp
  str       x29, [x28, #768]
  mrs       x29, fpcr
  str       x29, [x28, #800]
  ldr       x29, [x28, #776]
  msr       fpsr, x29
  ldr       x29, [x28, #784]
  msr       fpcr, x29
  ldr       x29, [x28, #792]
  msr       nzcv, x29
  .irp      i, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31
  ldr       q\i, [x28, #(256+16*\i)]
  .endr
  ldr       x29, [x28, #248]
  mov       sp, x29
  .irp      i, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27
  ldr       x\i, [x28, #(8*\i)]
  .endr
  ldr       x30, [x28, #240]
run_insn_slot:
  nop
  .irp      i, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27
  str       x\i, [x28, #(8*\i)]
  .endr
  str       x30, [x28, #240]
  mov       x29, sp
  str       x29, [x28, #248]
  mrs       x29, fpsr
  str       x29, [x28, #776]
  mrs       x29, fpcr
  str       x29, [x28, #784]
  mrs       x29, nzcv
  str       x29, [x28, #792]
  ldr       x29, [x28, #800]
  msr       fpcr, x29
  .irp      i, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31
  str       q\i, [x28, #(256+16*\i)]
  .endr
  ldr       x29, [x28, #768]
  mov       sp, x29
  ldp       d14, d15, [sp, #144]
  ldp       d12, d13, [sp, #128]
  ldp       d10, d11, [sp, #112]
  ldp       d8, d9, [sp, #96]
  ldp       x27, x28, [sp, #80]
  ldp       x25, x26, [sp, #64]
  ldp       x23, x24, [sp, #48]
  ldp       x21, x22, [sp, #32]
  ldp       x19, x20, [sp, #16]
  ldp       x29, x30, [sp], #160
  ret
run_insn_end:
  .section  .note.GNU-stack, "", %progbits
