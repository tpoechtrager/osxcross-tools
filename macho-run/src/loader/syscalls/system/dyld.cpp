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
#include "syscalls/system/dyld.h"

namespace {
// The request is an array of words of the program's pointer size: 0 the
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

// The array of words of the program.
class Request {
  Memory &m;
  const uint64_t at;

public:
  const int w; // bytes of a word of the program

  Request(Machine &machine, uint64_t at)
      : m(machine.mem()), at(at), w(machine.arch().ws) {}

  uint64_t word(Word i) {
    uint64_t v = m.readWord(at + (uint64_t)w * i, w);
    // RTLD_DEFAULT and the like are negative
    return w == 4 ? (uint64_t)(int64_t)(int32_t)v : v;
  }

  void set(Word i, uint64_t v) { m.writeWord(at + (uint64_t)w * i, v, w); }
};

struct Answer {
  std::string err;
  std::vector<std::array<uint64_t, 5>> entries;
  uint64_t result = 0;
  bool ok = true, code = false;
};

// False for an unknown operation.
bool perform(Machine &machine, DynLoader &dl, Request &request,
             Answer &answer) {
  Memory &m = machine.mem();
  auto word = [&](Word i) { return request.word(i); };
  std::string &err = answer.err;
  auto &entries = answer.entries;
  uint64_t &result = answer.result;
  bool &ok = answer.ok, &code = answer.code;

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
        dl.dlopen(m.path(word(ARG1)), word(ARG2), word(ARG3), entries, err);
    ok = result != 0;
    break;

  case PREFLIGHT:
    ok = dl.dlopen(m.path(word(ARG1)), word(ARG2), word(ARG3), entries, err,
                   true) != 0;
    break;

  case SYM:
    result = dl.dlsym(word(ARG1), m.cstring(word(ARG2)), word(ARG3), err);
    ok = err.empty();
    code = ok && machine.arm64e() && dl.isCode(result);
    break;

  case CLOSE:
    if (sharedMemory) {
      err = notShared;
      ok = false;
      break;
    }

    ok = dl.dlclose(word(ARG1), entries, err);
    break;

  case UNLOAD:
    if (!sharedMemory)
      dl.unloadPending();

    break;

  case ADDR: {
    uint64_t out[4];
    ok = dl.dladdr(m.stripPointer(word(ARG1)), out);

    if (ok)
      entries.push_back({{out[0], out[1], out[2], out[3], 0}});

    break;
  }

  default:
    return false;
  }

  return true;
}

void storeAnswer(Machine &machine, Request &request, const Answer &answer) {
  Memory &m = machine.mem();
  const int w = request.w;
  auto word = [&](Word i) { return request.word(i); };
  auto set = [&](Word i, uint64_t v) { request.set(i, v); };
  const std::string &err = answer.err;
  const auto &entries = answer.entries;
  const uint64_t result = answer.result;
  const bool code = answer.code;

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
}

} // namespace

// Returns 0, -1 when the operation failed (the error message is in the buffer)
// or -2 when the program has no dyld (a static program).
int64_t dyldCall(Machine &machine, uint64_t req) {
  DynLoader *dl = machine.dynLoader();

  if (!dl)
    return -2;

  Request request(machine, req);
  Answer answer;

  if (!perform(machine, *dl, request, answer))
    return -2;

  storeAnswer(machine, request, answer);

  if (machine.gdb && (request.word(OP) == OPEN || request.word(OP) == UNLOAD))
    machine.gdb->imagesChanged();

  return answer.ok ? 0 : -1;
}
