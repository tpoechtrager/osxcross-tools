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

#include "common/base/platform/platform.h"
#include "common/base/util/civil-time.h"
#include "common/base/platform/posix/native.h"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __linux__
#include <sys/syscall.h>
#endif

// stat() fails with EOVERFLOW for files above 2 GiB if off_t has 32 bits
// (LARGEFILE_FLAGS in common/sources.mk).
static_assert(sizeof(off_t) >= 8, "build with -D_FILE_OFFSET_BITS=64");

namespace platform {

namespace {

bool writeAll(int fd, const uint8_t *data, size_t size) {
  size_t done = 0;

  while (done < size) {
    const ssize_t written = write(fd, data + done, size - done);

    if (written < 0) {
      if (errno == EINTR)
        continue;

      return false;
    }

    done += static_cast<size_t>(written);
  }

  return true;
}

// Reads up to the end of the file and closes it.
bool readAll(int fd, std::vector<uint8_t> &data) {
  struct stat st;
  std::vector<uint8_t> result;

  // Size the buffer from the file size to avoid regrowing it. One more byte
  // leaves room for the read that returns EOF. The file may change while it
  // is read, so the loop still reads until EOF.
  if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0)
    result.resize(static_cast<size_t>(st.st_size) + 1);

  size_t used = 0;

  for (;;) {
    if (used == result.size())
      result.resize(used + 65536);

    const ssize_t count = read(fd, result.data() + used, result.size() - used);

    if (count < 0) {
      if (errno == EINTR)
        continue;

      const int saved = errno;
      close(fd);
      errno = saved;
      return false;
    }

    if (count == 0)
      break;

    used += static_cast<size_t>(count);
  }

  result.resize(used);
  close(fd);
  data.swap(result);
  return true;
}

} // unnamed namespace

bool getFileInfo(const std::string &path, bool followLinks, FileInfo &info) {
  struct stat st;

  if (followLinks ? stat(path.c_str(), &st) : lstat(path.c_str(), &st))
    return false;

  posix::describeFile(st, info);
  return true;
}

bool hasFileModes() { return true; }

bool listDirectory(const std::string &path,
                   std::vector<DirectoryEntry> &entries) {
  return listDirectory(path, entries, SIZE_MAX) == LIST_OK;
}

ListResult listDirectory(const std::string &path,
                         std::vector<DirectoryEntry> &entries, size_t limit) {
  DIR *dir = opendir(path.c_str());

  if (!dir)
    return LIST_FAILED;

  std::vector<DirectoryEntry> result;

  for (;;) {
    errno = 0;
    const dirent *entry = readdir(dir);

    if (!entry)
      break;

    const std::string name = entry->d_name;

    if (name == "." || name == "..")
      continue;

    if (result.size() >= limit) {
      closedir(dir);
      return LIST_TOO_MANY;
    }

    DirectoryEntry item;
    item.name = name;
    item.type = FILE_NONE;

    switch (entry->d_type) {
    case DT_REG:
      item.type = FILE_REGULAR;
      break;
    case DT_DIR:
      item.type = FILE_DIRECTORY;
      break;
    case DT_LNK:
      item.type = FILE_SYMLINK;
      break;
    default: {
      // DT_UNKNOWN on some file systems, or a type without a name here.
      FileInfo info;

      if (getFileInfo(path + "/" + name, false, info))
        item.type = info.type;
    }
    }

    result.push_back(item);
  }

  // At the end of the directory, errno does not change.
  const int error = errno;
  closedir(dir);

  if (error) {
    errno = error;
    return LIST_FAILED;
  }

  std::sort(result.begin(), result.end(),
            [](const DirectoryEntry &a, const DirectoryEntry &b) {
              return a.name < b.name;
            });
  entries.swap(result);
  return LIST_OK;
}

bool readFile(const std::string &path, std::vector<uint8_t> &data) {
  const int fd = open(path.c_str(), O_RDONLY);
  return fd >= 0 && readAll(fd, data);
}

bool readStandardInput(std::vector<uint8_t> &data) {
  const int fd = dup(STDIN_FILENO);
  return fd >= 0 && readAll(fd, data);
}

