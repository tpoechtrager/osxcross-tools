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

#ifndef OSXCROSS_MACHO_RUN_CPU_NATIVE_MESSAGE_SPLIT_H
#define OSXCROSS_MACHO_RUN_CPU_NATIVE_MESSAGE_SPLIT_H

#include "../../../native-runner/protocol.h"
#include <cstddef>

namespace native {
// Whether the operation comes with a descriptor in its message.
inline bool takesDescriptor(MappingOp kind) {
  return kind == MappingOp::MAP_SHARED_PAGES ||
         kind == MappingOp::MAP_PRIVATE_PAGES || kind == MappingOp::SPAWN ||
         kind == MappingOp::REAL_THREADS || kind == MappingOp::FORK_LIFE ||
         kind == MappingOp::FORK || kind == MappingOp::INSN_COUNTS;
}

// How many of the operations 'ops' from 'first' on go into one message of at
// most 'chunk' (2 or more) operations and 'fdMax' descriptors. No message ends
// with SPAWN: the helper takes SPAWN_ARGS from the same message.
template <class Ops>
size_t operationsOfMessage(const Ops &ops, size_t first, size_t chunk,
                           size_t fdMax) {
  size_t k = 0;

  for (size_t n = 0; k < chunk && first + k < ops.size(); k++)
    if (takesDescriptor(ops[first + k].kind) && ++n > fdMax)
      break;

  if (k && first + k < ops.size() &&
      ops[first + k - 1].kind == MappingOp::SPAWN)
    k--;

  return k;
}
} // namespace native

#endif
