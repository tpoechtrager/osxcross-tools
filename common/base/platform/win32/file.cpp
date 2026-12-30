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
#include "common/base/platform/win32/native.h"

#include <algorithm>
#include <cerrno>
#include <limits>
#include <set>
#include <vector>

#include <winioctl.h>

#include "common/base/platform/windows-path.h"

// The structure of a reparse point of a symbolic link, from ntifs.h.
namespace {

const DWORD TagMountPoint = 0xa0000003;
const DWORD TagSymlink = 0xa000000c;
const DWORD TagLxSymlink = 0xa000001d;
const DWORD FlagRelative = 1;

struct ReparseBuffer {
  DWORD tag;
  WORD dataLength;
  WORD reserved;
  union {
    struct {
      WORD substituteOffset;
      WORD substituteLength;
      WORD printOffset;
      WORD printLength;
      DWORD flags;
      WCHAR names[1];
    } symlink;
    struct {
      WORD substituteOffset;
      WORD substituteLength;
      WORD printOffset;
      WORD printLength;
      WCHAR names[1];
    } mountPoint;
    struct {
      DWORD version;
      BYTE target[1];
    } lxSymlink;
  };
};

const size_t ReparseHeaderSize = 8;
const int MaxLinkExpansions = 40;

} // unnamed namespace

namespace platform {

namespace {

using win32::fail;
using win32::toNativePath;

// The directory entries and the attribute tag of a file say what a
// reparse point is.
bool isLinkTag(DWORD tag) {
  return tag == TagSymlink || tag == TagMountPoint || tag == TagLxSymlink;
}

FileType getType(DWORD attributes, DWORD tag) {
  if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) && isLinkTag(tag))
    return FILE_SYMLINK;

  return attributes & FILE_ATTRIBUTE_DIRECTORY ? FILE_DIRECTORY
                                               : FILE_REGULAR;
}

// What stands for the permission bits.
unsigned getMode(DWORD attributes, const std::string &name) {
  if (attributes & FILE_ATTRIBUTE_DIRECTORY)
    return attributes & FILE_ATTRIBUTE_READONLY ? 0555 : 0755;

  std::string lower;

  for (char c : name)
    lower += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;

  const size_t dot = lower.rfind('.');
  const std::string extension =
      dot == std::string::npos ? std::string() : lower.substr(dot);
  const bool executable = extension == ".exe" || extension == ".bat" ||
                          extension == ".cmd" || extension == ".com";
  const unsigned read = executable ? 0555 : 0444;
  return attributes & FILE_ATTRIBUTE_READONLY ? read : (read | 0200);
}

int64_t getUnixTime(const FILETIME &time) {
  const uint64_t ticks = (static_cast<uint64_t>(time.dwHighDateTime) << 32) |
                         time.dwLowDateTime;
  // 100 ns since 1601-01-01 to ns since 1970-01-01, clamped to the range of
  // int64_t (the years 1677 to 2262).
  const int64_t offset = 116444736000000000LL;
  const int64_t max = std::numeric_limits<int64_t>::max();
  const int64_t min = std::numeric_limits<int64_t>::min();

  if (ticks > static_cast<uint64_t>(offset + max / 100))
    return max;

  const int64_t since1970 = static_cast<int64_t>(ticks) - offset;
  return since1970 < min / 100 ? min : since1970 * 100;
}

class Handle {
public:
  Handle() : handle(INVALID_HANDLE_VALUE) {}
  explicit Handle(HANDLE value) : handle(value) {}
  ~Handle() { close(); }
  Handle(const Handle &) = delete;
  Handle &operator=(const Handle &) = delete;

  void close() {
    if (handle != INVALID_HANDLE_VALUE)
      CloseHandle(handle);

    handle = INVALID_HANDLE_VALUE;
  }

  bool isValid() const { return handle != INVALID_HANDLE_VALUE; }

  HANDLE handle;
};

const DWORD ShareAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

class Lock {
public:
  explicit Lock(SRWLOCK &value) : lock(value) {
    AcquireSRWLockExclusive(&lock);
  }
  ~Lock() { ReleaseSRWLockExclusive(&lock); }
  Lock(const Lock &) = delete;
  Lock &operator=(const Lock &) = delete;

private:
  SRWLOCK &lock;
};

