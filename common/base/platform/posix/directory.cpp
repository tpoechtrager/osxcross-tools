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

// Directory for POSIX systems.

#include "common/base/platform/directory.h"
#include "common/base/platform/posix/native.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>

#include <dirent.h>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

namespace platform {

namespace {

// The flags of every descriptor of a directory that is opened here.
const int DirectoryFlags =
    O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;

int fd(const Directory &directory) {
  return static_cast<int>(directory.handle);
}

// The umask can only be read by setting it. The mask is the process's, so
// this is not for a program in which another thread creates files at the
// same time.
mode_t readUmask() {
  const mode_t old = umask(0);
  umask(old);
  return old;
}

struct timespec makeTime(int64_t seconds, uint32_t nanoseconds) {
  struct timespec time;
  time.tv_sec = static_cast<time_t>(seconds);
  time.tv_nsec = static_cast<long>(nanoseconds);
  return time;
}

// False with EINVAL if 'seconds' does not fit in a time_t (32 bit systems).
bool timeFits(int64_t seconds, uint32_t nanoseconds) {
  if (nanoseconds >= 1000000000u ||
      static_cast<int64_t>(static_cast<time_t>(seconds)) != seconds) {
    errno = EINVAL;
    return false;
  }

  return true;
}

// Lifts the umask for the lifetime of the object, so that something that is
// created gets the mode that was asked for. Does nothing if the umask of the
// process (see getUmask()) removes none of the bits of 'mode'.
class UmaskLift {
public:
  explicit UmaskLift(mode_t mode)
      : lifted((getUmask() & mode) != 0), old(lifted ? umask(0) : 0) {}

  ~UmaskLift() {
    if (lifted)
      umask(old);
  }

private:
  bool lifted;
  mode_t old;
};

bool openDescriptor(int parent, const char *name, int flags, mode_t mode,
                    int &result) {
  int descriptor;

  do
    descriptor = openat(parent, name, flags, mode);
  while (descriptor < 0 && errno == EINTR);

  if (descriptor < 0)
    return false;

  result = descriptor;
  return true;
}

// A temporary name: ".xc-unpack-" and 16 random hex digits. False with the
// error of the random number generator.
bool randomTempName(std::string &name) {
  uint8_t bytes[8];
  char text[32];

  if (!getRandomBytes(bytes, sizeof(bytes))) {
    errno = EIO;
    return false;
  }

  snprintf(text, sizeof(text), ".xc-unpack-%02x%02x%02x%02x%02x%02x%02x%02x",
           bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5],
           bytes[6], bytes[7]);
  name = text;
  return true;
}

// How many temporary names are tried before the call gives up.
const int TempNameTries = 100;

} // unnamed namespace

bool isValidDirectoryEntryName(const std::string &name) {
  return !name.empty() && name != "." && name != ".." &&
         name.find('/') == std::string::npos &&
         name.find('\0') == std::string::npos;
}

unsigned getUmask() {
  static const unsigned Mask = static_cast<unsigned>(readUmask());
  return Mask;
}

unsigned getDescriptorLimit() {
  struct rlimit limit;

  if (getrlimit(RLIMIT_NOFILE, &limit) != 0)
    return 0;

  // RLIM_INFINITY is the largest value of the type.
  return static_cast<unsigned>(
      std::min<uint64_t>(static_cast<uint64_t>(limit.rlim_cur), 1u << 20));
}

Directory::Directory() : handle(-1) {}

Directory::~Directory() { close(); }

void Directory::close() {
  if (handle != -1) {
    // The descriptor is gone after close(), also after EINTR.
    ::close(fd(*this));
    handle = -1;
  }
}

void Directory::swap(Directory &other) {
  const intptr_t value = handle;
  handle = other.handle;
  other.handle = value;
}

bool Directory::openRoot(const std::string &path) {
  close();

  if (path.empty() || path.find('\0') != std::string::npos) {
    errno = path.empty() ? ENOENT : EINVAL;
    return false;
  }

  int descriptor;

  if (!openDescriptor(AT_FDCWD, path.c_str(), DirectoryFlags, 0, descriptor))
    return false;

  handle = descriptor;
  getUmask();
  return true;
}

bool Directory::duplicate(Directory &other) const {
  if (!isOpen() || &other == this) {
    errno = isOpen() ? EINVAL : EBADF;
    return false;
  }

  const int copy = fcntl(fd(*this), F_DUPFD_CLOEXEC, 0);

  if (copy < 0)
    return false;

  other.close();
  other.handle = copy;
  return true;
}

