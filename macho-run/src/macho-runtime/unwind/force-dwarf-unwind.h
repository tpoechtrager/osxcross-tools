/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// Included before every file for arm64 by build.sh with a Clang before 23. The assembler leaves out the DWARF unwind
// tables of a file unless compact unwind cannot describe one of its functions. This one has a frame without
// a frame pointer record, so the file gets the tables of all its functions.
#ifdef __ASSEMBLER__
.text
.p2align 2
L_mrun_force_dwarf_unwind:
.cfi_startproc
.cfi_def_cfa_offset 16
.cfi_escape 0x00
  nop
.cfi_endproc
#else
__asm__(".text\n"
        ".p2align 2\n"
        "L_mrun_force_dwarf_unwind:\n"
        ".cfi_startproc\n"
        ".cfi_def_cfa_offset 16\n"
        ".cfi_escape 0x00\n"
        "nop\n"
        ".cfi_endproc\n");
#endif
