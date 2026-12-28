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
#include <fstream>
#include <set>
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

namespace {

// Reads size bytes at offset of a file; false if the file ends before.
bool readAt(std::ifstream &file, uint64_t offset, size_t size,
            util::Bytes &data) {
  data.resize(size);
  file.clear();
  file.seekg(static_cast<std::streamoff>(offset));
  return size && file.read(reinterpret_cast<char *>(data.data()),
                           static_cast<std::streamsize>(size));
}

// Where the images of a Mach-O file start, thin or universal.
std::vector<uint64_t> getImageOffsets(std::ifstream &file) {
  util::Bytes header, entry;

  if (!readAt(file, 0, 8, header))
    return {};

  const uint32_t magic = util::readBE32(header.data());

  if (magic != 0xcafebabe && magic != 0xcafebabf)
    return {0};

  const uint32_t count = util::readBE32(header.data() + 4);
  const bool wide = magic == 0xcafebabf;
  const size_t size = wide ? 32 : 20;
  std::vector<uint64_t> offsets;

  for (uint32_t i = 0; i < count && count <= 64; ++i) {
    if (!readAt(file, 8 + i * size, size, entry))
      break;

    uint64_t offset = util::readBE32(entry.data() + 8);

    if (wide)
      offset = offset << 32 | util::readBE32(entry.data() + 12);

    offsets.push_back(offset);
  }

  return offsets;
}

// Adds the Swift libraries that the image at offset loads from @rpath. Reads
// its header and load commands. Swift has no big endian targets.
void addRpathLibraries(std::ifstream &file, uint64_t offset,
                       std::vector<std::string> &names) {
  util::Bytes header, commands;

  if (!readAt(file, offset, 28, header))
    return;

  const uint32_t magic = util::readLE32(header.data());
  const uint32_t commandCount = util::readLE32(header.data() + 16);
  const uint32_t commandsSize = util::readLE32(header.data() + 20);

  if ((magic != 0xfeedface && magic != 0xfeedfacf) ||
      commandsSize > (1 << 24) ||
      !readAt(file, offset + (magic == 0xfeedfacf ? 32 : 28), commandsSize,
              commands))
    return;

  size_t position = 0;

  for (uint32_t i = 0; i < commandCount && position + 12 <= commands.size();
       ++i) {
    const uint8_t *start = commands.data() + position;
    const uint32_t command = util::readLE32(start);
    const uint32_t size = util::readLE32(start + 4);
    const uint32_t name = util::readLE32(start + 8);

    if (size < 12 || size > commands.size() - position)
      break;

    // LC_LOAD_DYLIB, LC_LOAD_WEAK_DYLIB, LC_REEXPORT_DYLIB.
    if ((command == 0xc || command == 0x80000018 || command == 0x8000001f) &&
        name < size) {
      const char *text = reinterpret_cast<const char *>(start);
      const std::string library(text + name,
                                std::find(text + name, text + size, '\0'));

      if (library.compare(0, 15, "@rpath/libswift") == 0 &&
          std::find(names.begin(), names.end(), library) == names.end())
        names.push_back(library);
    }

    position += size;
  }
}

} // unnamed namespace

std::string getSwiftRuntimeWarnings(const std::string &path) {
  std::ifstream file(path, std::ios::binary);
  std::vector<std::string> names;

  if (!file)
    return std::string();

  for (const uint64_t offset : getImageOffsets(file))
    addRpathLibraries(file, offset, names);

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

std::string getMissingMacroErrors(const std::string &output) {
  const std::string start = "plugin for module '";
  const std::string end = "' not found";
  std::set<std::string> modules;

  for (size_t at = output.find(start); at != std::string::npos;
       at = output.find(start, at)) {
    at += start.size();
    const size_t quote = output.find('\'', at);

    if (quote != std::string::npos &&
        output.compare(quote, end.size(), end) == 0)
      modules.insert(output.substr(at, quote - at));
  }

  std::string errors;

  for (const std::string &module : modules) {
    errors += "error: the Swift toolchain has no plugin for the macros of '" +
              module + "'";

    if (module == "SwiftUIMacros")
      errors += ", which comes only with Xcode; @State is such a macro since "
                "the SDKs of version 27, but not in those of version 26";
    else if (module == "PreviewsMacros")
      errors += ", which comes only with Xcode; #Preview needs it";

    errors += "\n";
  }

  return errors;
}

} // namespace exec