bool readRegularFile(const std::string &path, std::vector<uint8_t> &data) {
  // Without O_NONBLOCK, open() waits for a writer of a FIFO. The flag has no
  // effect on regular files.
  const int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_NOCTTY);

  if (fd < 0)
    return false;

  struct stat st;
  const bool known = !fstat(fd, &st);

  if (known && S_ISREG(st.st_mode))
    return readAll(fd, data);

  const int saved =
      !known ? errno : S_ISDIR(st.st_mode) ? EISDIR : ENOTSUP;
  close(fd);
  errno = saved;
  return false;
}

bool readRegularFileStart(const std::string &path, std::vector<uint8_t> &data,
                          size_t count, bool followLinks) {
  const int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_NOCTTY |
                                        (followLinks ? 0 : O_NOFOLLOW));

  if (fd < 0)
    return false;

  struct stat st;
  const bool known = !fstat(fd, &st);

  if (!known || !S_ISREG(st.st_mode)) {
    const int saved =
        !known ? errno : S_ISDIR(st.st_mode) ? EISDIR : ENOTSUP;
    close(fd);
    errno = saved;
    return false;
  }

  std::vector<uint8_t> result;
  size_t used = 0;

  // The buffer grows with what is read, not with what 'count' allows.
  while (used < count) {
    if (used == result.size())
      result.resize(used + std::min<size_t>(count - used,
                                            used ? used : 65536));

    const ssize_t got = read(fd, result.data() + used, result.size() - used);

    if (got < 0) {
      if (errno == EINTR)
        continue;

      const int saved = errno;
      close(fd);
      errno = saved;
      return false;
    }

    if (got == 0)
      break;

    used += static_cast<size_t>(got);
  }

  close(fd);
  result.resize(used);
  data.swap(result);
  return true;
}

bool writeFile(const std::string &path, const std::vector<uint8_t> &data,
               bool append) {
  if (path == "-")
    return writeAll(STDOUT_FILENO, data.data(), data.size());

  const int flags = O_WRONLY | O_CREAT | (append ? O_APPEND : O_TRUNC);
  const int fd = open(path.c_str(), flags, 0644);

  if (fd < 0)
    return false;

  const bool ok = writeAll(fd, data.data(), data.size());
  const int saved = errno;

  if (close(fd) && ok)
    return false;

  errno = saved;
  return ok;
}

bool copyFile(const std::string &from, const std::string &to,
              unsigned mode) {
  const int in = open(from.c_str(), O_RDONLY);

  if (in < 0)
    return false;

  const int out = open(to.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);

  if (out < 0) {
    const int saved = errno;
    close(in);
    errno = saved;
    return false;
  }

  bool ok = true;
  std::vector<uint8_t> buffer(65536);
  ssize_t count;

  while (ok && (count = read(in, buffer.data(), buffer.size())) != 0) {
    if (count < 0) {
      ok = errno == EINTR;
      continue;
    }

    ok = writeAll(out, buffer.data(), static_cast<size_t>(count));
  }

  const int saved = errno;
  close(in);
  ok = !fchmod(out, static_cast<mode_t>(mode)) && ok;
  ok = !close(out) && ok;
  errno = saved;
  return ok;
}

bool createPrivateTemporaryFile(FileUpdater &file) {
  std::string directory;

  if (!getEnvironment("TMPDIR", directory) || directory.empty())
    directory = "/tmp";

  for (int i = 0; i < 100; i++) {
    uint8_t bytes[8];

    if (!getRandomBytes(bytes, sizeof(bytes))) {
      errno = EIO;
      return false;
    }

    char name[32];
    snprintf(name, sizeof(name), "/.tmp-%02x%02x%02x%02x%02x%02x%02x%02x",
             bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5],
             bytes[6], bytes[7]);
    const std::string path = directory + name;
    const int descriptor = open(path.c_str(),
                                O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);

    if (descriptor < 0) {
      if (errno == EEXIST)
        continue;

      return false;
    }

    if (unlink(path.c_str()) != 0) {
      const int error = errno;
      close(descriptor);
      errno = error;
      return false;
    }

    file.close();
    file.handle = descriptor;
    return true;
  }

  errno = EEXIST;
  return false;
}

bool makeDirectory(const std::string &path, unsigned mode) {
  return !mkdir(path.c_str(), static_cast<mode_t>(mode));
}

bool renameFile(const std::string &from, const std::string &to) {
  return !rename(from.c_str(), to.c_str());
}

bool renameFileOver(const std::string &from, const std::string &to) {
  return !rename(from.c_str(), to.c_str());
}

