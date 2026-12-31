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

#include "core/machine.h"
#include "syscalls/syscalls.h"

// Lay out argc, argv, envp like the kernel does. sp is 4 but not 8 aligned on
// ARM. arm64 has 8 byte words and a 16 byte aligned sp, arm64_32 4 byte words
// and a 16 byte aligned sp.
uint64_t Machine::buildStack(const std::vector<std::string> &argv,
                             const std::vector<std::string> &envp) {
  Memory &m = mem();
  uint64_t top = StackTop;
  m.mmapOrDie(top - stackSize, stackSize, MEM_R | MEM_W);
  // Rust maps a guard page over the end of the stack
  calls->addressSpace().ownMapping(top - stackSize, top);
  uint64_t p = top - 16;

  auto putstr = [&](const std::string &s) {
    p -= s.size() + 1;
    m.mustWrite(p, s.c_str(), s.size() + 1);
    return p;
  };
  std::vector<uint64_t> ptrs, eptrs;

  // The strings of argv and then of envp lie in ascending order without gaps,
  // as on macOS: programs compute the space of the argument area from them
  // (libuv's uv_setup_args).
  size_t strings = 0;

  for (auto *v : {&argv, &envp})
    for (auto &s : *v)
      strings += s.size() + 1;

  p -= strings;
  uint64_t q = p;

  for (auto *v : {&argv, &envp}) {
    for (auto &s : *v) {
      (v == &argv ? ptrs : eptrs).push_back(q);
      m.mustWrite(q, s.c_str(), s.size() + 1);
      q += s.size() + 1;
    }
  }

  // the kernel passes the path that execve got
  uint64_t exe = putstr("executable_path=" + args.program);
  std::vector<uint64_t> words = {argv.size()};
  words.insert(words.end(), ptrs.begin(), ptrs.end());
  words.push_back(0);
  words.insert(words.end(), eptrs.begin(), eptrs.end());
  words.push_back(0);
  words.push_back(exe);
  words.push_back(0);
  int w = ai->wide ? 8 : 4;
  uint64_t sp;

  // i386 too: Darwin starts it with a 16 byte aligned esp
  if (ai->wide || ai->a64 || ai->x86) {
    p &= ~15ull;
    sp = (p - (uint64_t)w * words.size()) & ~15ull;
  } else {
    p &= ~7ull;
    sp = p - 4 * words.size();

    if (sp % 8 == 0)
      sp -= 4;
  }

  Bytes b;

  for (uint64_t x : words)
    pushWord(b, x, w);

  m.mustWrite(sp, b.data(), b.size());
  return sp;
}
