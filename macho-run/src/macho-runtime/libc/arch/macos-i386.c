/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// macOS i386: what crt1.o of the SDK for macOS 10.4 (the program starts in it, LC_UNIXTHREAD) imports from
// libSystem. The loader binds every import before the program runs, but it starts main itself, so the start code
// of crt1.o never uses these.
int errno;
void (*mach_init_routine)(void);
int (*_cthread_init_routine)(void);

void __keymgr_dwarf2_register_sections(void) {}
