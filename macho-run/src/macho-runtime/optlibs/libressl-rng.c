/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// The random numbers of LibreSSL (libressl.sh). Where the SDK lacks arc4random_buf, LibreSSL renames the arc4random
// functions to its own ones; these take arc4random of the runtime, which the host's getrandom seeds. The oldest
// iOS SDK has arc4random only.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

extern uint32_t arc4random(void);

uint32_t libressl_arc4random(void) {
  return arc4random();
}

void libressl_arc4random_buf(void* buf, size_t n) {
  unsigned char* p = buf;

  while (n) {
    uint32_t r = arc4random();
    size_t k = n < sizeof r ? n : sizeof r;
    memcpy(p, &r, k);
    p += k;
    n -= k;
  }
}
