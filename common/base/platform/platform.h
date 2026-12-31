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

#ifndef OSXCROSS_COMMON_BASE_PLATFORM_PLATFORM_H
#define OSXCROSS_COMMON_BASE_PLATFORM_PLATFORM_H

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
#include <functional>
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

// What a FILE_OTHER is, where a walk of a tree tells it.
enum SpecialKind {
  NOT_SPECIAL,
  SPECIAL_FIFO,
  SPECIAL_SOCKET,
  SPECIAL_DEVICE
};

struct FileInfo {
  FileType type;
  uint64_t size;
  int64_t modificationTime; // nanoseconds since 1970-01-01, clamped to
                            // the years 1677 to 2262
  unsigned mode;            // the permission bits, as in chmod()
  uint64_t device;          // with 'file', tells whether two paths are the
  uint64_t file;            // same file (device and inode, or volume serial
                            // number and file index)
  unsigned linkCount;       // names of the file
  uint32_t user;            // the owner and the group (POSIX); 0 on
  uint32_t group;           // Windows
};

// followLinks: describe the target of a symbolic link instead of the link.
bool getFileInfo(const std::string &path, bool followLinks, FileInfo &info);

// Whether FileInfo::mode tells who can read a file. False on Windows, where it
// only has the read-only attribute.
bool hasFileModes();

struct DirectoryEntry {
  std::string name;
  FileType type; // of the entry itself, symbolic links are not followed
};

// The entries without "." and "..", sorted by the bytes of their names.
bool listDirectory(const std::string &path,
                   std::vector<DirectoryEntry> &entries);

enum ListResult { LIST_OK, LIST_FAILED, LIST_TOO_MANY };

// The same for a directory with at most 'limit' entries. Reading stops at the
// first entry above it, so that neither memory nor time grow with the
// directory; 'entries' is not changed then.
ListResult listDirectory(const std::string &path,
                         std::vector<DirectoryEntry> &entries, size_t limit);

bool readFile(const std::string &path, std::vector<uint8_t> &data);

// Reads the standard input to its end, without changing line ends.
bool readStandardInput(std::vector<uint8_t> &data);

// Fails with EISDIR or ENOTSUP for anything but a regular file, without
// waiting for the other end of a FIFO.
bool readRegularFile(const std::string &path, std::vector<uint8_t> &data);

// The same for at most the first 'count' bytes. Without followLinks, a path
// that is a symbolic link fails with ELOOP (only its last part is checked).
bool readRegularFileStart(const std::string &path, std::vector<uint8_t> &data,
                          size_t count, bool followLinks);

// Creates, overwrites or appends to a file; "-" is the standard output.
bool writeFile(const std::string &path, const std::vector<uint8_t> &data,
               bool append = false);

// Reads a file at any offset, for files of any size (also above 4 GiB).
// Several threads may call read() on the same object at the same time, as
// no call depends on the position of an earlier one.
class FileReader {
public:
  FileReader();
  ~FileReader();
  FileReader(const FileReader &) = delete;
  FileReader &operator=(const FileReader &) = delete;

  bool open(const std::string &path);
  void close();
  bool isOpen() const { return handle != -1; }

  // The size when the file was opened.
  uint64_t getSize() const { return size; }

  // Reads 'size' bytes at 'offset' into 'buffer'. 'count' is less than
  // 'size' only if the file ends before: it is 0 for an offset at or
  // behind the end.
  bool read(uint64_t offset, void *buffer, size_t size, size_t &count) const;

  // The device and the file number (as FileInfo::device and FileInfo::file)
  // of the open file. They tell whether another path is the same file, also
  // when the path that opened this one is a symbolic link.
  bool getIdentity(uint64_t &device, uint64_t &file) const;

  // The open file itself, whatever its names are now. On Windows the mode
  // does not know the name of the file.
  bool getInfo(FileInfo &info) const;

  intptr_t handle; // the descriptor or HANDLE; -1 if not open
  uint64_t size;
};

// Writes a file from its start to its end in one go.
class FileWriter {
public:
  FileWriter();
  ~FileWriter(); // closes the file and ignores errors; see close()
  FileWriter(const FileWriter &) = delete;
  FileWriter &operator=(const FileWriter &) = delete;

  // Creates the file or truncates it. 'mode' is the permission bits of a
  // new file (POSIX; Windows ignores it).
  bool open(const std::string &path, unsigned mode = 0644);

  // Creates a new file, which must not exist: errno is EEXIST if the path
  // is taken by anything, also by a symbolic link (dangling or not), which
  // is never followed. For temporary files that must not touch a file that
  // is already there.
  bool create(const std::string &path, unsigned mode = 0644);

  // Writes all of the data or fails.
  bool write(const void *data, size_t size);

  // Waits until the data written so far is on the disk.
  bool sync();

  // Closes the file. False if the system reports an error that is only seen
  // when the file is closed. Does nothing for a file that is not open.
  bool close();

  bool isOpen() const { return handle != -1; }

  // The number of bytes written so far.
  uint64_t getWritten() const { return written; }

