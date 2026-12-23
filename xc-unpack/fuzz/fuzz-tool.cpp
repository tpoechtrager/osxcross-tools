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

// libFuzzer target for the whole tool: the input is written to a file and
// xc-unpack runs a command on it, through program::run() with the output in
// memory. The format detection and every handler are reached this way.
// Errors in the input are fine; crashes, hangs, sanitizer reports and the
// differences below are not.
//
// The input starts with a header:
//
//   mode, format, n, a path of n bytes, then the file.
//
// The bits 0-2 of the mode select the command:
//
//   0 ls        2 info, dump 0   4 cat <path>   6 x -C <dir> <path>
//   1 ls -s     3 cat            5 x -C <dir>   7 x -C <dir>, then with -f
//
// and the others the options: bit 3 --no-verify, bit 4 -j 1 (else -j 2),
// bit 5 -v, bit 6 --verify-signature, bit 7 --raw. The bits 0-3 of the
// format byte name a format for --format (1 to 16, in the order of
// detect.cpp; the bits 0-4), 0 and larger values detect it.
//
// What is checked: "x" changes nothing outside its directory (the scratch
// directory holds only the input and that directory afterwards), and the
// commands write at most the limits below. The scratch directory is
// $TMPDIR/xc-unpack-fuzz-<pid>, with /tmp if TMPDIR is not set.

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <unistd.h>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "io/output.h"
#include "program/program.h"

namespace {

// What "cat", "dump" and "ls" may write, and what "x" may extract.
const uint64_t OutputLimit = 16u << 20;
const char *const ExtractLimit = "16777216";

const char *const Formats[] = {"xar", "xip", "pbzx", "aea", "aar", "cpio",
                               "gzip", "gzip-cpio", "macbinary", "udif",
                               "xz", "bzip2", "xz-cpio", "bzip2-cpio", "pkg",
                               "apfs"};

// Counts what the program writes, and fails a write past OutputLimit as a
// full disk would.
class CountingSink : public compress::Sink {
public:
  CountingSink() : count(0) {}

  bool write(const uint8_t *, size_t size) override {
    if (size > OutputLimit - count)
      return false;

    count += size;
    return true;
  }

  uint64_t count;
};

std::string scratchDirectory() {
  const char *tmp = getenv("TMPDIR");
  std::string dir = (tmp != nullptr && *tmp != 0) ? tmp : "/tmp";
  dir += "/xc-unpack-fuzz-" + std::to_string(getpid());
  util::makeDirectories(dir);
  return dir;
}

// Removes a tree that "x" wrote, also with directories that it left without
// permissions. Links are removed, never followed.
void removeOutput(const std::string &path) {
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
    removeOutput(util::joinPath(path, name));

  platform::removeDirectory(path);
}

int runTool(const std::vector<std::string> &args) {
  CountingSink out, err;
  io::Output output(out, err);
  return program::run(args, output);
}

} // unnamed namespace

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  static const std::string Scratch = scratchDirectory();
  const std::string input = Scratch + "/input";
  const std::string target = Scratch + "/out";

  if (size < 3 || size - 3 < data[2])
    return 0;

  const uint8_t mode = data[0];
  const uint8_t format = data[1] & 31;
  const std::string path(reinterpret_cast<const char *>(data) + 3, data[2]);
  const size_t start = 3 + size_t(data[2]);

  if (!util::writeFile(input, util::Bytes(data + start, data + size)))
    return 0;

  std::vector<std::string> options;

  if (mode & 8)
    options.push_back("--no-verify");

  options.push_back((mode & 16) ? "-j1" : "-j2");

  if (mode & 32)
    options.push_back("-v");

  if (mode & 64)
    options.push_back("--verify-signature");

  if (mode & 128)
    options.push_back("--raw");

  if (format != 0 && format <= sizeof(Formats) / sizeof(*Formats)) {
    options.push_back("--format");
    options.push_back(Formats[format - 1]);
  }

  // The command, the file and the arguments, then the options.
  std::vector<std::vector<std::string>> commands;
  const std::vector<std::string> extract = {
      "x", input, "-C", target, "--max-size", ExtractLimit};

  switch (mode & 7) {
  case 0:
    commands.push_back({"ls", input});
    break;
  case 1:
    commands.push_back({"ls", input, "-s"});
    break;
  case 2:
    commands.push_back({"info", input});
    commands.push_back({"dump", input, "0"});
    break;
  case 3:
    commands.push_back({"cat", input});
    break;
  case 4:
    commands.push_back({"cat", input, "--", path});
    break;
  case 5:
    commands.push_back(extract);
    break;
  case 6:
    commands.push_back(extract);
    commands.back().insert(commands.back().end(), {"--", path});
    break;
  default:
    commands.push_back(extract);
    commands.push_back(extract);
    commands.back().push_back("-f");
    break;
  }

  for (std::vector<std::string> &args : commands) {
    // The options before "--", which ends them.
    std::vector<std::string>::iterator end = args.end();

    for (std::vector<std::string>::iterator i = args.begin(); i != args.end();
         ++i) {
      if (*i == "--") {
        end = i;
        break;
      }
    }

    args.insert(end, options.begin(), options.end());
    runTool(args);
  }

  // "x" wrote nothing next to its directory and did not replace the input.
  std::vector<std::string> names;

  if (!util::listDirectory(Scratch, names))
    __builtin_trap();

  for (const std::string &name : names) {
    if (name != "input" && name != "out")
      __builtin_trap();
  }

  util::Bytes copy;

  if (!util::readFile(input, copy) ||
      copy != util::Bytes(data + start, data + size))
    __builtin_trap();

  removeOutput(target);
  return 0;
}
