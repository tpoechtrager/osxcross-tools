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
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

#ifndef OSXCROSS_NOTARYTOOL_SERVICE_FAILURE_H
#define OSXCROSS_NOTARYTOOL_SERVICE_FAILURE_H

#include <string>

namespace service {

// Why a request failed.
struct Failure {
  Failure() : temporary(false), retryAfter(0), mayHaveWorked(false) {}

  std::string text; // for the user, without secrets
  // The same request may work later. Never set for a request that must not be
  // repeated.
  bool temporary;
  int retryAfter; // the seconds that the server asks to wait, or 0
  // The server got everything, but did not say that it refused it. Only set by
  // upload(), also if that was so for an earlier attempt.
  bool mayHaveWorked;
};

} // namespace service

#endif // OSXCROSS_NOTARYTOOL_SERVICE_FAILURE_H
