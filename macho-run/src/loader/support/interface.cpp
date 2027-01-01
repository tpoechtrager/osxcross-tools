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

#include "support/interface.h"
#include "support/error.h"
#include "../../macho-runtime/include/mrun-interface.h"

// checkInterface(), see interface.h.

void checkInterface(const std::string &path, long long number, const char *part,
                    const char *rebuild) {
  if (number == MACHO_RUN_INTERFACE)
    return;

  std::string msg = path + ": the " + part + " has ";
  msg += number < 0 ? std::string("no interface number (an old build)")
                    : "interface " + std::to_string(number);
  msg += ", this macho-run has " + std::to_string(MACHO_RUN_INTERFACE) + ": ";

  // The older of the two is the one to build again.
  if (number > MACHO_RUN_INTERFACE) {
    msg += "build macho-run again (make loader) or copy it again";
  } else {
    msg += std::string("build the ") + part + " again (" + rebuild +
           ") or copy it again";
  }

  throw Fail(EXIT_BAD_IMAGE, msg);
}