// Opens a file or a directory. 'link' opens a symbolic link itself.
HANDLE openNative(const std::wstring &native, DWORD access, bool link) {
  const DWORD flags = FILE_FLAG_BACKUP_SEMANTICS |
                      (link ? FILE_FLAG_OPEN_REPARSE_POINT : 0);
  HANDLE handle = CreateFileW(native.c_str(), access, ShareAll, nullptr,
                              OPEN_EXISTING, flags, nullptr);

  if (handle == INVALID_HANDLE_VALUE)
    win32::setErrnoFromLastError();

  return handle;
}

bool writeAll(HANDLE handle, const uint8_t *data, size_t size) {
  size_t done = 0;

  while (done < size) {
    const DWORD chunk = static_cast<DWORD>(
        std::min<size_t>(size - done, 1 << 20));
    DWORD written = 0;

    if (!WriteFile(handle, data + done, chunk, &written, nullptr))
      return fail(GetLastError());

    done += written;
  }

  return true;
}

std::wstring nativeEntry(const std::string &path);

DWORD getAttributes(const std::string &path) {
  return GetFileAttributesW(nativeEntry(path).c_str());
}

// Clears the read-only attribute, which stops Windows from deleting or
// replacing a file and POSIX does not care about.
void clearReadOnly(const std::string &path) {
  const DWORD attributes = getAttributes(path);

  if (attributes != INVALID_FILE_ATTRIBUTES &&
      (attributes & FILE_ATTRIBUTE_READONLY)) {
    const DWORD writable =
        attributes & ~static_cast<DWORD>(FILE_ATTRIBUTE_READONLY);
    SetFileAttributesW(nativeEntry(path).c_str(), writable);
  }
}

bool makeReadOnly(const std::string &path, bool readOnly) {
  const DWORD attributes = getAttributes(path);

  if (attributes == INVALID_FILE_ATTRIBUTES)
    return fail(GetLastError());

  const DWORD wanted = readOnly ? (attributes | FILE_ATTRIBUTE_READONLY)
                                : (attributes & ~static_cast<DWORD>(
                                                    FILE_ATTRIBUTE_READONLY));

  if (wanted != attributes &&
      !SetFileAttributesW(nativeEntry(path).c_str(), wanted))
    return fail(GetLastError());

  return true;
}

std::string getLinkTarget(const ReparseBuffer &data, DWORD size) {
  if (data.tag == TagLxSymlink) {
    const size_t length = size > ReparseHeaderSize + 4
                              ? size - ReparseHeaderSize - 4
                              : 0;
    return std::string(reinterpret_cast<const char *>(data.lxSymlink.target),
                       length);
  }

  const bool isSymlink = data.tag == TagSymlink;
  const WORD *info = &data.symlink.substituteOffset;
  const BYTE *names = reinterpret_cast<const BYTE *>(
      isSymlink ? data.symlink.names : data.mountPoint.names);
  const WORD substituteOffset = info[0], substituteLength = info[1];
  const WORD printOffset = info[2], printLength = info[3];
  const bool relative = isSymlink && (data.symlink.flags & FlagRelative);

  // The print name is what the user wrote; the substitute name of an
  // absolute link starts with "\??\".
  std::wstring name(
      reinterpret_cast<const wchar_t *>(names + printOffset),
      printLength / sizeof(wchar_t));

  if (name.empty()) {
    name.assign(reinterpret_cast<const wchar_t *>(names + substituteOffset),
                substituteLength / sizeof(wchar_t));

    if (!relative && name.compare(0, 4, L"\\??\\") == 0)
      name.erase(0, 4);
  }

  return windows::normalizePath(win32::fromWide(name));
}

