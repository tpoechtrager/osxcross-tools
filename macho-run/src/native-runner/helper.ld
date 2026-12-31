/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

/* Linker script of the helpers: one segment (read, write, execute) at BASE
 * (--defsym BASE=...), see build.sh. __base and __end are the range of
 * addresses from which the seccomp filter lets system calls through. */
ENTRY(_start)
PHDRS {
  image PT_LOAD FILEHDR PHDRS FLAGS(7);
}
SECTIONS
{
  . = BASE;
  __base = .;
  . += SIZEOF_HEADERS;
  .interface : { KEEP(*(.interface)) } :image
  .text : { *(.text .text.*) } :image
  .data : { *(.data .data.* .rodata .rodata.*) } :image
  .bss : { *(.bss .bss.* COMMON) } :image
  . = ALIGN(4096);
  __end = .;
  /DISCARD/ : {
    *(.comment) *(.ARM.attributes) *(.note*) *(.eh_frame*) *(.ARM.exidx*)
  }
}
