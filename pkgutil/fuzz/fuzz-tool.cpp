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
 *  exception for OpenSSL; see pkgutil/COPYING.                        *
 ***********************************************************************/

// libFuzzer target for the file commands of pkgutil: the input is written to
// a file and pkgutil runs a command on it, through program::run() with the
// output discarded. This reaches the Bom and payload commands, the shared
// cpio extraction of --expand and --expand-full, and the signature check.
// Errors in the input are fine; crashes, hangs, sanitizer reports and the
// differences below are not.
//
// The first byte of the input selects the command, the rest is the package:
//
//   0 --payload-files            4 --check-signature
//   1 --bom                      5 --check-signature, with the last
//   2 --expand                     certificate of the package as a trusted
//   3 --expand-full                root (OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS)
//   6 --expand into a directory that exists, then --expand-full again
//   7 --payload-files, --bom and --expand in turn
//
// What is checked: the commands leave nothing but their own directory behind
// (--expand writes into the scratch directory, --bom into /tmp, where the
// directory is removed afterwards), they do not change the input, and
// --expand into an existing directory fails. The scratch directory is
// $TMPDIR/pkgutil-fuzz-<pid>, with /tmp if TMPDIR is not set. A file that a
// command writes is at most 8 MiB (RLIMIT_FSIZE), so that a stream that
// expands a lot ends with a write error.

#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <streambuf>
#include <string>
#include <sys/resource.h>
#include <unistd.h>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/formats/archive/source.h"
#include "common/formats/archive/xar.h"
#include "program/program.h"

namespace {

const rlim_t FileSizeLimit = 8u << 20;

// Takes what is written and keeps nothing.
class Discard : public std::streambuf {
protected:
  int_type overflow(int_type c) override { return traits_type::not_eof(c); }

  std::streamsize xsputn(const char *, std::streamsize size) override {
    return size;
  }
};

std::string scratchDirectory() {
  const char *tmp = getenv("TMPDIR");
  std::string dir = (tmp != nullptr && *tmp != 0) ? tmp : "/tmp";
  dir += "/pkgutil-fuzz-" + std::to_string(getpid());
  util::makeDirectories(dir);
  return dir;
}

// Removes a tree that a command wrote, also with directories that it left
// without permissions. Links are removed, never followed.
void removeTree(const std::string &path) {
  platform::FileInfo info;

  if (!platform::getFileInfo(path, false, info))
    return;

  if (info.type != platform::FILE_DIRECTORY) {
    platform::removeFile(path);
    return;
  }

  util::setMode(path, 0700);
  std::vector<std::string> names;
  util::listDirectory(path, names);

  for (const std::string &name : names)
    removeTree(util::joinPath(path, name));

  platform::removeDirectory(path);
}

// --bom writes into /tmp/<name of the package>.boms.<6 characters>, also
// when it fails half way.
void removeBoms(const std::string &name) {
  std::vector<std::string> names;
  util::listDirectory("/tmp", names);

  for (const std::string &entry : names) {
    if (entry.compare(0, name.size() + 6, name + ".boms.") == 0)
      removeTree("/tmp/" + entry);
  }
}

int runTool(const std::vector<std::string> &args) {
  Discard discard;
  std::ostream out(&discard), err(&discard);
  return program::run(args, out, err);
}

// The last certificate of the signatures of the package, as a file of
// trusted roots; false if the package has none.
bool writeRoot(const util::Bytes &package, const std::string &path) {
  archive::MemorySource source(package.data(), package.size());
  archive::XarReader reader;
  std::string error;

  if (!reader.open(source, error))
    return false;

  for (const archive::XarSignature &signature : reader.signatureElements()) {
    if (!signature.certificates.empty())
      return util::writeFile(path, signature.certificates.back());
  }

  return false;
}

} // unnamed namespace

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerInitialize(int *, char ***) {
  struct rlimit limit;
  limit.rlim_cur = limit.rlim_max = FileSizeLimit;
  setrlimit(RLIMIT_FSIZE, &limit);
  signal(SIGXFSZ, SIG_IGN);
  return 0;
}

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  static const std::string Scratch = scratchDirectory();
  const std::string name = "pkgutil-fuzz-" + std::to_string(getpid()) + ".pkg";
  const std::string input = Scratch + "/" + name;
  const std::string target = Scratch + "/out";
  const std::string roots = Scratch + "/roots";

  if (size < 1)
    return 0;

  const uint8_t mode = data[0] & 7;
  const util::Bytes package(data + 1, data + size);

  if (!util::writeFile(input, package))
    return 0;

  removeTree(target);

  if (mode == 5) {
    if (!writeRoot(package, roots))
      return 0;

    setenv("OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS", roots.c_str(), 1);
  } else {
    unsetenv("OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS");
  }

  const std::vector<std::string> list = {"--payload-files", input};
  const std::vector<std::string> bom = {"--bom", input};
  const std::vector<std::string> expand = {"--expand", input, target};
  const std::vector<std::string> expandFull = {"--expand-full", input, target};
  const std::vector<std::string> check = {"--check-signature", input};

  switch (mode) {
  case 0:
    runTool(list);
    break;
  case 1:
    runTool(bom);
    break;
  case 2:
    runTool(expand);
    break;
  case 3:
    runTool(expandFull);
    break;
  case 4:
  case 5:
    runTool(check);
    break;
  case 6:
    // A target that exists is refused, whatever the package is.
    if (runTool(expand) == 0 && runTool(expandFull) == 0)
      __builtin_trap();

    removeTree(target);
    runTool(expandFull);
    break;
  default:
    runTool(list);
    runTool(bom);
    runTool(expand);
    break;
  }

  if (mode == 1 || mode == 7)
    removeBoms(name);

  removeTree(target);
  removeTree(roots);

  // The input is as it was written, and nothing else is in the scratch
  // directory.
  util::Bytes after;
  std::vector<std::string> names;

  if (!util::readFile(input, after) || after != package ||
      !util::listDirectory(Scratch, names) || names.size() != 1)
    __builtin_trap();

  platform::removeFile(input);
  return 0;
}