bool renameFileNew(const std::string &from, const std::string &to) {
  // link() never replaces.
  if (!link(from.c_str(), to.c_str())) {
    // If this fails, the file keeps its old name too.
    unlink(from.c_str());
    return true;
  }

  if (errno == EEXIST)
    return false;

#if defined(__linux__) && defined(SYS_renameat2)
  // 1 is RENAME_NOREPLACE, which older C libraries do not declare.
  if (!syscall(SYS_renameat2, AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(),
               1u))
    return true;

  if (errno == EEXIST)
    return false;
#elif defined(__APPLE__) && defined(RENAME_EXCL) &&                           \
    __MAC_OS_X_VERSION_MIN_REQUIRED >= 101200
  if (!renamex_np(from.c_str(), to.c_str(), RENAME_EXCL))
    return true;

  if (errno == EEXIST)
    return false;
#endif

  // Neither is there: two steps.
  struct stat info;

  if (!lstat(to.c_str(), &info)) {
    errno = EEXIST;
    return false;
  }

  return errno == ENOENT && !rename(from.c_str(), to.c_str());
}

bool makeHardLink(const std::string &from, const std::string &to) {
  return !link(from.c_str(), to.c_str());
}

bool removeFile(const std::string &path) { return !unlink(path.c_str()); }

bool removeDirectory(const std::string &path) { return !rmdir(path.c_str()); }

bool readLink(const std::string &path, std::string &target) {
  std::vector<char> buffer(PATH_MAX + 1);
  const ssize_t length = readlink(path.c_str(), buffer.data(), PATH_MAX);

  if (length < 0)
    return false;

  target.assign(buffer.data(), static_cast<size_t>(length));
  return true;
}

bool makeSymlink(const std::string &target, const std::string &path) {
  return !symlink(target.c_str(), path.c_str());
}

bool setMode(const std::string &path, unsigned mode) {
  return !chmod(path.c_str(), static_cast<mode_t>(mode));
}

bool touchFile(const std::string &path) {
  return !utimensat(AT_FDCWD, path.c_str(), nullptr, 0);
}

std::string getRealPath(const std::string &path) {
  char *resolved = realpath(path.c_str(), nullptr);

  if (!resolved)
    return path;

  const std::string result = resolved;
  free(resolved);
  return result;
}

std::string getAbsolutePath(const std::string &path) {
  std::string full = path;

  if (!isAbsolutePath(path)) {
    std::vector<char> buffer(PATH_MAX);

    while (getcwd(buffer.data(), buffer.size()) == nullptr) {
      if (errno != ERANGE)
        return path;

      buffer.resize(buffer.size() * 2);
    }

    full = std::string(buffer.data()) + "/" + path;
  }

  std::vector<std::string> parts;
  size_t pos = 1;

  while (pos <= full.size()) {
    size_t end = full.find('/', pos);

    if (end == std::string::npos)
      end = full.size();

    const std::string name = full.substr(pos, end - pos);

    if (name == "..") {
      if (!parts.empty())
        parts.pop_back();
    } else if (!name.empty() && name != ".") {
      parts.push_back(name);
    }

    pos = end + 1;
  }

  std::string result;

  for (const std::string &name : parts)
    result += "/" + name;

  return result.empty() ? "/" : result;
}

namespace posix {

int64_t getModificationTime(const struct stat &st) {
#ifdef __APPLE__
  const struct timespec &modified = st.st_mtimespec;
#else
  const struct timespec &modified = st.st_mtim;
#endif
  return util::getNanosecondTime(static_cast<int64_t>(modified.tv_sec),
                                 static_cast<uint32_t>(modified.tv_nsec));
}

void describeFile(const struct stat &st, FileInfo &info) {
  info.type = S_ISREG(st.st_mode)   ? FILE_REGULAR
              : S_ISDIR(st.st_mode) ? FILE_DIRECTORY
              : S_ISLNK(st.st_mode) ? FILE_SYMLINK
                                    : FILE_OTHER;
  info.size = static_cast<uint64_t>(st.st_size);
  info.modificationTime = getModificationTime(st);
  info.mode = st.st_mode & 07777;
  info.device = static_cast<uint64_t>(st.st_dev);
  info.file = static_cast<uint64_t>(st.st_ino);
  info.linkCount = static_cast<unsigned>(st.st_nlink);
  info.user = static_cast<uint32_t>(st.st_uid);
  info.group = static_cast<uint32_t>(st.st_gid);
}

} // namespace posix

} // namespace platform
