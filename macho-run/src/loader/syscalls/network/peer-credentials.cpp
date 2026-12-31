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

// getpeereid of the program: the EXTRAS_PEERCRED operation of Call::Extras.
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "syscalls/files/descriptors.h"
#include "syscalls/network/peer-credentials.h"
#ifdef __linux__
#include <cerrno>
#include <sys/socket.h>
#include <unistd.h>

int64_t peerCredentials(Machine &machine, Descriptors &descriptors, int fd,
                        uint64_t out) {
  int domain = 0;
  struct ucred cred;
  socklen_t len = sizeof domain, credLen = sizeof cred;

  if (descriptors.belongsToLoader(fd)) {
    return -darwin::BAD_DESCRIPTOR;
  } else if (getsockopt(fd, SOL_SOCKET, SO_DOMAIN, &domain, &len) ||
             (domain == AF_UNIX &&
              getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &credLen))) {
    return -fileError(errno);
  } else if (domain != AF_UNIX) {
    return -fileError(EINVAL);
  } else if (cred.uid == (uid_t)-1) {
    // Linux answers for a socket without a peer too
    return -fileError(ENOTCONN);
  } else {
    uint32_t id[2] = {cred.uid, cred.gid};

    return machine.mem().store(out, id, sizeof id) ? 0 : -darwin::BAD_ADDRESS;
  }
}
#endif
