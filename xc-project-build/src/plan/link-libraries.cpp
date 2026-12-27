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



#include "plan/link-libraries.h"

#include <algorithm>
#include <cstdint>
#include <fstream>

#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace plan {
namespace {

// The arguments without -Xlinker, and with those of -Wl on their own.
std::vector<std::string>
getLinkerArguments(const std::vector<std::string> &command) {
  std::vector<std::string> args;

  for (size_t i = 0; i < command.size(); ++i) {
    if (command[i] == "-Xlinker" && i + 1 < command.size()) {
      args.push_back(command[++i]);
    } else if (util::startsWith(command[i], "-Wl,")) {
      for (size_t start = 4, end = 0; end != std::string::npos;
           start = end + 1) {
        end = command[i].find(',', start);
        args.push_back(command[i].substr(start, end - start));
      }
    } else {
      args.push_back(command[i]);
    }
  }

  return args;
}

bool isOneOf(const std::string &value,
             std::initializer_list<const char *> list) {
  return std::find(list.begin(), list.end(), value) != list.end();
}

uint64_t readBigEndian(const std::string &data, size_t offset, size_t size) {
  uint64_t value = 0;

  for (size_t i = 0; i < size; ++i)
    value = value << 8 | static_cast<unsigned char>(data[offset + i]);

  return value;
}

// The CPU type of an architecture in a universal file, or 0.
uint32_t getCPUType(const std::string &arch) {
  if (util::startsWith(arch, "x86_64"))
    return 0x1000007;

  if (arch == "i386")
    return 7;

  if (arch == "arm64_32")
    return 0x200000c;

  if (util::startsWith(arch, "arm64"))
    return 0x100000c;

  return util::startsWith(arch, "arm") ? 12 : 0;
}

// Whether the bytes of a range of the file name the Swift runtime: the
// autolink entries of Swift objects. Reads the range in pieces.
bool hasSwiftMarker(std::ifstream &file, uint64_t offset, uint64_t size) {
  const std::string markers[] = {"-lswiftCore", "_swift_FORCE_LOAD_",
                                 "__swift5_"};
  // A marker can lie across two pieces.
  const size_t overlap = markers[1].size() - 1;
  std::vector<char> piece(1 << 20);
  std::string data;
  file.clear();
  file.seekg(static_cast<std::streamoff>(offset));

  while (size && file) {
    file.read(piece.data(), static_cast<std::streamsize>(
                                std::min<uint64_t>(size, piece.size())));
    const size_t count = static_cast<size_t>(file.gcount());

    if (!count)
      break;

    size -= count;
    data.append(piece.data(), count);

    for (const std::string &marker : markers) {
      if (data.find(marker) != std::string::npos)
        return true;
    }

    data.erase(0, data.size() - std::min(data.size(), overlap));
  }

  return false;
}

// Whether a static library or a universal file has Swift objects for arch.
// Other files are not read beyond their first bytes.
bool hasSwiftObjects(const std::string &path, const std::string &arch) {
  static std::map<std::pair<std::string, std::string>, bool> found;
  const auto key = std::make_pair(path, arch);
  const auto known = found.find(key);

  if (known != found.end())
    return known->second;

  bool &swift = found[key];

  if (!util::isRegularFile(path))
    return swift;

  std::ifstream file(path, std::ios::binary);
  std::string header(8, '\0');

  if (!file.read(&header[0], 8))
    return swift;

  if (header == "!<arch>\n")
    return swift = hasSwiftMarker(file, 8, UINT64_MAX);

  // A universal file, with 32 or 64 bit offsets.
  const uint64_t magic = readBigEndian(header, 0, 4);
  const uint64_t count = readBigEndian(header, 4, 4);

  if ((magic != 0xcafebabe && magic != 0xcafebabf) || count > 64)
    return swift;

  const size_t wide = magic == 0xcafebabf ? 8 : 4;
  std::string entry(magic == 0xcafebabf ? 32 : 20, '\0');

  for (uint64_t i = 0; i < count && !swift; ++i) {
    file.clear();
    file.seekg(static_cast<std::streamoff>(8 + i * entry.size()));

    if (!file.read(&entry[0], static_cast<std::streamsize>(entry.size())))
      break;

    if (getCPUType(arch) && readBigEndian(entry, 0, 4) != getCPUType(arch))
      continue;

    swift = hasSwiftMarker(file, readBigEndian(entry, 8, wide),
                           readBigEndian(entry, 8 + wide, wide));
  }

  return swift;
}

} // unnamed namespace

