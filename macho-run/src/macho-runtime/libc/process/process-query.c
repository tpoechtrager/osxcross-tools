/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Questions about the peer of a socket and the session of a terminal. */
#include <errno.h>
#include <stdint.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <termios.h>
#include <unistd.h>
#include <mrun-extras.h>

static long ask(int op, int fd, void* buffer) {
  uint64_t block[8] = {(uint64_t)(int64_t)fd, (uint64_t)(uintptr_t)buffer, 0, 0, 0, 0, 0, 0};
  long r = mrun_extras(op, block);

  if (r < 0) {
    errno = (int)-r;
    return -1;
  }

  return r;
}

int getpeereid(int fd, uid_t* uid, gid_t* gid) {
  uint32_t id[2];

  if (ask(EXTRAS_PEERCRED, fd, id))
    return -1;
  *uid = id[0];
  *gid = id[1];
  return 0;
}

pid_t tcgetsid(int fd) {
  pid_t pgrp = tcgetpgrp(fd);

  return pgrp < 0 ? -1 : getsid(pgrp);
}
