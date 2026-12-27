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

#include <algorithm>

#include "common/base/util/text.h"

namespace service {

namespace {

constexpr size_t MaxTextSize = 500;

} // unnamed namespace

void Log::protect(const std::string &secret) {
  if (!secret.empty())
    secrets.push_back(secret);
}

bool Log::hasSecret(const std::string &text) const {
  return std::any_of(secrets.begin(), secrets.end(),
                     [&](const std::string &secret) {
                       return text.find(secret) != std::string::npos;
                     });
}

std::string Log::clean(const std::string &text) const {
  std::string result;
  size_t end = 0; // of the secret that is left out

  // Every position of the text is looked at, also those in a secret: another
  // one may start there and end later.
  for (size_t i = 0; i < text.size(); ++i) {
    const bool hidden = i < end;

    for (const std::string &secret : secrets) {
      if (text.compare(i, secret.size(), secret) == 0)
        end = std::max(end, i + secret.size());
    }

    if (i >= end)
      result += text[i];
    else if (!hidden)
      result += "[hidden]";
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
