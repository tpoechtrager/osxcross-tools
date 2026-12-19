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

#ifndef OSXCROSS_COMMON_CODESIGN_SIGNATURE_CONSTRAINTS_H
#define OSXCROSS_COMMON_CODESIGN_SIGNATURE_CONSTRAINTS_H

#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"

namespace signature {

// Validation is separate from encoding so that older hosts can sign
// constraints containing facts introduced by a newer system.
bool validateConstraint(const plist::Value &value, bool library,
                        std::string &error);
bool encodeConstraint(const plist::Value &value, util::Bytes &der,
                      std::string &error);

} // namespace signature

#endif // OSXCROSS_COMMON_CODESIGN_SIGNATURE_CONSTRAINTS_H
