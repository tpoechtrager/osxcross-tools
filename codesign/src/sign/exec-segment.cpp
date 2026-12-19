/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#include "sign/exec-segment.h"

#include "common/base/plist/plist.h"
#include "common/codesign/signature/code-directory.h"

namespace sign {

uint64_t getExecSegFlags(const std::string &plist) {
  static const struct {
    const char *key;
    uint64_t flag;
  } Entitlements[] = {
      {"get-task-allow", signature::ExecSegAllowUnsigned},
      {"run-unsigned-code", signature::ExecSegAllowUnsigned},
      {"com.apple.private.cs.debugger", signature::ExecSegDebugger},
      {"dynamic-codesigning", signature::ExecSegJIT},
      {"com.apple.private.skip-library-validation",
       signature::ExecSegSkipLibraryValidation},
      {"com.apple.private.amfi.can-load-cdhash",
       signature::ExecSegCanLoadCDHash},
      {"com.apple.private.amfi.can-execute-cdhash",
       signature::ExecSegCanExecCDHash},
  };

  plist::Value value;

  if (!plist::parse(plist, value) || !value.isDict())
    return 0;

  uint64_t flags = 0;

  for (const auto &entitlement : Entitlements) {
    const plist::Value &entry = value[entitlement.key];

    if (entry.type == plist::Value::BOOLEAN && entry.boolean)
      flags |= entitlement.flag;
  }

  return flags;
}

} // namespace sign
