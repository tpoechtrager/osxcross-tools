/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* arc4random_uniform (div and its relatives are in stdlib.c). */
#include <stddef.h>
#include <stdint.h>

extern uint32_t arc4random(void);

/* No modulo bias: numbers below 2^32 % upper_bound are skipped. */
uint32_t arc4random_uniform(uint32_t upper_bound) {
  uint32_t r, min;

  if (upper_bound < 2)
    return 0;
  min = -upper_bound % upper_bound;
  do
    r = arc4random();
  while (r < min);
  return r % upper_bound;
}