bool Directory::openChild(const std::string &name, Directory &child) {
  if (!isOpen() || &child == this || !isValidDirectoryEntryName(name)) {
    errno = isOpen() ? EINVAL : EBADF;
    return false;
  }

  int descriptor;

  if (!openDescriptor(fd(*this), name.c_str(), DirectoryFlags, 0, descriptor))
    return false;

  child.close();
  child.handle = descriptor;
  return true;
}

bool Directory::makeChild(const std::string &name, Directory &child) {
  if (!isOpen() || &child == this || !isValidDirectoryEntryName(name)) {
    errno = isOpen() ? EINVAL : EBADF;
    return false;
  }

  // With a umask that removes bits of 0700 the new directory could not be
  // entered, so the mask is lifted for the call.
  {
    const UmaskLift lift(0700);

    if (mkdirat(fd(*this), name.c_str(), 0700) != 0)
      return false;
  }

  return openChild(name, child);
}

bool Directory::createFile(const std::string &name, FileWriter &writer) {
  if (!isOpen() || !isValidDirectoryEntryName(name)) {
    errno = isOpen() ? EINVAL : EBADF;
    return false;
  }

  writer.close();
  int descriptor;
  // The same for the file: it is read again to make copies.
  const UmaskLift lift(0600);

  if (!openDescriptor(fd(*this), name.c_str(),
                      O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
                      0600, descriptor))
    return false;

  writer.handle = descriptor;
  writer.written = 0;
  return true;
}

bool Directory::makeTempFile(FileWriter &writer, std::string &name) {
  if (!isOpen()) {
    errno = EBADF;
    return false;
  }

  for (int i = 0; i < TempNameTries; i++) {
    std::string candidate;

    if (!randomTempName(candidate))
      return false;

    if (createFile(candidate, writer)) {
      name = candidate;
      return true;
    }

    if (errno != EEXIST)
      return false;
  }

  errno = EEXIST;
  return false;
}

bool Directory::openFile(const std::string &name, FileReader &reader) {
  if (!isOpen() || !isValidDirectoryEntryName(name)) {
    errno = isOpen() ? EINVAL : EBADF;
    return false;
  }

  int descriptor;

  if (!openDescriptor(fd(*this), name.c_str(),
                      O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0,
                      descriptor))
    return false;

  struct stat st;

  const bool known = fstat(descriptor, &st) == 0;

  if (!known || !S_ISREG(st.st_mode)) {
    const int error = known ? EINVAL : errno;
    ::close(descriptor);
    errno = error;
    return false;
  }

  reader.close();
  reader.handle = descriptor;
  reader.size = static_cast<uint64_t>(st.st_size);
  return true;
}

bool Directory::makeSymlink(const std::string &target,
                            const std::string &name) {
  if (!isOpen() || !isValidDirectoryEntryName(name) ||
      target.find('\0') != std::string::npos) {
    errno = isOpen() ? EINVAL : EBADF;
    return false;
  }

  return symlinkat(target.c_str(), fd(*this), name.c_str()) == 0;
}

bool Directory::makeTempSymlink(const std::string &target,
                                std::string &name) {
  if (!isOpen()) {
    errno = EBADF;
    return false;
  }

  for (int i = 0; i < TempNameTries; i++) {
    std::string candidate;

    if (!randomTempName(candidate))
      return false;

    if (makeSymlink(target, candidate)) {
      name = candidate;
      return true;
    }

    if (errno != EEXIST)
      return false;
  }

  errno = EEXIST;
  return false;
}

bool Directory::makeHardLink(const Directory &from, const std::string &source,
                             const std::string &name) {
  if (!isOpen() || !from.isOpen() || !isValidDirectoryEntryName(source) ||
      !isValidDirectoryEntryName(name)) {
    errno = isOpen() && from.isOpen() ? EINVAL : EBADF;
    return false;
  }

  // Without AT_SYMLINK_FOLLOW a symbolic link is not followed.
  return linkat(fd(from), source.c_str(), fd(*this), name.c_str(), 0) == 0;
}

bool Directory::makeTempHardLink(const Directory &from,
                                 const std::string &source,
                                 std::string &name) {
  if (!isOpen()) {
    errno = EBADF;
    return false;
  }

  for (int i = 0; i < TempNameTries; i++) {
    std::string candidate;

    if (!randomTempName(candidate))
      return false;

    if (makeHardLink(from, source, candidate)) {
      name = candidate;
      return true;
    }

    if (errno != EEXIST)
      return false;
  }

  errno = EEXIST;
  return false;
}

