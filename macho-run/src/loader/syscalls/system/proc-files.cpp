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

// Reading the files of /proc and /sys and the values in them (Linux).
#include "support/own-descriptors.h"
#include "syscalls/system/proc-files.h"
#ifdef __linux__
#include <cstdio>
#include <cstdlib>
#include <map>

std::string readFile(const std::string &path) {
  std::string s;
  LoaderFdLimit raised;
  FILE *f = fopen(path.c_str(), "r");

  if (!f)
    return s;

  char buf[4096];
  size_t n;

  while ((n = fread(buf, 1, sizeof buf, f)) > 0 && s.size() < (1u << 20))
    s.append(buf, n);

  fclose(f);
  return s;
}

// A file about the CPUs that does not change while the program runs. A host
// with many CPUs has hundreds of them, and a program may ask with every sysctl.
// Called with the lock of the loader.
const std::string &constantFile(const std::string &path) {
  static std::map<std::string, std::string> files;
  auto it = files.find(path);

  if (it == files.end())
    it = files.emplace(path, readFile(path)).first;

  return it->second;
}

uint64_t constantNumber(const std::string &path) {
  return strtoull(constantFile(path).c_str(), nullptr, 10);
}

uint64_t readNumber(const std::string &path, uint64_t def) {
  std::string s = readFile(path);
  return s.empty() ? def : strtoull(s.c_str(), nullptr, 10);
}

// The value of "Key:   123 kB" in /proc/meminfo style text, in bytes.
uint64_t keyKb(const std::string &text, const char *key) {
  std::string k = std::string("\n") + key + ":";
  size_t p = text.find(k);

  if (p == std::string::npos) {
    if (text.compare(0, k.size() - 1, k.c_str() + 1) != 0)
      return 0;

    p = 0;
  }

  return strtoull(text.c_str() + p + k.size(), nullptr, 10) * 1024;
}

uint64_t vmstat(const std::string &text, const char *key) {
  std::string k = std::string(key) + " ";

  if (text.compare(0, k.size(), k) == 0)
    return strtoull(text.c_str() + k.size(), nullptr, 10);

  size_t p = text.find("\n" + k);
  return p == std::string::npos
             ? 0
             : strtoull(text.c_str() + p + 1 + k.size(), nullptr, 10);
}

// "0-3,6,8-9" as a list of CPU numbers.
std::vector<int> parseList(const std::string &s) {
  std::vector<int> v;
  const char *p = s.c_str();

  while (*p) {
    char *e;
    long a = strtol(p, &e, 10);

    if (e == p) {
      p++;
      continue;
    }

    long b = a;
    p = e;

    if (*p == '-') {
      b = strtol(p + 1, &e, 10);
      p = e;
    }

    for (long i = a; i <= b && v.size() < 4096; i++)
      v.push_back((int)i);
  }

  return v;
}
#endif
