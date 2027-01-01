/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

// The checks before execve and posix_spawn (exec-errors.h).
#include "support/path.h"
#include "syscalls/process/exec-errors.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstdint>

// Whether the file of 'size' bytes that starts with the 'n' bytes at 'head' is
// an ELF file without its whole header or program headers, which Linux refuses.
static bool truncatedElf(const char *head, size_t n, uint64_t size) {
  if (n < 4 || memcmp(head,
                      "\x7f"
                      "ELF",
                      4) != 0) {
    return false;
  }

  const bool wide = n > 4 && head[4] == 2, big = n > 5 && head[5] == 2;

  if (n < (wide ? 64u : 52u))
    return true;

  auto number = [&](size_t at, size_t bytes) {
    uint64_t v = 0;

    for (size_t i = 0; i < bytes; i++)
      v = v << 8 | (unsigned char)head[at + (big ? i : bytes - 1 - i)];

    return v;
  };

  const uint64_t offset = number(wide ? 32 : 28, wide ? 8 : 4);
  const uint64_t table = number(wide ? 54 : 42, 2) * number(wide ? 56 : 44, 2);
  return !table || offset > size || table > size - offset;
}

// The errno that execve of 'path' fails with on Darwin or will most likely fail
// with here, or 0. In native mode with real threads the helper has ended before
// the call of the host, and the program could not go on. A shell runs a file
// itself after ENOEXEC.
int execError(const std::string &path, const std::string &dir) {
  struct stat st;
  char head[256] = "";

  if (access(path.c_str(), X_OK) != 0 || stat(path.c_str(), &st) != 0)
    return errno;

  if (!S_ISREG(st.st_mode))
    return EACCES;

  int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);

  if (fd < 0)
    return 0; // a program may be executable without being readable

  ssize_t n = read(fd, head, sizeof(head) - 1);
  close(fd);

  if (n < 0)
    return errno;

  std::string line(head, (size_t)n);
  line = line.substr(0, line.find('\n'));

  if (truncatedElf(head, (size_t)n, (uint64_t)st.st_size))
    return ENOEXEC;

  // text; the host may have a handler for another binary format
  if (line.compare(0, 2, "#!") != 0) {
    return line.find('\0') == std::string::npos && line.compare(0, 4,
                                                                "\x7f"
                                                                "ELF") != 0
               ? ENOEXEC
               : 0;
  }

  size_t from = line.find_first_not_of(" \t", 2);

  if (from == std::string::npos)
    return ENOEXEC;

  std::string interpreter =
      line.substr(from, line.find_first_of(" \t", from) - from);

  if (!dir.empty() && interpreter[0] != '/')
    interpreter = joinPath(dir, interpreter);

  if (access(interpreter.c_str(), X_OK) != 0)
    return errno;

  // Darwin does not run a script whose interpreter is a script; Linux does.
  char magic[64] = "";
  struct stat is = {};
  fd = open(interpreter.c_str(), O_RDONLY | O_CLOEXEC);

  if (fd < 0 || fstat(fd, &is) != 0) {
    if (fd >= 0)
      close(fd);

    return 0;
  }

  n = read(fd, magic, sizeof magic);
  close(fd);

  if (!S_ISREG(is.st_mode))
    return EACCES;

  if (n >= 2 && !memcmp(magic, "#!", 2))
    return ENOEXEC;

  return n > 0 && truncatedElf(magic, (size_t)n, (uint64_t)is.st_size) ? ENOEXEC
                                                                       : 0;
}

#ifdef __linux__
// Whether Linux would fail execve of 'path' with E2BIG. One string takes at
// most 32 pages with its NUL. All strings together, the path included, and a
// pointer for each take at most a quarter of the stack limit, at least 128 KiB
// and at most 6 MiB. A #! script adds its interpreter and replaces argv[0] by
// its path.
bool execTooBig(const std::string &path, const std::string &file,
                const std::vector<char *> &av, const std::vector<char *> &ev) {
  const size_t stringMax = 32 * (size_t)sysconf(_SC_PAGESIZE);
  size_t used = path.size() + 1, pointers = 0;

  for (const auto *list : {&av, &ev}) {
    for (const char *s : *list) {
      if (!s)
        break;

      const size_t n = strlen(s) + 1;

      if (n > stringMax)
        return true;

      used += n;
      pointers += sizeof(char *);
    }
  }

  std::vector<std::string> words;

  if (shebangWords(file, words)) {
    used += path.size() + 1 - (av[0] ? strlen(av[0]) + 1 : 0);

    for (auto &w : words)
      used += w.size() + 1;
  }

  const size_t argMax = 128 * 1024, stackShare = 6 * 1024 * 1024;
  struct rlimit stack;
  size_t limit = stackShare;

  if (getrlimit(RLIMIT_STACK, &stack) == 0 && stack.rlim_cur / 4 < limit)
    limit = stack.rlim_cur / 4;

  return used + pointers > std::max(limit, argMax);
}
#endif