bool queryInfo(const std::wstring &native, bool link, const std::string &name,
               FileInfo &info) {
  Handle file(openNative(native, FILE_READ_ATTRIBUTES, link));

  if (!file.isValid())
    return false;

  BY_HANDLE_FILE_INFORMATION data;

  if (!GetFileInformationByHandle(file.handle, &data))
    return fail(GetLastError());

  DWORD tag = 0;
  FILE_ATTRIBUTE_TAG_INFO tagInfo;

  if ((data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
      GetFileInformationByHandleEx(file.handle, FileAttributeTagInfo, &tagInfo,
                                   sizeof(tagInfo)))
    tag = tagInfo.ReparseTag;

  win32::describeFile(data, tag, name, info);
  return true;
}

bool queryLink(const std::wstring &native, std::string &target) {
  Handle file(openNative(native, FILE_READ_ATTRIBUTES, /*link=*/true));

  if (!file.isValid())
    return false;

  std::vector<uint8_t> buffer(MAXIMUM_REPARSE_DATA_BUFFER_SIZE);
  DWORD size = 0;

  if (!DeviceIoControl(file.handle, FSCTL_GET_REPARSE_POINT, nullptr, 0,
                       buffer.data(), static_cast<DWORD>(buffer.size()), &size,
                       nullptr))
    return fail(GetLastError());

  const ReparseBuffer *data =
      reinterpret_cast<const ReparseBuffer *>(buffer.data());

  if (size < ReparseHeaderSize || !isLinkTag(data->tag)) {
    errno = EINVAL;
    return false;
  }

  target = getLinkTarget(*data, size);
  return true;
}

// Windows cannot follow the symbolic links that Linux makes (LX_SYMLINK),
// and a bundle that was copied from Linux has them, for example
// Versions/Current in a framework. So the links of a path are replaced by
// their targets here, from the left. 'followLast' does this for the last
// component too. A path without links is returned as it is.
std::string expandLinks(const std::string &path, bool followLast) {
  // Directories that were found to be no links.
  static std::set<std::string> plain;
  static SRWLOCK lock = SRWLOCK_INIT;
  const Lock guard(lock);
  std::string current = path;
  int expansions = 0;
  size_t pos = platform::getRootLength(current);

  while (pos < current.size()) {
    size_t end = current.find('/', pos);

    if (end == std::string::npos)
      end = current.size();

    const std::string name = current.substr(pos, end - pos);
    const bool last = end >= current.size();
    const std::string prefix = current.substr(0, end);

    if (!name.empty() && name != "." && name != ".." &&
        (!last || followLast) && !plain.count(prefix)) {
      FileInfo info;
      info.type = FILE_NONE;
      std::string target;

      if (queryInfo(toNativePath(prefix), true, prefix, info) &&
          info.type == FILE_SYMLINK &&
          queryLink(toNativePath(prefix), target)) {
        if (++expansions > MaxLinkExpansions) {
          errno = ELOOP;
          return path;
        }

        current = windows::resolveLinkTarget(prefix, target) +
                  current.substr(end);
        pos = platform::getRootLength(current);
        continue;
      }

      if (!last && info.type == FILE_DIRECTORY)
        plain.insert(prefix);
    }

    pos = end + 1;
  }

  return current;
}

std::wstring nativePath(const std::string &path) {
  return toNativePath(expandLinks(path, /*followLast=*/true));
}

std::wstring nativeEntry(const std::string &path) {
  return toNativePath(expandLinks(path, /*followLast=*/false));
}

// Reads up to the end of the file.
bool readAll(const Handle &file, std::vector<uint8_t> &data) {
  std::vector<uint8_t> result;
  LARGE_INTEGER size;

  // Size the buffer from the file size to avoid regrowing it. One more byte
  // leaves room for the read that returns EOF. The file may change while it
  // is read, so the loop still reads until EOF.
  if (GetFileSizeEx(file.handle, &size) && size.QuadPart > 0)
    result.resize(static_cast<size_t>(size.QuadPart) + 1);

  size_t used = 0;

  for (;;) {
    if (used == result.size())
      result.resize(used + 65536);

    DWORD count = 0;
    const size_t room = result.size() - used;
    const DWORD request =
        room > 0x40000000 ? 0x40000000 : static_cast<DWORD>(room);

    if (!ReadFile(file.handle, result.data() + used, request, &count, nullptr))
      return fail(GetLastError());

    if (count == 0)
      break;

    used += count;
  }

  result.resize(used);
  data.swap(result);
  return true;
}

} // unnamed namespace

namespace win32 {

void describeFile(const BY_HANDLE_FILE_INFORMATION &data, DWORD tag,
                  const std::string &name, FileInfo &info) {
  info.type = getType(data.dwFileAttributes, tag);
  info.size = (static_cast<uint64_t>(data.nFileSizeHigh) << 32) |
              data.nFileSizeLow;
  info.modificationTime = getUnixTime(data.ftLastWriteTime);
  info.mode = getMode(data.dwFileAttributes, name);
  info.device = data.dwVolumeSerialNumber;
  info.file = (static_cast<uint64_t>(data.nFileIndexHigh) << 32) |
              data.nFileIndexLow;
  info.linkCount = data.nNumberOfLinks;
  info.user = 0;
  info.group = 0;
}

} // namespace win32

std::wstring win32::toLinkedPath(const std::string &path, bool followLast) {
  return toNativePath(expandLinks(path, followLast));
}

bool getFileInfo(const std::string &path, bool followLinks, FileInfo &info) {
  return queryInfo(followLinks ? nativePath(path) : nativeEntry(path),
                   !followLinks, path, info);
}

