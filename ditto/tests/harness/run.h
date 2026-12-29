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
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_DITTO_TESTS_HARNESS_RUN_H
#define OSXCROSS_DITTO_TESTS_HARNESS_RUN_H

// Runs ditto in the test's temporary directory and looks at what it left.
// Every test works below a directory of its own there, with the current
// directory set to it, so that nothing outside is touched.

#include <string>
#include <vector>

namespace harness {

struct Result {
  int status;
  std::string out;
  std::string err;
};

// A fresh directory that is the current one until the object is destroyed.
class Sandbox {
public:
  Sandbox();
  explicit Sandbox(const std::string &name);
  ~Sandbox();

  std::string path;

private:
  void enter(const std::string &name);

  std::string previous;
};

// Runs ditto with the arguments and the standard input.
Result run(const std::vector<std::string> &args,
           const std::string &input = std::string());

// Runs it, and fails the test unless it succeeds without a message.
void succeed(const std::vector<std::string> &args);

// Runs it and expects status 1 and exactly this output.
void fail(const std::vector<std::string> &args, const std::string &message);

// Writes a file and its parents.
void write(const std::string &path, const std::string &content,
           unsigned mode = 0644);
std::string read(const std::string &path);
void makeDirectory(const std::string &path);
void makeLink(const std::string &target, const std::string &path);
void makeHardLink(const std::string &from, const std::string &path);
bool exists(const std::string &path); // also a dangling link
// The target of a symbolic link; empty if it is none.
std::string linkTarget(const std::string &path);
unsigned modeOf(const std::string &path);
bool sameFile(const std::string &first, const std::string &second);
void setTime(const std::string &path, long seconds, long nanoseconds);
// "seconds.nanoseconds" of the modification.
std::string timeOf(const std::string &path);
// The names below 'root', sorted, each with '/' behind directories and '@'
// behind links, separated by spaces.
std::string tree(const std::string &root);

// The extended attributes. setAttribute() is false where the file system has
// none.
bool setAttribute(const std::string &path, const std::string &name,
                  const std::string &value);
// "name=value" of each, sorted and separated by spaces.
std::string attributes(const std::string &path);

} // namespace harness

#endif // OSXCROSS_DITTO_TESTS_HARNESS_RUN_H
