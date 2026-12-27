/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/


#include "exec/swift.h"

#include <algorithm>
#include <utility>

#include "common/base/util/file.h"

namespace exec {
namespace {

// The macro that clang defines for an architecture only.
std::string getArchMacro(const std::string &arch) {
  if (arch == "armv7")
    return "__ARM_ARCH_7A__";
  if (arch == "armv7s")
    return "__ARM_ARCH_7S__";
  if (arch == "armv7k")
    return "__ARM_ARCH_7K__";

  return "__" + arch + "__";
}

} // unnamed namespace

bool mergeSwiftHeaders(const std::vector<std::string> &args,
                       std::string &output, std::string &content,
                       std::string &error) {
  std::vector<std::pair<std::string, std::string>> headers;
  output.clear();

  for (size_t i = 1; i < args.size(); ++i) {
    if (args[i] == "-arch" && i + 2 < args.size()) {
      headers.push_back(std::make_pair(args[i + 1], args[i + 2]));
      i += 2;
    } else if (args[i] == "-o" && i + 1 < args.size()) {
      output = args[++i];
    } else {
      error = "builtin-swiftHeaderTool: unexpected argument '" + args[i] + "'";
      return false;
    }
  }

  if (headers.empty() || output.empty()) {
    error = "builtin-swiftHeaderTool: no header or output";
    return false;
  }

  // __arm64__ is defined for arm64e too.
  std::stable_partition(headers.begin(), headers.end(),
                        [](const std::pair<std::string, std::string> &header) {
                          return header.first == "arm64e";
                        });
  content = "#if 0\n";

  for (const auto &header : headers) {
    const std::string macro = getArchMacro(header.first);
    util::Bytes data;

    if (!util::readFile(header.second, data)) {
      error = "unable to read file '" + header.second + "'";
      return false;
    }

    content += "#elif defined(" + macro + ") && " + macro + "\n" +
               util::toString(data) + "\n";
  }

  content += "#else\n#error unsupported Swift architecture\n#endif\n";
  return true;
}

} // namespace exec
