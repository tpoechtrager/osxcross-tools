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

#include "program/developer-log.h"

#include <cerrno>

#include "common/base/json/json.h"
#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "program/message.h"
#include "service/developer-log.h"

namespace program {

int runLog(const Session &session) {
  const std::vector<std::string> &operands = session.options.operands;
  json::Value content;
  service::Failure failure;

  if (!service::getDeveloperLog(session.client, session.clock, session.log,
                                operands[0], content, failure))
    return session.fail(failure.text);

  const std::string text = json::format(content) + "\n";

  if (operands.size() == 1) {
    session.out << text;
    return 0;
  }

  const std::string path = platform::normalizePath(operands[1]);

  if (!util::replaceFile(path, util::toBytes(text)))
    return session.fail("cannot write " + util::escape(path) + ": " +
                        platform::getErrorMessage(errno));

  printMessage({"Successfully downloaded submission log",
                {{"id", operands[0]}, {"location", util::getRealPath(path)}}},
               session.options.format, session.out);
  return 0;
}

} // namespace program
