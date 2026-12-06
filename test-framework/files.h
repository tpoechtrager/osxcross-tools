/***********************************************************************
 *  OSXCross tools test framework                                      *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see test-framework/COPYING.                 *
 ***********************************************************************/

#ifndef OSXCROSS_UNIT_TESTS_FRAMEWORK_FILES_H
#define OSXCROSS_UNIT_TESTS_FRAMEWORK_FILES_H

// Helpers for files, environment variables and captured output in tests.

#include <ostream>
#include <sstream>
#include <string>

namespace ut {

// The temporary directory of the running test. It is created when first
// used and deleted if the test did not fail.
const std::string &tmpDir();

// The test data directory (tests/obj/data), written by
// tests/scripts/gen-fixtures.py.
std::string dataDir();

// The root of the repository. Tests use it to reach other files of the
// repository, such as tests/scripts.
std::string sourceDir();

// The directory of the test program (tests/obj), which also holds the
// binary of the tool that the program tests run.
std::string executableDir();
// Path to this test executable, for tests that spawn the runner again.
const std::string &executablePath();

// Creates the directory and its parents.
bool makeDirs(const std::string &dir);
// Writes a file with the permissions in mode and creates its parent
// directories.
bool writeFile(const std::string &path, const std::string &content,
               unsigned mode = 0644);
bool readFile(const std::string &path, std::string &content);
// Deletes a file or a directory with everything in it.
void removeAll(const std::string &path);
// Writes an executable shell script tmpDir()/name with "#!/bin/sh" and
// body, and returns its path.
std::string writeScript(const std::string &name, const std::string &body);
// Creates a symbolic link at path that points to target.
bool makeSymlink(const std::string &target, const std::string &path);
bool pathExists(const std::string &path);

// Sets an environment variable, or removes it if value is nullptr, and restores
// the previous state on destruction.
class ScopedEnv {
public:
  ScopedEnv(const char *name, const char *value);
  ~ScopedEnv();

  ScopedEnv(const ScopedEnv &) = delete;
  ScopedEnv &operator=(const ScopedEnv &) = delete;

private:
  std::string name;
  std::string oldValue;
  bool hadValue;
};

// Changes the working directory and changes back on destruction. Ends the test
// through REQUIRE if the directory cannot be changed.
class ScopedCwd {
public:
  explicit ScopedCwd(const std::string &dir);
  ~ScopedCwd();

  ScopedCwd(const ScopedCwd &) = delete;
  ScopedCwd &operator=(const ScopedCwd &) = delete;

private:
  std::string oldDir;
};

// Redirects a stream such as std::cerr (used by tools::err, tools::warn, ...)
// into a string until the object is destroyed.
class CaptureStream {
public:
  explicit CaptureStream(std::ostream &stream);
  ~CaptureStream();
  std::string str() const { return buffer.str(); }

  CaptureStream(const CaptureStream &) = delete;
  CaptureStream &operator=(const CaptureStream &) = delete;

private:
  std::ostream &stream;
  std::ostringstream buffer;
  std::streambuf *old;
};

class CaptureStderr : public CaptureStream {
public:
  CaptureStderr();
};

class CaptureStdout : public CaptureStream {
public:
  CaptureStdout();
};

} // namespace ut

#endif // OSXCROSS_UNIT_TESTS_FRAMEWORK_FILES_H
