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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#include "handler/handler.h"

namespace handler {

Status Handler::info(Context &context) { return unsupported(context, "info"); }
Status Handler::list(Context &context) { return unsupported(context, "ls"); }
Status Handler::cat(Context &context) { return unsupported(context, "cat"); }
Status Handler::dump(Context &context) { return unsupported(context, "dump"); }
Status Handler::bench(Context &context) {
  return unsupported(context, "bench");
}
Status Handler::rsrc(Context &context) { return unsupported(context, "rsrc"); }
Status Handler::extract(Context &context) {
  return unsupported(context, "x");
}

std::string Handler::hint(const char *) const { return std::string(); }

Status Handler::unsupported(Context &context, const char *command) const {
  context.error = std::string("'") + command + "' is not supported for " +
                  detect::formatTitle(format()) + "s";
  const std::string text = hint(command);

  if (!text.empty())
    context.error += "; " + text;

  return UNSUPPORTED;
}

Status statusOf(const std::string &error) {
  return error.find("LZFSE=1") != std::string::npos ||
                 error.find("of this stream (pbz") != std::string::npos
             ? UNSUPPORTED
             : FAILED;
}

std::string normalizePath(const std::string &path) {
  size_t start = 0;

  while (path.compare(start, 2, "./") == 0) {
    start += 2;

    while (start < path.size() && path[start] == '/')
      start++;
  }

  size_t end = path.size();

  while (end > start && path[end - 1] == '/')
    end--;

  if (path.compare(start, end - start, ".") == 0)
    return std::string();

  return path.substr(start, end - start);
}

} // namespace handler
