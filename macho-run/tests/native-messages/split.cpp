/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

// How the loader divides the operations for the native helper into messages
// (cpu/native/message-split.h). The helper takes SPAWN only together with
// SPAWN_ARGS, which follows it.
#include "../../src/loader/cpu/native/message-split.h"
#include <cstdio>
#include <vector>

using native::MappingOp;

struct Op {
  MappingOp kind;
};

static int failures;

// 'before' operations of the kind 'kind', then SPAWN, SPAWN_ARGS and 'after'
// more of 'kind'.
static void divide(size_t before, MappingOp kind, size_t after, size_t fdMax) {
  std::vector<Op> ops(before, Op{kind});
  ops.push_back({MappingOp::SPAWN});
  ops.push_back({MappingOp::SPAWN_ARGS});
  ops.insert(ops.end(), after, Op{kind});

  const size_t chunk = native::MAX_OPS;
  const char *wrong = nullptr;

  for (size_t i = 0; i < ops.size() && !wrong;) {
    const size_t k = native::operationsOfMessage(ops, i, chunk, fdMax);
    size_t fds = 0;

    for (size_t j = i; j < i + k; j++)
      fds += native::takesDescriptor(ops[j].kind);

    if (!k || k > chunk || i + k > ops.size())
      wrong = "size";
    else if (fds > fdMax)
      wrong = "descriptors";
    else if (ops[i + k - 1].kind == MappingOp::SPAWN)
      wrong = "SPAWN at the end";

    i += k;
  }

  if (wrong) {
    failures++;
    std::printf("%zu operations of kind %u, SPAWN, %zu more, %zu descriptors: "
                "%s\n",
                before, (unsigned)kind, after, fdMax, wrong);
  }
}

int main() {
  // With 8 descriptors the limit of descriptors ends a message early.
  for (size_t fdMax : {(size_t)8, (size_t)native::MAX_OPS})
    for (size_t before = 0; before <= 2 * native::MAX_OPS + 2; before++)
      for (MappingOp kind :
           {MappingOp::MAP_SHARED_PAGES, MappingOp::SPAWN_ARGS})
        for (size_t after : {0, 1, 130})
          divide(before, kind, after, fdMax);

  return failures ? 1 : 0;
}
