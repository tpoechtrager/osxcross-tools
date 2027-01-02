/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* __mmap and __munmap: the system call entries of libsystem_kernel, which AddressSanitizer calls to map its own
   memory without its interceptors of mmap and munmap. */
#include <errno.h>
#include <stddef.h>
#include <stdint.h>

extern long mrun_mmap(const int64_t*);
extern long mrun_munmap(void*, size_t);

void* __mmap(void* addr, size_t len, int prot, int flags, int fd, int64_t offset) {
  int64_t b[6] = {(int64_t)(uintptr_t)addr, (int64_t)len, prot, flags, fd, offset};
  long r = mrun_mmap(b);

  if (r < 0 && r > -4096) {
    errno = (int)-r;
    return (void*)-1;
  }

  return (void*)r;
}

int __munmap(void* p, size_t n) {
  long r = mrun_munmap(p, n);

  if (r < 0) {
    errno = (int)-r;
    return -1;
  }

  return 0;
}
