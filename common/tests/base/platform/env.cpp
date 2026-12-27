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

// The environment, the configuration directory, the local time, random bytes
// and the text of an error number (base/platform/platform.h).

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <string>

#ifndef _WIN32
#include <unistd.h>
#endif

#include "common/base/platform/platform.h"
#include "test-framework/test.h"

namespace {

// Sets or removes a variable and puts the old value back.
class Variable {
public:
  explicit Variable(const char *name) : name(name), had(false) {
    const char *old = getenv(name);

    if (old != nullptr) {
      had = true;
      oldValue = old;
    }
  }

  ~Variable() {
    if (had)
      setenv(name, oldValue.c_str(), 1);
    else
      unsetenv(name);
  }

  void set(const char *value) { setenv(name, value, 1); }
  void remove() { unsetenv(name); }

private:
  const char *name;
  bool had;
  std::string oldValue;
};

} // unnamed namespace

TEST("getEnvironment tells whether a variable is set, also an empty one") {
  Variable variable("XC_TEST_ENVIRONMENT_VARIABLE");
  std::string value = "unchanged";
  variable.remove();
  CHECK(!platform::getEnvironment("XC_TEST_ENVIRONMENT_VARIABLE", value));
  CHECK_EQ(value, "unchanged");
  variable.set("");
  CHECK(platform::getEnvironment("XC_TEST_ENVIRONMENT_VARIABLE", value));
  CHECK_EQ(value, "");
  variable.set("a value with spaces");
  CHECK(platform::getEnvironment("XC_TEST_ENVIRONMENT_VARIABLE", value));
  CHECK_EQ(value, "a value with spaces");
}

TEST("getConfigDirectory: XDG_CONFIG_HOME if it is absolute, else HOME") {
  Variable xdg("XDG_CONFIG_HOME");
  Variable home("HOME");
  xdg.set("/xdg/config");
  home.set("/home/user");
  CHECK_EQ(platform::getConfigDirectory(), "/xdg/config");
  // A relative path is not used.
  xdg.set("relative/config");
  CHECK_EQ(platform::getConfigDirectory(), "/home/user/.config");
  xdg.remove();
  CHECK_EQ(platform::getConfigDirectory(), "/home/user/.config");
  home.set("");
  CHECK_EQ(platform::getConfigDirectory(), "");
  home.remove();
  CHECK_EQ(platform::getConfigDirectory(), "");
}

TEST("getLocalTime follows the time zone") {
  Variable zone("TZ");
  platform::LocalTime time;
  zone.set("UTC");
  tzset();
  REQUIRE(platform::getLocalTime(86400 * 365 + 3661, time));
  CHECK_EQ(time.year, 1971);
  CHECK_EQ(time.month, 1);
  CHECK_EQ(time.day, 1);
  CHECK_EQ(time.hour, 1);
  CHECK_EQ(time.minute, 1);
  CHECK_EQ(time.second, 1);
  // 2024-02-29 23:59:59 UTC
  REQUIRE(platform::getLocalTime(1709251199, time));
  CHECK_EQ(time.year, 2024);
  CHECK_EQ(time.month, 2);
  CHECK_EQ(time.day, 29);
  CHECK_EQ(time.hour, 23);
  CHECK_EQ(time.minute, 59);
  CHECK_EQ(time.second, 59);
  // A zone with an offset of 5:30 hours and no daylight saving time.
  zone.set("IST-5:30");
  tzset();
  REQUIRE(platform::getLocalTime(0, time));
  CHECK_EQ(time.year, 1970);
  CHECK_EQ(time.hour, 5);
  CHECK_EQ(time.minute, 30);
  zone.remove();
  tzset();
}

TEST("getRandomBytes fills the buffer with bytes that differ") {
  uint8_t a[64] = {0}, b[64] = {0};
  REQUIRE(platform::getRandomBytes(a, sizeof(a)));
  REQUIRE(platform::getRandomBytes(b, sizeof(b)));
  // 64 bytes of zeros or the same twice would be a chance of 2^-512.
  bool zero = true, same = true;

  for (size_t i = 0; i < sizeof(a); i++) {
    zero = zero && a[i] == 0;
    same = same && a[i] == b[i];
  }

  CHECK(!zero);
  CHECK(!same);
  REQUIRE(platform::getRandomBytes(a, 0));
}

TEST("getErrorMessage gives the text of an error number") {
  CHECK_EQ(platform::getErrorMessage(ENOENT), "No such file or directory");
  CHECK(!platform::getErrorMessage(EACCES).empty());
  CHECK(!platform::getErrorMessage(0).empty());
}

TEST("getUserId and getGroupId are those of the process") {
#ifdef _WIN32
  CHECK_EQ(platform::getUserId(), 0u);
  CHECK_EQ(platform::getGroupId(), 0u);
#else
  CHECK_EQ(platform::getUserId(), static_cast<uint32_t>(getuid()));
  CHECK_EQ(platform::getGroupId(), static_cast<uint32_t>(getgid()));
#endif
}
