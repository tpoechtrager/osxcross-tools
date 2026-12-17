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

#ifndef OSXCROSS_COMMON_PLATFORM_PLATFORM_H
#define OSXCROSS_COMMON_PLATFORM_PLATFORM_H

// The operating system interface of the tools. The tools call only these
// functions for everything that differs between systems; each system has
// its own implementation in platform/<system>/, which the Makefiles choose
// (see sources.mk).
//
// Strings are UTF-8. Paths inside the tools use '/' as separator on every
// system; normalizePath() converts a path from the outside, and the
// implementation converts it back for the system. Functions that return
// bool set errno on failure, with the POSIX values.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace platform {

// Called first in main(). Windows: arguments as UTF-8, binary standard
// streams. POSIX: does nothing.
void initialize(int &argc, char **&argv);

//
// Paths (strings only, no file system access)
//

// Converts a path from the command line or the environment to the form
// used inside the tools: '/' as the only separator. Windows: "C:\x\y",
// "\\srv\share\x" and "\\?\C:\x" become "C:/x/y", "//srv/share/x" and
// "C:/x". POSIX: the path is unchanged, a '\' is part of a file name.
std::string normalizePath(const std::string &path);

// True if the path does not depend on the current directory ("C:x" does).
bool isAbsolutePath(const std::string &path);

// The length of the root of a path: 1 for "/x"; Windows also 3 for
// "C:/x" and the length of "//srv/share/" for a UNC path. 0 for a relative
// path. A root is never split by getBaseName() and getDirName().
size_t getRootLength(const std::string &path);

//
// Files
//

enum FileType {
  FILE_NONE,
  FILE_REGULAR,
  FILE_DIRECTORY,
  FILE_SYMLINK,
  FILE_OTHER
};

struct FileInfo {
  FileType type;
  uint64_t size;
  int64_t modificationTime; // nanoseconds since 1970-01-01
  unsigned mode;            // the permission bits, as in chmod()
  uint64_t device;          // with 'file', tells whether two paths are the
  uint64_t file;            // same file (device and inode, or volume serial
                            // number and file index)
  unsigned linkCount;       // names of the file
};

// followLinks: describe the target of a symbolic link instead of the link.
bool getFileInfo(const std::string &path, bool followLinks, FileInfo &info);

struct DirectoryEntry {
  std::string name;
  FileType type; // of the entry itself, symbolic links are not followed
};

// The entries without "." and "..", sorted by the bytes of their names.
bool listDirectory(const std::string &path,
                   std::vector<DirectoryEntry> &entries);

bool readFile(const std::string &path, std::vector<uint8_t> &data);

// Creates, overwrites or appends to a file; "-" is the standard output.
bool writeFile(const std::string &path, const std::vector<uint8_t> &data,
               bool append = false);

// Replaces the content of an existing file and keeps its mode. The data is
// written to a new file next to it, which is then renamed, so that a
// program that has the old file open keeps its content and a failure
// leaves the old file. If the directory is not writable, the file is
// overwritten in place.
bool replaceFile(const std::string &path, const std::vector<uint8_t> &data);

// Copies the content of a file to a new file with 'mode'; 'to' must not
// exist.
bool copyFile(const std::string &from, const std::string &to, unsigned mode);

// The directory must not exist yet (errno is EEXIST if it does).
bool makeDirectory(const std::string &path, unsigned mode);

// Moves a file on the same filesystem. The destination must be unused.
bool renameFile(const std::string &from, const std::string &to);

// Deletes a file or a symbolic link, not a directory.
bool removeFile(const std::string &path);

// Deletes an empty directory.
bool removeDirectory(const std::string &path);

// The target of a symbolic link, as stored.
bool readLink(const std::string &path, std::string &target);

// Creates a symbolic link; the path must not exist.
bool makeSymlink(const std::string &target, const std::string &path);

bool setMode(const std::string &path, unsigned mode);

// Sets the time of the last access and modification to now.
bool touchFile(const std::string &path);

// The absolute path with symbolic links resolved; the path itself if that
// fails.
std::string getRealPath(const std::string &path);

//
// Environment, time, random numbers
//

// False if the variable is not set.
bool getEnvironment(const std::string &name, std::string &value);

// The directory for the configuration files of the user: an absolute
// XDG_CONFIG_HOME, else $HOME/.config. Empty if there is none.
std::string getConfigDirectory();

struct LocalTime {
  int year;
  int month; // 1 to 12
  int day;
  int hour;
  int minute;
  int second;
};

// Local time of the seconds since 1970-01-01.
bool getLocalTime(int64_t seconds, LocalTime &time);

// Bytes from the random number generator of the system.
bool getRandomBytes(uint8_t *data, size_t size);

// The text for an errno value. The same words as strerror() on Linux.
std::string getErrorMessage(int error);

//
// Terminal
//

// stream: 0 for the standard input, 1 for the output, 2 for the error output.
bool isTerminal(int stream);

// Writes 'prompt' to the standard error and reads a line from the standard
// input with the echo of the terminal turned off. False if the standard
// input or error is not a terminal, or if the input ends before a line.
bool readPassword(const std::string &prompt, std::string &password);

//
// Network
//

// A connected TCP socket, closed by the destructor.
class Connection {
public:
  Connection();
  ~Connection();
  Connection(const Connection &) = delete;
  Connection &operator=(const Connection &) = delete;

  intptr_t handle; // the descriptor or socket; -1 if not connected
};

enum IoResult { IO_OK, IO_FAILED, IO_TIMED_OUT };

// Resolves the host and connects to the port. On failure, 'error' is the
// whole message, with the host. Name resolution is not limited by the time.
IoResult connect(const std::string &host, const std::string &port,
                 int timeoutMilliseconds, Connection &connection,
                 std::string &error);

// Sends all of the data. 'error' is the text of the system error.
IoResult sendAll(Connection &connection, const std::string &data,
                 int timeoutMilliseconds, std::string &error);

// Waits for data and reads up to 'size' bytes; 'count' is 0 at the end of the
// connection. 'error' is the text of the system error.
IoResult receive(Connection &connection, char *buffer, size_t size,
                 size_t &count, int timeoutMilliseconds, std::string &error);

} // namespace platform

#endif // OSXCROSS_COMMON_PLATFORM_PLATFORM_H