std::vector<std::string>
getLinkLibraries(const std::vector<std::string> &command,
                 const std::string &directory, bool staticOnly,
                 const std::set<std::string> &known) {
  const std::vector<std::string> args = getLinkerArguments(command);
  const auto getPath = [&directory](const std::string &path) {
    return path.empty() || path[0] == '/' ? path
                                          : util::joinPath(directory, path);
  };
  std::vector<std::string> libraryDirs, frameworkDirs, libraries, frameworks,
      paths;

  // The search paths count for all libraries, wherever they stand.
  for (size_t i = 0; i < args.size(); ++i) {
    const std::string &arg = args[i];
    const std::string value = i + 1 < args.size() ? args[i + 1] : "";

    if (arg == "-L") {
      libraryDirs.push_back(getPath(value));
      ++i;
    } else if (arg == "-F" || arg == "-iframework") {
      frameworkDirs.push_back(getPath(value));
      ++i;
    } else if (util::startsWith(arg, "-L")) {
      libraryDirs.push_back(getPath(arg.substr(2)));
    } else if (util::startsWith(arg, "-F")) {
      frameworkDirs.push_back(getPath(arg.substr(2)));
    } else if (isOneOf(arg, {"-framework", "-weak_framework",
                             "-needed_framework", "-reexport_framework",
                             "-upward_framework", "-lazy_framework"})) {
      frameworks.push_back(value);
      ++i;
    } else if (arg == "-l") {
      libraries.push_back(value);
      ++i;
    } else if (isOneOf(arg, {"-o", "-filelist", "-dependency_info",
                             "-add_ast_path", "-install_name", "-target",
                             "-isysroot", "-syslibroot", "-arch_only",
                             "-bundle_loader", "-map"})) {
      ++i;
    } else if (arg == "-sectcreate") {
      i += 3;
    } else if (arg[0] != '-') {
      // Also the values of -force_load, -weak_library and the like.
      if (util::endsWith(arg, ".a") || util::endsWith(arg, ".o") ||
          known.count(getPath(arg)))
        paths.push_back(getPath(arg));
    } else {
      for (const char *option : {"-weak-l", "-needed-l", "-reexport-l",
                                 "-hidden-l", "-upward-l", "-lazy-l", "-l"}) {
        if (util::startsWith(arg, option)) {
          libraries.push_back(arg.substr(std::string(option).size()));
          break;
        }
      }
    }
  }

  // The first directory that has the library wins.
  const auto find = [&](const std::vector<std::string> &dirs,
                        const std::vector<std::string> &names) {
    for (const std::string &dir : dirs) {
      for (const std::string &name : names) {
        const std::string path = util::joinPath(dir, name);

        if (known.count(path) || util::pathExists(path)) {
          paths.push_back(path);
          return;
        }
      }
    }
  };

  for (const std::string &name : libraries) {
    std::vector<std::string> names = {"lib" + name + ".a"};

    if (!staticOnly)
      names.insert(names.begin(),
                   {"lib" + name + ".tbd", "lib" + name + ".dylib"});

    find(libraryDirs, names);
  }

  for (const std::string &name : frameworks) {
    const std::string binary = name + ".framework/" + name;
    find(frameworkDirs, {binary + ".tbd", binary});
  }

  return paths;
}

bool linksSwiftLibrary(const settings::Table &table, const std::string &arch,
                       bool staticOnly,
                       const std::vector<std::string> &command,
                       const BuildContext::Products &products,
                       const std::map<std::string, std::string> &copies) {
  const std::string root = table.get("SRCROOT");
  std::set<std::string> known;

  for (const auto &product : products)
    known.insert(product.first);

  for (const auto &copy : copies)
    known.insert(copy.first);

  std::vector<std::string> skipped;

  for (const char *name :
       {"BUILT_PRODUCTS_DIR", "OBJROOT", "SYMROOT", "SDKROOT"}) {
    const std::string dir = table.get(name);

    if (!dir.empty())
      skipped.push_back(
          (dir[0] == '/' ? dir : util::joinPath(root, dir)) + "/");
  }

  for (std::string path :
       getLinkLibraries(command, root, staticOnly, known)) {
    const auto product = products.find(path);

    if (product != products.end()) {
      if (product->second.count(arch))
        return true;

      continue;
    }

    const auto copy = copies.find(path);

    if (copy != copies.end()) {
      path = copy->second;
    } else if (std::any_of(skipped.begin(), skipped.end(),
                           [&path](const std::string &dir) {
                             return util::startsWith(path, dir);
                           })) {
      continue;
    }

    if (hasSwiftObjects(path, arch))
      return true;
  }

  return false;
}

} // namespace plan
