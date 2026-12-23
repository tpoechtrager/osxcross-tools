/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see productsign/COPYING.                    *
 ***********************************************************************/

#include "program/package-output.h"

namespace program {

bool PackageOutput::write(const uint8_t *data, size_t size) {
  if (!block && !failed) {
    block.reset(new platform::SignalBlock);
    failed = !file.open(path, /*overwrite=*/true, inputs, error);
  }

  return !failed && !block->isPending() && file.write(data, size);
}

bool PackageOutput::commit(std::string &message) {
  return file.commit(message);
}

} // namespace program