  intptr_t handle; // the descriptor or HANDLE; -1 if not open
  uint64_t written;
};

// An extended attribute of the user. The name is that of macOS; on Linux it is
// stored with "user." in front.
struct Attribute {
  std::string name;
  std::vector<uint8_t> data;
};

// Writes a new file at 'path', which must not exist, that is to be renamed over
// 'original'. It gets the owner, the mode, the ACL and the extended attributes
// of the user of 'original', but not com.apple.cs.*, the signature of a file
// that is not Mach-O. If the owner cannot be kept, it is not setuid or setgid.
// ACLs and attributes that cannot be set are ignored. Windows: only the
// read-only attribute. If 'original' is empty, the file is like any new one.
// The data is on the disk when the function returns; no file is left after an
// error. 'attributes' are set as well, and it is an error if one cannot be set.
bool createReplacement(const std::string &original, const std::string &path,
                       const std::vector<uint8_t> &data,
                       const std::vector<Attribute> &attributes =
                           std::vector<Attribute>());

// The same, but 'content' writes the data; it returns false with errno set.
bool createReplacement(const std::string &original, const std::string &path,
                       const std::function<bool(FileWriter &)> &content,
                       const std::vector<Attribute> &attributes =
                           std::vector<Attribute>());

// Changes parts of an existing file. A file that a replacement would differ
// from must be replaced instead: open() fails for it.
class FileUpdater {
public:
  FileUpdater();
  ~FileUpdater(); // closes the file and ignores errors
  FileUpdater(const FileUpdater &) = delete;
  FileUpdater &operator=(const FileUpdater &) = delete;

  // Links are followed. False with errno set if the file cannot be opened for
  // writing; ENOTSUP if it is not a regular file, has more than one name, is
  // setuid or setgid, belongs to another user (and the caller is not root) or
  // has com.apple.cs.* attributes.
  bool open(const std::string &path);
  // Opens any existing regular file for reading and writing, links followed,
  // also one that open() refuses.
  bool openExisting(const std::string &path);
  void close();
  // close() that reports whether it worked.
  bool finish();

  // As FileReader::read().
  bool read(uint64_t offset, void *buffer, size_t size, size_t &count);
  bool write(uint64_t offset, const void *data, size_t size);
  // Cuts the file or extends it with zeros.
  bool resize(uint64_t size);
  // Returns when what was written is on the disk.
  bool sync();

  intptr_t handle; // the descriptor or HANDLE; -1 if not open
};

// Replaces the content of an existing file in place, so that its inode, mode,
// owner, hard links and symbolic links stay (links are followed). The new data
// is complete in memory and the old content is read first: a longer file is
// first extended by the part behind the old end, then the rest is written and
// the file is cut to the new size, and every step including the close is
// checked. If one fails, the old content is written back and error says whether
// that worked. A power failure or SIGKILL during the write can leave a damaged
// file. A file that is not regular (such as a pipe) is written like
// writeFile(). Fails if the file does not exist or cannot be read and written;
// errno is that of the first failure.
bool overwriteFile(const std::string &path, const std::vector<uint8_t> &data,
                   std::string &error);

// Reads an extended attribute; links are followed. errno is ENOENT if the file
// has none of this name, and ENOTSUP if the system or the file system has no
// attributes (always on OpenBSD and Windows).
bool getAttribute(const std::string &path, const std::string &name,
                  std::vector<uint8_t> &data);

// Copies the content of a file to a new file with 'mode'; 'to' must not
// exist.
bool copyFile(const std::string &from, const std::string &to, unsigned mode);

// Creates a file that only this process can reach: with the permission bits
// 0600 in TMPDIR (/tmp without it) and unlinked before the function returns.
// FileUpdater::read() and write() use it; the system frees it when it is
// closed. Windows: fails with ENOSYS.
bool createPrivateTemporaryFile(FileUpdater &file);

// The directory must not exist yet (errno is EEXIST if it does).
bool makeDirectory(const std::string &path, unsigned mode);

// Moves a file on the same filesystem. The destination must be unused.
bool renameFile(const std::string &from, const std::string &to);

// Moves a file over 'to' on the same filesystem. An existing file or symbolic
// link at 'to' is replaced in one step (rename() on POSIX, MoveFileEx() with
// MOVEFILE_REPLACE_EXISTING on Windows): a reader sees the old or the new
// file and never none. Not for directories. If both are names of the same file,
// POSIX keeps both.
bool renameFileOver(const std::string &from, const std::string &to);

// Moves a file to 'to' on the same filesystem only if nothing is there; fails
// with EEXIST otherwise. Another process cannot get in between, except on
// filesystems that offer neither hard links nor a rename that does not
// replace.
bool renameFileNew(const std::string &from, const std::string &to);

// Gives a file a second name on the same filesystem. Not every filesystem can
// do it, and Linux may allow it only for one's own files.
bool makeHardLink(const std::string &from, const std::string &to);

