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

#include "service/log.h"

#include "common/base/util/text.h"

namespace service {

namespace {

constexpr size_t MaxTextSize = 500;

} // unnamed namespace

void Log::protect(const std::string &secret) {
  if (!secret.empty())
    secrets.push_back(secret);
}

std::string Log::clean(const std::string &text) const {
  std::string result = text;

  for (const std::string &secret : secrets) {
    for (size_t at = 0; (at = result.find(secret, at)) != std::string::npos;)
      result.replace(at, secret.size(), "[hidden]");
  }

  result = util::escape(util::trimSpace(result));

  if (result.size() > MaxTextSize)
    result = result.substr(0, MaxTextSize) + "...";

  return result;
}

void Log::write(const std::string &line) const {
  if (out)
    *out << "notarytool: " << clean(line) << std::endl;
}

} // namespace service
