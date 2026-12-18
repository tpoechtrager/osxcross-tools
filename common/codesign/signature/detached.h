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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_COMMON_CODESIGN_SIGNATURE_DETACHED_H
#define OSXCROSS_COMMON_CODESIGN_SIGNATURE_DETACHED_H

#include <map>
#include <string>

#include "common/codesign/signature/embedded.h"

namespace signature {

// -D stores a Mach-O signature per CPU type and shares CodeResources
// across architectures. Other files use one signature, indexed here by 0.
struct DetachedSignature {
  std::map<uint32_t, EmbeddedSignature> signatures;
  util::Bytes resources;

  bool read(uint32_t cpuType, EmbeddedSignature &out,
            std::string &error) const;
};

bool parseDetachedSignature(const util::Bytes &data, DetachedSignature &out,
                            std::string &error);

} // namespace signature

#endif // OSXCROSS_COMMON_CODESIGN_SIGNATURE_DETACHED_H
