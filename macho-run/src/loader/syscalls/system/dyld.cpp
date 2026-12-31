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

// Call::Dyld: dlopen and friends of the runtime (macho-runtime/dyld/dlfcn.c),
// done by the DynLoader of the program (macho/dlfcn.cpp).
#include "core/machine.h"
#include "debugger/gdb-stub.h"
#include "syscalls/syscalls.h"

namespace {
// The request is an array of words of the guest's pointer size: 0 the
// operation, 1 to 3 its arguments, 4 the result, 5 and 6 a buffer for the error
// message and its size, 7 and 8 a buffer for entries of 5 words and their
// number, 9 the number of entries the loader has (it writes at most the number
// of 8). Sym sets the last one to 1 when the symbol is code: an arm64e program
// gets a signed pointer to it.
enum Word {
  OP,
  ARG1,
  ARG2,
  ARG3,
  RESULT,
  ERR_BUF,
  ERR_SIZE,
  ENTRIES,
  ENTRY_CAP,
  ENTRY_COUNT
};
enum Op : uint64_t {
  OPEN = 1,
  SYM = 2,
  CLOSE = 3,
  UNLOAD = 4,
  ADDR = 5,
  PREFLIGHT = 6
};
} // namespace

// Returns 0, -1 when the operation failed (the error message is in the buffer)
// or -2 when the program has no dyld (a static program).
void Syscalls::sysDyld(uint64_t req) {
  Memory &m = machine.mem();
  DynLoader *dl = machine.dynLoader();
  const int w = machine.arch().ws;
  auto word = [&](Word i) {
    uint64_t v = m.readWord(req + (uint64_t)w * i, w);
    // RTLD_DEFAULT and the like are negative
    return w == 4 ? (uint64_t)(int64_t)(int32_t)v : v;
  };
  auto set = [&](Word i, uint64_t v) {
    m.writeWord(req + (uint64_t)w * i, v, w);
  };

  if (!dl) {
    machine.setRet(-2);
    return;
  }

  std::string err;
  std::vector<std::array<uint64_t, 5>> entries;
  uint64_t result = 0;
  bool ok = true, code = false;

  // the images are the parent's
  const bool sharedMemory = machine.cpu().isVforkChild();
  const char *const notShared =
      "not possible in the child of vfork before exec";

  switch (word(OP)) {
  case OPEN:
    if (sharedMemory) {
      err = notShared;
      ok = false;
      break;
    }

    result =
        dl->dlopen(m.path(word(ARG1)), word(ARG2), word(ARG3), entries, err);
    ok = result != 0;
    break;

  case PREFLIGHT:
    ok = dl->dlopen(m.path(word(ARG1)), word(ARG2), word(ARG3), entries, err,
                    true) != 0;
    break;

  case SYM:
    result = dl->dlsym(word(ARG1), m.cstring(word(ARG2)), word(ARG3), err);
    ok = err.empty();
    code = ok && machine.arm64e() && dl->isCode(result);
    break;

  case CLOSE:
    if (sharedMemory) {
      err = notShared;
      ok = false;
      break;
    }

    ok = dl->dlclose(word(ARG1), entries, err);
    break;

  case UNLOAD:
    if (!sharedMemory)
      dl->unloadPending();

    break;

  case ADDR: {
    uint64_t out[4];
    ok = dl->dladdr(m.stripPointer(word(ARG1)), out);

    if (ok)
      entries.push_back({{out[0], out[1], out[2], out[3], 0}});

    break;
  }

  default:
    machine.setRet(-2);
    return;
  }

  set(RESULT, result);
  uint64_t cap = word(ENTRY_CAP), buf = word(ENTRIES);

  for (size_t i = 0; i < entries.size() && i < cap; i++)
    for (int j = 0; j < 5; j++)
      m.writeWord(buf + (uint64_t)w * (5 * i + j), entries[i][j], w);

  set(ENTRY_COUNT, code ? 1 : entries.size());

  if (!err.empty() && word(ERR_SIZE)) {
    std::string e = err.substr(0, word(ERR_SIZE) - 1);
    m.mustWrite(word(ERR_BUF), e.c_str(), e.size() + 1);
  }

  machine.setRet(ok ? 0 : -1);

  if (machine.gdb && (word(OP) == OPEN || word(OP) == UNLOAD))
    machine.gdb->imagesChanged();
}
