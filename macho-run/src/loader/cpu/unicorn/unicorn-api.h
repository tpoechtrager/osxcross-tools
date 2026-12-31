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

#ifndef OSXCROSS_MACHO_RUN_CPU_UNICORN_UNICORN_API_H
#define OSXCROSS_MACHO_RUN_CPU_UNICORN_UNICORN_API_H

#include <string>
#include <unicorn/unicorn.h>

// The Unicorn functions the loader calls. The table is filled by dlsym when
// libunicorn is loaded at the first use (UNICORN_DLOPEN=1), or from the linked
// symbols otherwise, so that --native never loads it.
//
// The members are named like Unicorn's functions without "uc_": the macro SYM
// in unicorn-api.cpp makes the name of the symbol from the member's name.
// NOLINTBEGIN(readability-identifier-naming)
struct UcApi {
  uc_err (*open)(uc_arch, uc_mode, uc_engine **);
  uc_err (*close)(uc_engine *);
  const char *(*strerror)(uc_err);
  uc_err (*ctl)(uc_engine *, uc_control_type, ...);
  uc_err (*reg_read)(uc_engine *, int, void *);
  uc_err (*reg_write)(uc_engine *, int, const void *);
  // the size is size_t or uint64_t, which differ on 32-bit hosts
  decltype(&::uc_mem_read) mem_read;
  decltype(&::uc_mem_write) mem_write;
  uc_err (*mem_map)(uc_engine *, uint64_t, uint64_t, uint32_t);
  uc_err (*mem_map_ptr)(uc_engine *, uint64_t, uint64_t, uint32_t, void *);
  uc_err (*mem_unmap)(uc_engine *, uint64_t, uint64_t);
  uc_err (*mem_protect)(uc_engine *, uint64_t, uint64_t, uint32_t);
  uc_err (*emu_start)(uc_engine *, uint64_t, uint64_t, uint64_t, size_t);
  uc_err (*emu_stop)(uc_engine *);
  uc_err (*hook_add)(uc_engine *, uc_hook *, int, void *, void *, uint64_t,
                     uint64_t, ...);
  uc_err (*hook_del)(uc_engine *, uc_hook);
  uc_err (*context_alloc)(uc_engine *, uc_context **);
  uc_err (*context_save)(uc_engine *, uc_context *);
  uc_err (*context_restore)(uc_engine *, uc_context *);
  uc_err (*context_free)(uc_context *);
};
// NOLINTEND(readability-identifier-naming)

// Loads libunicorn if needed and returns the table. Throws Fail when the
// library is missing or has the wrong major version.
const UcApi *loadUnicorn();

// The version of the libunicorn that loadUnicorn() would use, such as "2.1.4",
// or "" if it cannot be loaded.
std::string unicornVersion();

#endif // OSXCROSS_MACHO_RUN_CPU_UNICORN_UNICORN_API_H