bool hasFileModes() { return false; }

bool listDirectory(const std::string &path,
                   std::vector<DirectoryEntry> &entries) {
  return listDirectory(path, entries, SIZE_MAX) == LIST_OK;
}

ListResult listDirectory(const std::string &path,
                         std::vector<DirectoryEntry> &entries, size_t limit) {
  WIN32_FIND_DATAW data;
  HANDLE find = FindFirstFileExW(nativePath(path + "/*").c_str(),
                                 FindExInfoBasic, &data, FindExSearchNameMatch,
                                 nullptr, FIND_FIRST_EX_LARGE_FETCH);

  if (find == INVALID_HANDLE_VALUE) {
    fail(GetLastError());
    return LIST_FAILED;
  }

  std::vector<DirectoryEntry> result;

  do {
    const std::string name = win32::fromWide(data.cFileName,
                                             wcslen(data.cFileName));

    if (name == "." || name == "..")
      continue;

    if (result.size() >= limit) {
      FindClose(find);
      return LIST_TOO_MANY;
    }

    DirectoryEntry item;
    item.name = name;
    item.type = getType(data.dwFileAttributes, data.dwReserved0);
    result.push_back(item);
  } while (FindNextFileW(find, &data));

  const DWORD error = GetLastError();
  FindClose(find);

  if (error != ERROR_NO_MORE_FILES) {
    fail(error);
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
  Handle file(CreateFileW(nativePath(path).c_str(), GENERIC_READ, ShareAll,
                          nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                          nullptr));
  return file.isValid() ? readAll(file, data) : fail(GetLastError());
}

bool readStandardInput(std::vector<uint8_t> &data) {
  const HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
  std::vector<uint8_t> result, buffer(65536);

  for (;;) {
    DWORD count = 0;

    if (!ReadFile(in, buffer.data(), static_cast<DWORD>(buffer.size()), &count,
                  nullptr)) {
      // The writer of a pipe has closed it.
      if (GetLastError() == ERROR_BROKEN_PIPE)
        break;

      return fail(GetLastError());
    }

    if (!count)
      break;

    result.insert(result.end(), buffer.begin(),
                  buffer.begin() + static_cast<ptrdiff_t>(count));
  }

  data.swap(result);
  return true;
}

bool readRegularFile(const std::string &path, std::vector<uint8_t> &data) {
  Handle file(CreateFileW(nativePath(path).c_str(), GENERIC_READ, ShareAll,
                          nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                          nullptr));

  if (!file.isValid())
    return fail(GetLastError());

  if (GetFileType(file.handle) != FILE_TYPE_DISK) {
    errno = ENOTSUP;
    return false;
  }

  return readAll(file, data);
}

bool readRegularFileStart(const std::string &path, std::vector<uint8_t> &data,
                          size_t count, bool followLinks) {
  FileInfo info;

  if (!followLinks && getFileInfo(path, false, info) &&
      info.type == FILE_SYMLINK) {
    errno = ELOOP;
    return false;
  }

  std::vector<uint8_t> all;

  if (!readRegularFile(path, all))
    return false;

  if (all.size() > count)
    all.resize(count);

  data.swap(all);
  return true;
}

bool writeFile(const std::string &path, const std::vector<uint8_t> &data,
               bool append) {
  if (path == "-") {
    const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    return out != INVALID_HANDLE_VALUE && out != nullptr &&
           writeAll(out, data.data(), data.size());
  }

  const DWORD access = append ? FILE_APPEND_DATA : GENERIC_WRITE;
  const DWORD creation = append ? OPEN_ALWAYS : CREATE_ALWAYS;
  Handle file(CreateFileW(nativePath(path).c_str(), access, FILE_SHARE_READ,
                          nullptr, creation, FILE_ATTRIBUTE_NORMAL, nullptr));

  if (!file.isValid())
    return fail(GetLastError());

  return writeAll(file.handle, data.data(), data.size());
}

bool copyFile(const std::string &from, const std::string &to,
              unsigned mode) {
  if (!CopyFileW(nativePath(from).c_str(), nativeEntry(to).c_str(), TRUE))
    return fail(GetLastError());

  return makeReadOnly(to, !(mode & 0200));
}

bool makeDirectory(const std::string &path, unsigned) {
  if (!CreateDirectoryW(nativeEntry(path).c_str(), nullptr))
    return fail(GetLastError());

  return true;
}

bool renameFile(const std::string &from, const std::string &to) {
  if (!MoveFileW(nativeEntry(from).c_str(), nativeEntry(to).c_str()))
    return fail(GetLastError());

  return true;
}

bool renameFileOver(const std::string &from, const std::string &to) {
  const DWORD attributes = getAttributes(to);
  // Windows does not replace a read-only file.
  const bool readOnly = attributes != INVALID_FILE_ATTRIBUTES &&
                        (attributes & FILE_ATTRIBUTE_READONLY);

  if (readOnly)
    clearReadOnly(to);

  if (MoveFileExW(nativeEntry(from).c_str(), nativeEntry(to).c_str(),
                  MOVEFILE_REPLACE_EXISTING))
    return true;

  const DWORD error = GetLastError();

  if (readOnly)
    makeReadOnly(to, true);

  return fail(error);
}

bool renameFileNew(const std::string &from, const std::string &to) {
  // Without MOVEFILE_REPLACE_EXISTING, nothing is replaced.
  return renameFile(from, to);
}

bool makeHardLink(const std::string &from, const std::string &to) {
  if (!CreateHardLinkW(nativeEntry(to).c_str(), nativeEntry(from).c_str(),
                       nullptr))
    return fail(GetLastError());

  return true;
}

bool removeFile(const std::string &path) {
  const std::wstring native = nativeEntry(path);
  const DWORD attributes = GetFileAttributesW(native.c_str());

  if (attributes == INVALID_FILE_ATTRIBUTES)
    return fail(GetLastError());

  // A link to a directory is deleted like a directory.
  if (attributes & FILE_ATTRIBUTE_DIRECTORY) {
    if (!RemoveDirectoryW(native.c_str()))
      return fail(GetLastError());

    return true;
  }

  if (DeleteFileW(native.c_str()))
    return true;

  if (GetLastError() == ERROR_ACCESS_DENIED &&
      (attributes & FILE_ATTRIBUTE_READONLY)) {
    clearReadOnly(path);

    if (DeleteFileW(native.c_str()))
      return true;
  }

  return fail(GetLastError());
}

bool removeDirectory(const std::string &path) {
  const std::wstring native = nativeEntry(path);

  if (RemoveDirectoryW(native.c_str()))
    return true;

  if (GetLastError() == ERROR_ACCESS_DENIED) {
    clearReadOnly(path);

    if (RemoveDirectoryW(native.c_str()))
      return true;
  }

  return fail(GetLastError());
}

bool readLink(const std::string &path, std::string &target) {
  return queryLink(nativeEntry(path), target);
}

bool makeSymlink(const std::string &, const std::string &) {
  errno = ENOSYS;
  return false;
}

bool setMode(const std::string &path, unsigned mode) {
  return makeReadOnly(path, !(mode & 0200));
}

bool touchFile(const std::string &) {
  errno = ENOSYS;
  return false;
}

std::string getRealPath(const std::string &path) {
  Handle file(CreateFileW(nativePath(path).c_str(), 0, ShareAll, nullptr,
                          OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));

  if (!file.isValid())
    return path;

  std::vector<wchar_t> buffer(1024);
  DWORD length = GetFinalPathNameByHandleW(
      file.handle, buffer.data(), static_cast<DWORD>(buffer.size()),
      VOLUME_NAME_DOS);

  if (length >= buffer.size()) {
    buffer.resize(length + 1);
    length = GetFinalPathNameByHandleW(file.handle, buffer.data(),
                                       static_cast<DWORD>(buffer.size()),
                                       VOLUME_NAME_DOS);
  }

  if (length == 0 || length >= buffer.size())
    return path;

  return windows::normalizePath(win32::fromWide(buffer.data(), length));
}

std::string getAbsolutePath(const std::string &path) {
  // GetFullPathNameW removes "." and ".." from the text, without looking at
  // the file system, and knows the current directory of each drive ("C:x").
  const std::wstring native =
      win32::toWide(windows::toNativeSeparators(path));
  std::vector<wchar_t> buffer(1024);
  DWORD length = GetFullPathNameW(native.c_str(),
                                  static_cast<DWORD>(buffer.size()),
                                  buffer.data(), nullptr);

  if (length >= buffer.size()) {
    buffer.resize(length + 1);
    length = GetFullPathNameW(native.c_str(),
                              static_cast<DWORD>(buffer.size()),
                              buffer.data(), nullptr);
  }

  if (length == 0 || length >= buffer.size())
    return path;

  return windows::normalizePath(win32::fromWide(buffer.data(), length));
}

bool createPrivateTemporaryFile(FileUpdater &) {
  errno = ENOSYS;
  return false;
}

} // namespace platform
