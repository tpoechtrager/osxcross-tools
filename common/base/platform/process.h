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

#ifndef OSXCROSS_COMMON_BASE_PLATFORM_PROCESS_H
#define OSXCROSS_COMMON_BASE_PLATFORM_PROCESS_H

// Running other programs. POSIX only: there is no win32 implementation.
//
// captureOutput() and startProcess() start a child with fork() and exec. The
// child gets /dev/null as standard input and the pipe of the function as its
// output. It also inherits every other descriptor of this process that is not
// marked FD_CLOEXEC; the functions do not close them. fork() is not safe while
// other threads of this process fork or change descriptors at the same time:
// do not call these functions then.

#include <string>
#include <vector>

namespace platform {

// Runs args[0], found in PATH if it has no '/', with the environment of
// this process, and returns its standard output in output. Standard error
// goes to /dev/null. exitCode is the exit code, or -1 if the program could
// not be started or was ended by a signal. False if the program could not
// be started.
bool captureOutput(const std::vector<std::string> &args, std::string &output,
                   int &exitCode);

// A program that runs while this process does other work. Its standard
// output and standard error go into one pipe, which waitForAny() reads.
//
// Ownership: after a successful startProcess(), outputFD is a descriptor
// that the caller owns, and pid is a child that the caller has to reap.
// waitForAny() does both when the output of a process ends: it closes
// outputFD (and sets it to -1), reaps the child and sets exitCode. A process
// that is not passed to waitForAny() until its output ends keeps its
// descriptor and stays a zombie until this process ends.
struct Process {
  Process() : pid(-1), outputFD(-1), exitCode(-1) {}

  int pid;
  int outputFD;
  std::string output;
  int exitCode; // once it has ended; -1 if a signal ended it
};

// Starts args[0], found in PATH if it has no '/', in the directory dir.
// The environment is that of this process with the NAME=value entries of
// env added or replaced; an entry NAME without '=' removes the variable.
// PATH in env also applies to finding the program.
// Standard input is /dev/null. False with a message if the program cannot
// be started.
bool startProcess(const std::vector<std::string> &args, const std::string &dir,
                  const std::vector<std::string> &env, Process &process,
                  std::string &error);

// Reads the output of the running processes until the output of one of them
// ends, and returns its index in 'running'; that process is reaped and its
// exitCode is set (-1 if a signal ended it). The processes must have been
// started and not have ended yet, and 'running' must not be empty.
size_t waitForAny(const std::vector<Process *> &running);

// Replaces this process with the program 'path', which is not looked up in
// PATH, with the arguments 'args' (args[0] is the name that it gets). Returns
// only if that fails, with a message.
void replaceProcess(const std::string &path,
                    const std::vector<std::string> &args, std::string &error);

// The path of the program that is running; "" if the system does not tell it
// (only Linux and macOS do here).
std::string getExecutablePath();

} // namespace platform

#endif // OSXCROSS_COMMON_BASE_PLATFORM_PROCESS_H
