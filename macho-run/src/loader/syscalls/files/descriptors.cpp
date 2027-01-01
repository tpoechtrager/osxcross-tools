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

// The table of Descriptors (descriptors.h). No system calls of the program are
// served here.

#include "syscalls/files/descriptors.h"
#include "guest/darwin-flags.h"
#include <cstdlib>
#include <vector>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

bool Descriptors::belongsToLoader(int64_t fd) const {
  if (fd > 2)
    return !files.count((int)fd);

  return fd >= 0 && reserved.count((int)fd);
}

bool Descriptors::mayBeUsed(int64_t fd) const {
  return fd >= 0 && !belongsToLoader(fd);
}

bool Descriptors::isOpen(int fd) const {
  if (reserved.count(fd))
    return false;

  return files.count(fd) || (fd <= 2 && fcntl(fd, F_GETFD) >= 0);
}

bool Descriptors::openedByProgram(int fd) const {
  return fd >= 3 && files.count(fd);
}

bool Descriptors::hostDirectory(int64_t fd, int &out) const {
  if (fd == darwin::AtFdCwd) {
    out = AT_FDCWD;
    return true;
  }

  if (fd < 0 || fd >= 0x80000000ll || belongsToLoader(fd))
    return false;

  out = (int)fd;
  return true;
}

void Descriptors::add(int fd, bool closeOnExec) {
  files.insert(fd);
  setCloseOnExec(fd, closeOnExec);
}

void Descriptors::addAboveStandard(int fd) {
  if (fd > 2) {
    files.insert(fd);
    // the program's flag is applied at exec and spawn
    fcntl(fd, F_SETFD, FD_CLOEXEC);
  }
}

// close() of the program drops everything. dup2() keeps the entry of 'to' and
// replaces what belongs to it.
void Descriptors::closed(int fd) {
  listings.erase(fd);
  remove(fd);
  sockets.erase(fd);
  socketStates.erase(fd);
}

void Descriptors::remove(int fd) {
  files.erase(fd);
  cloexec.erase(fd);
}

void Descriptors::copySocketNotes(int from, int to) {
  const bool socket = sockets.count(from);

  if (socket)
    sockets.insert(to);
  else
    sockets.erase(to);

  if (socket || socketStates.count(from)) {
    // first, as this may throw
    const std::shared_ptr<SocketState> state = socketState(from);
    socketStates[to] = state;
  } else
    socketStates.erase(to);
}

std::shared_ptr<Descriptors::SocketState> &Descriptors::socketState(int fd) {
  auto found = socketStates.find(fd);

  // no entry without a state, also when there is no memory for one
  if (found == socketStates.end())
    found = socketStates.emplace(fd, std::make_shared<SocketState>()).first;

  return found->second;
}

void Descriptors::duplicatedByFcntl(int from, int to, bool closeOnExec) {
  if (to > 2)
    files.insert(to);
  else // 0 to 2 are never close-on-exec on the host
    fcntl(to, F_SETFD, 0);

  copySocketNotes(from, to);
  setCloseOnExec(to, closeOnExec);
}

void Descriptors::duplicatedByDup2(int from, int to) {
  if (from != to)
    listings.erase(to);

  addAboveStandard(to);

  if (from != to)
    cloexec.erase(to);

  copySocketNotes(from, to);
}

bool Descriptors::closesOnExec(int fd) const { return cloexec.count(fd); }

void Descriptors::setCloseOnExec(int fd, bool on) {
  if (on)
    cloexec.insert(fd);
  else
    cloexec.erase(fd);
}

bool Descriptors::isSocket(int fd) const { return sockets.count(fd); }

void Descriptors::markSocket(int fd) {
  sockets.insert(fd);
  socketStates.erase(fd); // a new socket
}

bool Descriptors::hasNoSigpipe(int fd) const {
  auto found = socketStates.find(fd);
  return found != socketStates.end() && found->second->noSigpipe;
}

void Descriptors::setNoSigpipe(int fd, bool on) {
  socketState(fd)->noSigpipe = on;
}

int Descriptors::shutSidesOf(int fd) const {
  auto found = socketStates.find(fd);
  return found == socketStates.end() ? 0 : found->second->shutSides;
}

void Descriptors::setShutSides(int fd, int sides) {
  socketState(fd)->shutSides = sides;
}

Descriptors::Listing *Descriptors::listing(int fd) {
  auto found = listings.find(fd);
  return found == listings.end() ? nullptr : &found->second;
}

Descriptors::Listing &Descriptors::addListing(int fd) {
  return listings.insert({fd, {}}).first->second;
}

// Descriptors that the parent left open across exec belong to the program, as
// on Darwin: pipes and files that another program passed to this one, or
// redirections of the shell. On the host they get close-on-exec like the
// others.
void Descriptors::adoptInherited() {
  std::vector<int> fds;
#ifdef __linux__
  if (DIR *d = opendir("/proc/self/fd")) {
    while (dirent *e = readdir(d))
      if (e->d_name[0] != '.')
        fds.push_back(atoi(e->d_name));

    closedir(d);
  }
#endif

  if (fds.empty()) {
    long max = sysconf(_SC_OPEN_MAX);

    for (int fd = 3; fd < (max > 0 && max < 65536 ? max : 65536); fd++)
      fds.push_back(fd);
  }

  // A standard descriptor can be a socket too, such as the channel to a parent.
  for (int fd = 0; fd <= 2; fd++) {
    struct stat st;

    if (fstat(fd, &st) == 0 && S_ISSOCK(st.st_mode))
      markSocket(fd);
  }

  for (int fd : fds) {
    int fl = fd > 2 ? fcntl(fd, F_GETFD) : -1;

    if (fl >= 0 && !(fl & FD_CLOEXEC)) {
      struct stat st;
      addAboveStandard(fd);

      if (fd > 2 && fstat(fd, &st) == 0 && S_ISSOCK(st.st_mode))
        markSocket(fd);
    }
  }
}

// Gives the host descriptors the program's FD_CLOEXEC state for an execve
// (on), or takes it back (off).
void Descriptors::inheritForExec(bool on) {
  for (int fd : files)
    if (fd > 2 && !closesOnExec(fd))
      fcntl(fd, F_SETFD, on ? 0 : FD_CLOEXEC);

  // A pipe or file that took the number of a closed standard descriptor was
  // made with close-on-exec on the host.
  for (int fd = 0; fd <= 2; fd++)
    fcntl(fd, F_SETFD, on && closesOnExec(fd) ? FD_CLOEXEC : 0);
}