// Holds back what would end the program from outside (SIGINT, SIGTERM,
// SIGHUP and SIGPIPE; on Windows the events of the console) for the lifetime
// of the object, so that several files change together. The destructor lets it
// happen.
class SignalBlock {
public:
  SignalBlock();
  ~SignalBlock();
  SignalBlock(const SignalBlock &) = delete;
  SignalBlock &operator=(const SignalBlock &) = delete;

  // Whether something was held back.
  bool isPending() const;

private:
  void *impl;
};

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

// The absolute path without "." and "..", from the current directory if the
// path is relative; links are not resolved, so "link/.." is the directory
// that has the link. The path need not exist. The path itself if the current
// directory is not known.
std::string getAbsolutePath(const std::string &path);

//
// Threads
//
// Pthreads or the Win32 API; std::thread is not available on every MinGW.

// The number of processors that are online; at least 1.
unsigned getCpuCount();

void sleepMilliseconds(unsigned milliseconds);

class Mutex {
public:
  Mutex();
  ~Mutex();
  Mutex(const Mutex &) = delete;
  Mutex &operator=(const Mutex &) = delete;

  void lock();
  void unlock();

private:
  friend class Condition;
  void *impl;
};

// Locks a mutex for the lifetime of the object.
class MutexLock {
public:
  explicit MutexLock(Mutex &mutex) : mutex(mutex) { mutex.lock(); }
  ~MutexLock() { mutex.unlock(); }
  MutexLock(const MutexLock &) = delete;
  MutexLock &operator=(const MutexLock &) = delete;

private:
  Mutex &mutex;
};

class Condition {
public:
  Condition();
  ~Condition();
  Condition(const Condition &) = delete;
  Condition &operator=(const Condition &) = delete;

  // Unlocks the mutex, which the caller holds, waits for a notification and
  // locks the mutex again. It can return without a notification, so callers
  // check their condition in a loop.
  void wait(Mutex &mutex);
  void notifyOne();
  void notifyAll();

private:
  void *impl;
};

// A thread that runs one function. It must not throw.
class Thread {
public:
  Thread();
  ~Thread(); // joins
  Thread(const Thread &) = delete;
  Thread &operator=(const Thread &) = delete;

  // Starts the thread. False with errno set if the system cannot create one.
  // A Thread object runs one function at a time: join() before the next
  // start().
  bool start(const std::function<void()> &function);

  // Waits for the end of the function. Does nothing if no thread runs.
  void join();

private:
  void *impl;
};

//
// Environment, time, random numbers
//

// True on macOS, where an installed Xcode or Command Line Tools can be
// searched for.
bool isMacOS();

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

// The user and the group that the process runs as; 0 on Windows.
uint32_t getUserId();
uint32_t getGroupId();

// Bytes from the random number generator of the system.
bool getRandomBytes(uint8_t *data, size_t size);

// The text for an errno value. The same words as strerror() on Linux.
std::string getErrorMessage(int error);

//
// Memory
//

// The memory that programs can use without making the system swap, in bytes,
// including what the system gives back when it is asked (the page cache). 0
// if the system does not tell. What is counted:
//   Linux    MemAvailable of /proc/meminfo; on a kernel before 3.14, which has
//            none: MemFree + Cached + Buffers + SReclaimable
//   Windows  ullAvailPhys of GlobalMemoryStatusEx (it includes the standby
//            list, the cached pages)
//   macOS    the pages that are free, inactive, speculative or purgeable
//   FreeBSD  the pages that are free, inactive or in the laundry
//   OpenBSD  the pages that are free or inactive
uint64_t getAvailableMemory();

// The memory that this process itself can allocate, in bytes, whatever the
// system has free. 0 if there is no known limit. The smallest of:
//   - 2 GiB with 32-bit pointers: half of the 4 GiB address space, which is
//     also the default of a 32-bit process on Windows
//   - POSIX: RLIMIT_AS (where the system has it) and RLIMIT_DATA, if they are
//     not RLIM_INFINITY
uint64_t getProcessMemoryLimit();

//
// Terminal
//

// stream: 0 for the standard input, 1 for the output, 2 for the error output.
bool isTerminal(int stream);

// Makes the terminal of a stream understand ANSI escape sequences (cursor
// movement, "\x1b[2K"). True if it does now: always on a terminal that is
// not "dumb" on POSIX; on Windows it turns on the virtual terminal processing
// of the console, which only Windows 10 and later have. False if the stream
// is not a terminal or the terminal cannot do it.
bool enableAnsiSequences(int stream);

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
// Each address of the host gets a share of the time that is left.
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

// Whether the system checks the certificates of servers itself: Windows, which
// loads most of its root certificates only when a chain needs them. Elsewhere
// they are in a file.
bool canCheckServerChain();

// Checks the chain of a TLS server, in DER with the certificate of the server
// first, and that it is for the host. False with the reason in 'error', always
// if canCheckServerChain() is false. The system may load missing certificates
// from the network; the time limits this.
bool checkServerChain(const std::vector<std::vector<uint8_t>> &chain,
                      const std::string &host, int timeoutMilliseconds,
                      std::string &error);

} // namespace platform

#endif // OSXCROSS_COMMON_BASE_PLATFORM_PLATFORM_H