bool Directory::renameEntry(const std::string &from, const std::string &to) {
  if (!isOpen() || !isValidDirectoryEntryName(from) ||
      !isValidDirectoryEntryName(to)) {
    errno = isOpen() ? EINVAL : EBADF;
    return false;
  }

  return renameat(fd(*this), from.c_str(), fd(*this), to.c_str()) == 0;
}

bool Directory::listNames(std::vector<std::string> &names,
                          uint64_t maxBytes) const {
  if (!isOpen()) {
    errno = EBADF;
    return false;
  }

  const int copy = dup(fd(*this));

  if (copy < 0)
    return false;

  DIR *dir = fdopendir(copy);

  if (dir == nullptr) {
    const int error = errno;
    ::close(copy);
    errno = error;
    return false;
  }

  // The offset is shared with the descriptor that was duplicated.
  rewinddir(dir);
  std::vector<std::string> result;
  uint64_t used = 0;
  int error = 0;
  errno = 0;

  while (const struct dirent *entry = readdir(dir)) {
    if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
      continue;

    const size_t length = strlen(entry->d_name);
    used += length + 64;

    if (used > maxBytes) {
      error = EFBIG;
      break;
    }

    result.push_back(std::string(entry->d_name, length));
  }

  if (error == 0)
    error = errno;

  closedir(dir);

  if (error != 0) {
    errno = error;
    return false;
  }

  std::sort(result.begin(), result.end());
  names.swap(result);
  return true;
}

bool Directory::getIdentity(uint64_t &device, uint64_t &file) const {
  struct stat st;

  if (!isOpen()) {
    errno = EBADF;
    return false;
  }

  if (fstat(fd(*this), &st) != 0)
    return false;

  device = static_cast<uint64_t>(st.st_dev);
  file = static_cast<uint64_t>(st.st_ino);
  return true;
}

