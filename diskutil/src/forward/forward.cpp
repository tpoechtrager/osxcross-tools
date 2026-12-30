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
 *  exception for OpenSSL; see diskutil/COPYING.                       *
 ***********************************************************************/

#include "forward/forward.h"

#include "common/base/platform/platform.h"

#ifndef _WIN32
#include "common/base/platform/process.h"
#endif

namespace forward {

void passOn(const std::string &tool, const std::vector<std::string> &args,
            std::string &error) {
#ifdef _WIN32
  static_cast<void>(args);
  error = "cannot run " + tool;
#else
  platform::FileInfo other, self;

  const bool identified =
      platform::getFileInfo(platform::getExecutablePath(), true, self);

#ifdef __APPLE__
  // Without that, this program at 'tool' would run itself again and again.
  if (!identified) {
    error = "cannot tell which program this is";
    return;
  }
#endif

  if (identified && platform::getFileInfo(tool, true, other) &&
      other.device == self.device && other.file == self.file) {
    error = tool + " is this program";
    return;
  }

  std::vector<std::string> command(1, tool);
  command.insert(command.end(), args.begin(), args.end());
  platform::replaceProcess(tool, command, error);
#endif
}

} // namespace forward
