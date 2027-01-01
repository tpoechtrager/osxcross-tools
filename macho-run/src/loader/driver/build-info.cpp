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

// --version: the commit and date of this build, and the CPU emulators that it
// has.

#include "driver/build-info.h"
#include <cstdio>
#include <string>
#include "cpu/cpu.h"
#if HAVE_UNICORN
#include "cpu/unicorn/unicorn-api.h"
#endif

void printVersion() {
  printf("macho-run %s (%sbuilt %s)\n",
         *BuildCommit ? std::string(BuildCommit, 0, 8).c_str()
                      : "unknown commit",
         BuildModified ? "modified; " : "", BuildDate);

  if (*BuildCommit) {
    printf("https://github.com/tpoechtrager/osxcross-tools/commit/%s\n",
           BuildCommit);
  }

#if HAVE_UNICORN
  const std::string unicorn = unicornVersion();

  if (unicorn.empty())
    puts("Unicorn: none (libunicorn cannot be loaded)");
  else
    printf("Unicorn %s\n", unicorn.c_str());
#else
  puts("Unicorn: none (built without it)");
#endif

#if HAVE_DYNARMIC
  printf("dynarmic %.8s\n", dynarmicCommit().c_str());
#endif
}
