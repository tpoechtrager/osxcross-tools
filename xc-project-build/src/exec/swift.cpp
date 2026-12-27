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

#include "common/base/macho/file.h"
#include "common/base/macho/image.h"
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

std::string getSwiftRuntimeWarnings(const std::string &path) {
  util::Bytes data;
  macho::Container container;
  std::string error;

  if (!util::readFile(path, data) || !macho::isMachO(data) ||
      !macho::parseContainer(data, container, error))
    return std::string();

  std::vector<std::string> names;

  for (const macho::Slice &slice : container.slices) {
    const uint8_t *start = data.data() + slice.offset;
    macho::Image image;

    if (!macho::parseImage(start, static_cast<size_t>(slice.size), image,
                           error))
      continue;

    const auto read = image.bigEndian ? util::readBE32 : util::readLE32;
    size_t offset = image.headerSize;
    const size_t end = offset + image.commandsSize;

    for (uint32_t i = 0; i < image.commandCount && offset + 12 <= end; ++i) {
      const uint32_t command = read(start + offset);
      const uint32_t size = read(start + offset + 4);
      const uint32_t name = read(start + offset + 8);

      if (size < 12 || size > end - offset)
        break;

      // LC_LOAD_DYLIB, LC_LOAD_WEAK_DYLIB, LC_REEXPORT_DYLIB.
      if ((command == 0xc || command == 0x80000018 || command == 0x8000001f) &&
          name < size) {
        const char *text = reinterpret_cast<const char *>(start + offset);
        const std::string library(
            text + name, std::find(text + name, text + size, '\0'));

        if (library.compare(0, 15, "@rpath/libswift") == 0 &&
            std::find(names.begin(), names.end(), library) == names.end())
          names.push_back(library);
      }

      offset += size;
    }
  }

  std::string warnings;

  for (const std::string &name : names) {
    warnings += "warning: " + path + " loads " + name +
                ", which xc-project-build does not embed into the product";

    // The one that a deployment target alone brings in.
    if (name == "@rpath/libswift_Concurrency.dylib")
      warnings += "; only macOS 12, iOS 15 and later systems have it";

    warnings += "\n";
  }

  return warnings;
}

} // namespace exec