bool Directory::getInfo(const std::string &name, FileInfo &info) const {
  if (!isOpen() || !isValidDirectoryEntryName(name)) {
    errno = isOpen() ? EINVAL : EBADF;
    return false;
  }

  struct stat st;

  if (fstatat(fd(*this), name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0)
    return false;

  info.type = S_ISREG(st.st_mode)    ? FILE_REGULAR
              : S_ISDIR(st.st_mode)  ? FILE_DIRECTORY
              : S_ISLNK(st.st_mode)  ? FILE_SYMLINK
                                     : FILE_OTHER;
  info.size = static_cast<uint64_t>(st.st_size);
  info.mode = st.st_mode & 07777;
  info.device = static_cast<uint64_t>(st.st_dev);
  info.file = static_cast<uint64_t>(st.st_ino);
  info.linkCount = static_cast<unsigned>(st.st_nlink);
  info.user = static_cast<uint32_t>(st.st_uid);
  info.group = static_cast<uint32_t>(st.st_gid);
  info.modificationTime = posix::getModificationTime(st);
  return true;
}

bool Directory::readSymlink(const std::string &name,
                            std::string &target) const {
  if (!isOpen() || !isValidDirectoryEntryName(name)) {
    errno = isOpen() ? EINVAL : EBADF;
    return false;
  }

  const size_t maxTarget = 65536;
  std::vector<char> buffer(maxTarget + 1);
  const ssize_t length =
      readlinkat(fd(*this), name.c_str(), buffer.data(), buffer.size());

  if (length < 0)
    return false;

  if (static_cast<size_t>(length) > maxTarget) {
    errno = ENAMETOOLONG;
    return false;
  }

  target.assign(buffer.data(), static_cast<size_t>(length));
  return true;
}

bool Directory::removeFile(const std::string &name) {
  if (!isOpen() || !isValidDirectoryEntryName(name)) {
    errno = isOpen() ? EINVAL : EBADF;
    return false;
  }

  return unlinkat(fd(*this), name.c_str(), 0) == 0;
}

bool Directory::removeDirectory(const std::string &name) {
  if (!isOpen() || !isValidDirectoryEntryName(name)) {
    errno = isOpen() ? EINVAL : EBADF;
    return false;
  }

  return unlinkat(fd(*this), name.c_str(), AT_REMOVEDIR) == 0;
}

bool Directory::isEmpty(bool &empty) const {
  if (!isOpen()) {
    errno = EBADF;
    return false;
  }

  const int copy = dup(fd(*this));

  if (copy < 0)
    return false;

  DIR *dir = fdopendir(copy);

  if (dir == nullptr) {
    const int error = errno;
    ::close(copy);
    errno = error;
    return false;
  }

  // The offset is shared with the descriptor that was duplicated.
  rewinddir(dir);
  empty = true;
  errno = 0;

  while (const struct dirent *entry = readdir(dir)) {
    if (strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0) {
      empty = false;
      break;
    }
  }

  const int error = errno;
  closedir(dir);

  if (error != 0) {
    errno = error;
    return false;
  }

  return true;
}

bool Directory::setMode(unsigned mode, bool applyUmask) {
  if (!isOpen()) {
    errno = EBADF;
    return false;
  }

  const unsigned mask = applyUmask ? getUmask() : 0;
  return fchmod(fd(*this), static_cast<mode_t>(mode & 0777 & ~mask)) == 0;
}

bool Directory::setModificationTime(int64_t seconds, uint32_t nanoseconds) {
  if (!isOpen()) {
    errno = EBADF;
    return false;
  }

  if (!timeFits(seconds, nanoseconds))
    return false;

  struct timespec times[2];
  times[0].tv_sec = 0;
  times[0].tv_nsec = UTIME_OMIT;
  times[1] = makeTime(seconds, nanoseconds);
  return futimens(fd(*this), times) == 0;
}

bool Directory::setSymlinkModificationTime(const std::string &name,
                                           int64_t seconds,
                                           uint32_t nanoseconds) {
  if (!isOpen() || !isValidDirectoryEntryName(name)) {
    errno = isOpen() ? EINVAL : EBADF;
    return false;
  }

  if (!timeFits(seconds, nanoseconds))
    return false;

  struct timespec times[2];
  times[0].tv_sec = 0;
  times[0].tv_nsec = UTIME_OMIT;
  times[1] = makeTime(seconds, nanoseconds);
  return utimensat(fd(*this), name.c_str(), times, AT_SYMLINK_NOFOLLOW) == 0;
}

bool Directory::setOwner(uint32_t user, uint32_t group) {
  if (!isOpen()) {
    errno = EBADF;
    return false;
  }

  return fchown(fd(*this), static_cast<uid_t>(user),
                static_cast<gid_t>(group)) == 0;
}

bool Directory::setSymlinkOwner(const std::string &name, uint32_t user,
                                uint32_t group) {
  if (!isOpen() || !isValidDirectoryEntryName(name)) {
    errno = isOpen() ? EINVAL : EBADF;
    return false;
  }

  return fchownat(fd(*this), name.c_str(), static_cast<uid_t>(user),
                  static_cast<gid_t>(group), AT_SYMLINK_NOFOLLOW) == 0;
}

bool setFileOwner(FileWriter &writer, uint32_t user, uint32_t group) {
  if (!writer.isOpen()) {
    errno = EBADF;
    return false;
  }

  return fchown(static_cast<int>(writer.handle), static_cast<uid_t>(user),
                static_cast<gid_t>(group)) == 0;
}

bool setFileMode(FileWriter &writer, unsigned mode, bool applyUmask) {
  if (!writer.isOpen()) {
    errno = EBADF;
    return false;
  }

  const unsigned mask = applyUmask ? getUmask() : 0;
  return fchmod(static_cast<int>(writer.handle),
                static_cast<mode_t>(mode & 0777 & ~mask)) == 0;
}

namespace {

bool setOpenTime(intptr_t handle, int64_t seconds, uint32_t nanoseconds) {
  if (handle == -1) {
    errno = EBADF;
    return false;
  }

  if (!timeFits(seconds, nanoseconds))
    return false;

  struct timespec times[2];
  times[0].tv_sec = 0;
  times[0].tv_nsec = UTIME_OMIT;
  times[1] = makeTime(seconds, nanoseconds);
  return futimens(static_cast<int>(handle), times) == 0;
}

} // unnamed namespace

bool setFileModificationTime(FileWriter &writer, int64_t seconds,
                             uint32_t nanoseconds) {
  return setOpenTime(writer.handle, seconds, nanoseconds);
}

bool setFileModificationTime(FileReader &reader, int64_t seconds,
                             uint32_t nanoseconds) {
  return setOpenTime(reader.handle, seconds, nanoseconds);
}

} // namespace platform
