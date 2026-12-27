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

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include <fcntl.h>
#include <unistd.h>

namespace platform {

bool isMacOS() {
#ifdef __APPLE__
  return true;
#else
  return false;
#endif
}

bool getEnvironment(const std::string &name, std::string &value) {
  const char *text = getenv(name.c_str());

  if (!text)
    return false;

  value = text;
  return true;
}

std::string getConfigDirectory() {
  const char *config = getenv("XDG_CONFIG_HOME");

  if (config && config[0] == '/')
    return config;

  const char *home = getenv("HOME");

  if (home && *home)
    return std::string(home) + "/.config";

  return std::string();
}

bool getLocalTime(int64_t seconds, LocalTime &time) {
  const time_t value = static_cast<time_t>(seconds);
  struct tm local;

  if (!localtime_r(&value, &local))
    return false;

  time.year = local.tm_year + 1900;
  time.month = local.tm_mon + 1;
  time.day = local.tm_mday;
  time.hour = local.tm_hour;
  time.minute = local.tm_min;
  time.second = local.tm_sec;
  return true;
}

uint32_t getUserId() { return getuid(); }
uint32_t getGroupId() { return getgid(); }

bool getRandomBytes(uint8_t *data, size_t size) {
  const int fd = open("/dev/urandom", O_RDONLY);

  if (fd < 0)
    return false;

  size_t done = 0;
  bool ok = true;

  while (ok && done < size) {
    const ssize_t count = read(fd, data + done, size - done);

    if (count > 0)
      done += static_cast<size_t>(count);
    else
      ok = count < 0 && errno == EINTR;
  }

  close(fd);
  return ok;
}

std::string getErrorMessage(int error) { return strerror(error); }

} // namespace platform
