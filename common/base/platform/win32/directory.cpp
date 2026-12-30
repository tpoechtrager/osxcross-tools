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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

// Directory for Windows: not supported.

#include "common/base/platform/directory.h"

#include <cerrno>

namespace platform {

namespace {

bool unsupported() {
  errno = ENOSYS;
  return false;
}

} // unnamed namespace

bool isValidDirectoryEntryName(const std::string &name) {
  return !name.empty() && name != "." && name != ".." &&
         name.find_first_of("/\\:") == std::string::npos &&
         name.find('\0') == std::string::npos;
}

unsigned getUmask() { return 0; }

unsigned getDescriptorLimit() { return 0; }

Directory::Directory() : handle(-1) {}
Directory::~Directory() {}
void Directory::close() {}
void Directory::swap(Directory &other) {
  const intptr_t value = handle;
  handle = other.handle;
  other.handle = value;
}

bool Directory::openRoot(const std::string &) { return unsupported(); }
bool Directory::duplicate(Directory &) const { return unsupported(); }
bool Directory::makeHardLink(const Directory &, const std::string &,
                             const std::string &) {
  return unsupported();
}
bool Directory::makeTempHardLink(const Directory &, const std::string &,
                                 std::string &) {
  return unsupported();
}
bool Directory::openChild(const std::string &, Directory &) {
  return unsupported();
}
bool Directory::makeChild(const std::string &, Directory &) {
  return unsupported();
}
bool Directory::createFile(const std::string &, FileWriter &) {
  return unsupported();
}
bool Directory::openFile(const std::string &, FileReader &) {
  return unsupported();
}
bool Directory::makeTempFile(FileWriter &, std::string &) {
  return unsupported();
}
bool Directory::makeTempSymlink(const std::string &, std::string &) {
  return unsupported();
}
bool Directory::renameEntry(const std::string &, const std::string &) {
  return unsupported();
}
bool Directory::listNames(std::vector<std::string> &, uint64_t) const {
  return unsupported();
}
bool Directory::getIdentity(uint64_t &, uint64_t &) const {
  return unsupported();
}
bool Directory::makeSymlink(const std::string &, const std::string &) {
  return unsupported();
}
bool Directory::getInfo(const std::string &, FileInfo &) const {
  return unsupported();
}
bool Directory::readSymlink(const std::string &, std::string &) const {
  return unsupported();
}
bool Directory::removeFile(const std::string &) { return unsupported(); }
bool Directory::removeDirectory(const std::string &) {
  return unsupported();
}
bool Directory::isEmpty(bool &) const { return unsupported(); }
bool Directory::setMode(unsigned, bool) { return unsupported(); }
bool Directory::setModificationTime(int64_t, uint32_t) {
  return unsupported();
}
bool Directory::setSymlinkModificationTime(const std::string &, int64_t,
                                           uint32_t) {
  return unsupported();
}

bool Directory::setOwner(uint32_t, uint32_t) { return unsupported(); }
bool Directory::setSymlinkOwner(const std::string &, uint32_t, uint32_t) {
  return unsupported();
}
bool setFileOwner(FileWriter &, uint32_t, uint32_t) { return unsupported(); }
bool fillReplacement(FileReader &, FileWriter &,
                     const std::function<bool(FileWriter &)> &) {
  return unsupported();
}
bool setFileMode(FileWriter &, unsigned, bool) { return unsupported(); }
bool setFileModificationTime(FileWriter &, int64_t, uint32_t) {
  return unsupported();
}
bool setFileModificationTime(FileReader &, int64_t, uint32_t) {
  return unsupported();
}

} // namespace platform
