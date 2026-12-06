/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


#ifndef OSXCROSS_XCODEBUILD_UTIL_PROCESS_H
#define OSXCROSS_XCODEBUILD_UTIL_PROCESS_H

// Running other programs.

#include <string>
#include <vector>

namespace util {

// Runs args[0], found in PATH if it has no '/', with the environment of
// this process, and returns its standard output in output. Standard error
// goes to /dev/null. exitCode is the exit code, or -1 if the program could
// not be started or was ended by a signal. False if the program could not
// be started.
bool captureOutput(const std::vector<std::string> &args, std::string &output,
                   int &exitCode);

// A program that runs while this process does other work. Its standard
// output and standard error go into one pipe, which waitForAny() reads.
struct Process {
  Process() : pid(-1), outputFD(-1), exitCode(-1) {}

  int pid;
  int outputFD;
  std::string output;
  int exitCode; // once it has ended; -1 if a signal ended it
};

// Starts args[0], found in PATH if it has no '/', in the directory dir.
// The environment is that of this process with the NAME=value entries of
// env added or replaced; PATH in env also applies to finding the program.
// Standard input is /dev/null. False with a message if the program cannot
// be started.
bool startProcess(const std::vector<std::string> &args, const std::string &dir,
                  const std::vector<std::string> &env, Process &process,
                  std::string &error);

// Reads the output of the running processes until one of them ends, and
// returns its index. The processes must have been started and must not
// have ended yet.
size_t waitForAny(const std::vector<Process *> &running);

} // namespace util

#endif // OSXCROSS_XCODEBUILD_UTIL_PROCESS_H
