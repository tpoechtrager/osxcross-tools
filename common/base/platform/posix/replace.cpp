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

// What the replacement of a file needs: a new file like the old one, and
// signals that wait until the files are in place.

#include "common/base/platform/directory.h"
#include "common/base/platform/platform.h"

#include <cerrno>
#include <csignal>
#include <cstring>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <copyfile.h>
#include <sys/xattr.h>
#elif defined(__linux__)
#include <sys/xattr.h>
#elif defined(__FreeBSD__)
#include <sys/acl.h>
#include <sys/extattr.h>
#endif

namespace platform {

namespace {

#if defined(__APPLE__) || defined(__linux__) || defined(__FreeBSD__)

ssize_t listAttributes(int fd, char *names, size_t size) {
#if defined(__APPLE__)
  return flistxattr(fd, names, size, 0);
#elif defined(__linux__)
  return flistxattr(fd, names, size);
#else
  return extattr_list_fd(fd, EXTATTR_NAMESPACE_USER, names, size);
#endif
}

ssize_t readAttribute(int fd, const std::string &name, void *data,
                      size_t size) {
#if defined(__APPLE__)
  return fgetxattr(fd, name.c_str(), data, size, 0, 0);
#elif defined(__linux__)
  return fgetxattr(fd, name.c_str(), data, size);
#else
  return extattr_get_fd(fd, EXTATTR_NAMESPACE_USER, name.c_str(), data, size);
#endif
}

bool writeAttribute(int fd, const std::string &name, const void *data,
                    size_t size) {
#if defined(__APPLE__)
  return !fsetxattr(fd, name.c_str(), data, size, 0, 0);
#elif defined(__linux__)
  return !fsetxattr(fd, name.c_str(), data, size, 0);
#else
  return extattr_set_fd(fd, EXTATTR_NAMESPACE_USER, name.c_str(), data,
                        size) == static_cast<ssize_t>(size);
#endif
}

#ifdef __linux__
const char AttributePrefix[] = "user.";
const int MissingAttribute = ENODATA;
#else
const char AttributePrefix[] = "";
const int MissingAttribute = ENOATTR;
#endif

std::vector<std::string> splitNames(const std::vector<char> &list) {
  std::vector<std::string> names;
  size_t pos = 0;

  while (pos < list.size()) {
#ifdef __FreeBSD__
    // A byte with the length before each name, and no NUL after it.
    const size_t length = static_cast<unsigned char>(list[pos++]);
    const size_t end = pos + length;

    if (end > list.size())
      break;
#else
    const char *start = list.data() + pos;
    const void *nul = memchr(start, 0, list.size() - pos);

    if (!nul)
      break;

    const size_t length =
        static_cast<size_t>(static_cast<const char *>(nul) - start);
    const size_t end = pos + length + 1;
#endif
    names.push_back(std::string(list.data() + pos, length));
    pos = end;
  }

  return names;
}

// Whether a new file gets the attribute of the old one. com.apple.cs.* are the
// parts of a signature of a file that is not Mach-O; the new content does not
// have it. On Linux only the attributes of the user and the ACL are copied, not
// those that the system gives each file (security.*).
bool isCopied(const std::string &name) {
#ifdef __linux__
  return name == "system.posix_acl_access" ||
         (name.compare(0, 5, "user.") == 0 &&
          name.compare(0, 18, "user.com.apple.cs.") != 0);
#else
  return name.compare(0, 13, "com.apple.cs.") != 0;
#endif
}

void copyAttributes(int from, int to) {
  ssize_t size = listAttributes(from, nullptr, 0);

  if (size <= 0)
    return;

  std::vector<char> list(static_cast<size_t>(size));
  size = listAttributes(from, list.data(), list.size());

  if (size <= 0)
    return;

  list.resize(static_cast<size_t>(size));

  for (const std::string &name : splitNames(list)) {
    if (!isCopied(name))
      continue;

    const ssize_t length = readAttribute(from, name, nullptr, 0);

    if (length < 0)
      continue;

    std::vector<char> data(static_cast<size_t>(length));

    // A file system without attributes is no reason to fail.
    if (readAttribute(from, name, data.data(), data.size()) == length)
      writeAttribute(to, name, data.data(), data.size());
  }
}

#endif

// Linux has the ACL among the attributes, OpenBSD has neither.
void copyACL(int from, int to) {
#if defined(__APPLE__)
  fcopyfile(from, to, nullptr, COPYFILE_ACL);
#elif defined(__FreeBSD__)
  const acl_type_t type =
      fpathconf(from, _PC_ACL_NFS4) == 1 ? ACL_TYPE_NFS4 : ACL_TYPE_ACCESS;

  if (acl_t acl = acl_get_fd_np(from, type)) {
    acl_set_fd_np(to, acl, type);
    acl_free(acl);
  }
#else
  (void)from;
  (void)to;
#endif
}

bool setAttributes(int fd, const std::vector<Attribute> &attributes) {
#if defined(__APPLE__) || defined(__linux__) || defined(__FreeBSD__)
  for (const Attribute &item : attributes) {
    if (!writeAttribute(fd, AttributePrefix + item.name, item.data.data(),
                        item.data.size()))
      return false;
  }

  return true;
#else
  (void)fd;
  errno = ENOTSUP;
  return attributes.empty();
#endif
}

bool copyMetadata(int from, int to, const struct stat &info,
                  const std::vector<Attribute> &attributes) {
  mode_t mode = info.st_mode & 07777;

  // Only root can keep the owner of a file of somebody else. Without it,
  // setuid and setgid would give the rights of another user or group. The
  // group can still be one of the user.
  if (fchown(to, info.st_uid, info.st_gid)) {
    mode &= 01777;
    const int ignored = fchown(to, static_cast<uid_t>(-1), info.st_gid);
    (void)ignored;
  }

#if defined(__APPLE__) || defined(__linux__) || defined(__FreeBSD__)
  // Before the mode: a read-only file takes no attributes, not even from its
  // owner through a descriptor that can write.
  copyAttributes(from, to);
#endif

  if (!setAttributes(to, attributes) || fchmod(to, mode))
    return false;

  copyACL(from, to);
  return true;
}

// Without this, a new file can be empty after a crash of the system although
// its name was changed after it was written.
bool sync(int fd) {
  int result;

  do
    result = fsync(fd);
  while (result && errno == EINTR);

  // Some file systems cannot do it.
  return !result || errno == EINVAL || errno == ENOTSUP;
}

// Writes a new file and gives it the metadata of the old one, 'from' and
// 'info', or only the attributes if 'from' is -1. Then flushes it.
bool writeReplacement(FileWriter &writer, int from, const struct stat &info,
                      const std::function<bool(FileWriter &)> &content,
                      const std::vector<Attribute> &attributes) {
  const int to = static_cast<int>(writer.handle);
  return content(writer) &&
         (from < 0 ? setAttributes(to, attributes)
                   : copyMetadata(from, to, info, attributes)) &&
         sync(to);
}

// com.apple.cs.* are the signature of a file that is not Mach-O.
bool hasSignatureAttributes(int fd) {
#if defined(__APPLE__) || defined(__linux__) || defined(__FreeBSD__)
  const ssize_t size = listAttributes(fd, nullptr, 0);

  if (size <= 0)
    return false;

  std::vector<char> list(static_cast<size_t>(size));
  const ssize_t got = listAttributes(fd, list.data(), list.size());

  if (got < 0)
    return true;

  list.resize(static_cast<size_t>(got));
  const std::string prefix = std::string(AttributePrefix) + "com.apple.cs.";

  for (const std::string &name : splitNames(list)) {
    if (name.compare(0, prefix.size(), prefix) == 0)
      return true;
  }
#else
  (void)fd;
#endif
  return false;
}

// SIGPIPE is raised by a write to a closed pipe, such as that of a progress
// report that nobody reads anymore.
const int BlockedSignals[] = {SIGINT, SIGTERM, SIGHUP, SIGPIPE};

} // unnamed namespace

bool getAttribute(const std::string &path, const std::string &name,
                  std::vector<uint8_t> &data) {
#if defined(__APPLE__) || defined(__linux__) || defined(__FreeBSD__)
  const int fd =
      open(path.c_str(), O_RDONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);

  if (fd < 0)
    return false;

  const std::string stored = AttributePrefix + name;
  ssize_t size = readAttribute(fd, stored, nullptr, 0);

  if (size >= 0) {
    data.resize(static_cast<size_t>(size));

    // Without a buffer, only the size would be read again.
    if (size > 0)
      size = readAttribute(fd, stored, data.data(), data.size());
  }

  const int saved = errno;
  close(fd);
  errno = saved == MissingAttribute ? ENOENT : saved;

  if (size < 0)
    return false;

  data.resize(static_cast<size_t>(size));
  return true;
#else
  (void)path;
  (void)name;
  (void)data;
  errno = ENOTSUP;
  return false;
#endif
}

bool createReplacement(const std::string &original, const std::string &path,
                       const std::vector<uint8_t> &data,
                       const std::vector<Attribute> &attributes) {
  return createReplacement(
      original, path,
      [&data](FileWriter &writer) {
        return writer.write(data.data(), data.size());
      },
      attributes);
}

bool createReplacement(const std::string &original, const std::string &path,
                       const std::function<bool(FileWriter &)> &content,
                       const std::vector<Attribute> &attributes) {
  int from = -1;
  struct stat info;

  if (!original.empty()) {
    from = open(original.c_str(),
                O_RDONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);

    if (from < 0)
      return false;

    if (fstat(from, &info) || !S_ISREG(info.st_mode)) {
      close(from);
      errno = ENOTSUP;
      return false;
    }
  }

  FileWriter writer;

  if (!writer.create(path, from < 0 ? 0644 : 0600)) {
    const int saved = errno;

    if (from >= 0)
      close(from);

    errno = saved;
    return false;
  }

  bool ok = writeReplacement(writer, from, info, content, attributes);
  int saved = errno;

  if (!writer.close() && ok) {
    ok = false;
    saved = errno;
  }

  if (from >= 0)
    close(from);

  if (!ok)
    unlink(path.c_str());

  errno = saved;
  return ok;
}

bool fillReplacement(FileReader &original, FileWriter &writer,
                     const std::function<bool(FileWriter &)> &content) {
  const int from =
      original.isOpen() ? static_cast<int>(original.handle) : -1;
  struct stat info;
  memset(&info, 0, sizeof(info));

  if (from >= 0 && fstat(from, &info))
    return false;

  return writeReplacement(writer, from, info, content,
                          std::vector<Attribute>());
}

FileUpdater::FileUpdater() : handle(-1) {}

FileUpdater::~FileUpdater() { close(); }

bool FileUpdater::open(const std::string &path) {
  close();
  const int fd = ::open(path.c_str(), O_RDWR | O_NONBLOCK | O_NOCTTY |
                                          O_CLOEXEC);

  if (fd < 0)
    return false;

  struct stat info;
  const uid_t user = geteuid();

  if (fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_nlink != 1 ||
      (info.st_mode & (S_ISUID | S_ISGID)) ||
      (user != 0 && info.st_uid != user) || hasSignatureAttributes(fd)) {
    ::close(fd);
    errno = ENOTSUP;
    return false;
  }

  handle = fd;
  return true;
}

bool FileUpdater::openExisting(const std::string &path) {
  close();
  const int fd = ::open(path.c_str(), O_RDWR | O_NONBLOCK | O_NOCTTY |
                                          O_CLOEXEC);

  if (fd < 0)
    return false;

  struct stat info;

  if (fstat(fd, &info) || !S_ISREG(info.st_mode)) {
    ::close(fd);
    errno = ENOTSUP;
    return false;
  }

  handle = fd;
  return true;
}

void FileUpdater::close() { finish(); }

bool FileUpdater::finish() {
  if (handle == -1)
    return true;

  const int fd = static_cast<int>(handle);
  handle = -1;
  return !::close(fd);
}

bool FileUpdater::read(uint64_t offset, void *buffer, size_t size,
                       size_t &count) {
  uint8_t *out = static_cast<uint8_t *>(buffer);
  count = 0;

  while (count < size) {
    const ssize_t got = pread(static_cast<int>(handle), out + count,
                              size - count,
                              static_cast<off_t>(offset + count));

    if (got < 0) {
      if (errno == EINTR)
        continue;

      return false;
    }

    if (!got)
      break;

    count += static_cast<size_t>(got);
  }

  return true;
}

bool FileUpdater::write(uint64_t offset, const void *data, size_t size) {
  const uint8_t *in = static_cast<const uint8_t *>(data);
  size_t done = 0;

  while (done < size) {
    const ssize_t put = pwrite(static_cast<int>(handle), in + done,
                               size - done, static_cast<off_t>(offset + done));

    if (put < 0) {
      if (errno == EINTR)
        continue;

      return false;
    }

    done += static_cast<size_t>(put);
  }

  return true;
}

bool FileUpdater::resize(uint64_t size) {
  int result;

  do
    result = ftruncate(static_cast<int>(handle), static_cast<off_t>(size));
  while (result && errno == EINTR);

  return !result;
}

bool FileUpdater::sync() {
  return platform::sync(static_cast<int>(handle));
}

SignalBlock::SignalBlock() : impl(new sigset_t) {
  sigset_t blocked;
  sigemptyset(&blocked);

  for (int number : BlockedSignals)
    sigaddset(&blocked, number);

  sigprocmask(SIG_BLOCK, &blocked, static_cast<sigset_t *>(impl));
}

SignalBlock::~SignalBlock() {
  sigset_t *old = static_cast<sigset_t *>(impl);
  const int saved = errno;
  sigprocmask(SIG_SETMASK, old, nullptr);
  errno = saved;
  delete old;
}

bool SignalBlock::isPending() const {
  sigset_t pending;

  if (sigpending(&pending))
    return false;

  for (int number : BlockedSignals) {
    struct sigaction action;

    // Linux keeps a signal that is ignored, such as SIGHUP after nohup.
    if (sigismember(&pending, number) == 1 &&
        !sigaction(number, nullptr, &action) &&
        action.sa_handler != SIG_IGN)
      return true;
  }

  return false;
}

} // namespace platform
