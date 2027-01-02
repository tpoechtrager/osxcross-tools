/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* creat, renamex_np, renameatx_np and the clonefileat family. renameatx_np is done by the loader
   (src/loader/syscalls/files/rename.cpp). No host file system clones through this runtime: clonefileat and
   fclonefileat fail with ENOTSUP like clonefile (posix-misc.c), and the caller copies the data. */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>

#ifndef AT_FDCWD /* iOS SDKs before 8 */
#define AT_FDCWD -2
#endif

extern long mrun_renamex(const int64_t*);

int creat(const char* path, mode_t mode) {
  return open(path, O_WRONLY | O_CREAT | O_TRUNC, mode);
}

int renameatx_np(int fromfd, const char* from, int tofd, const char* to, unsigned flags) {
  const int64_t block[5] = {fromfd, (int64_t)(uintptr_t)from, tofd, (int64_t)(uintptr_t)to, flags};
  long r = mrun_renamex(block);

  if (r < 0) {
    errno = (int)-r;
    return -1;
  }

  return 0;
}

int renamex_np(const char* from, const char* to, unsigned flags) {
  return renameatx_np(AT_FDCWD, from, AT_FDCWD, to, flags);
}

int clonefileat(int fromfd, const char* from, int tofd, const char* to, unsigned flags) {
  (void)fromfd;
  (void)from;
  (void)tofd;
  (void)to;
  (void)flags;
  errno = ENOTSUP;
  return -1;
}

int fclonefileat(int fd, int tofd, const char* to, unsigned flags) {
  (void)fd;
  (void)tofd;
  (void)to;
  (void)flags;
  errno = ENOTSUP;
  return -1;
}
