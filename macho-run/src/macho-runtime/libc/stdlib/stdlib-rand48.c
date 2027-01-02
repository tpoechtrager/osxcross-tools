/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The 48-bit linear congruential generators of POSIX (drand48 and the others), as macOS has them. */
#include <mrun-fork.h>
#include <stddef.h>
#include <stdint.h>

extern void mrun_lock(volatile int* lock);
extern void mrun_unlock(volatile int* lock);

static volatile int rand48_lock;
MRUN_FORK_LOCK(rand48_lock, MRUN_RANK_VALUE);
static unsigned short x48[3] = {0x330e, 0xabcd, 0x1234};
static unsigned short a48[3] = {0xe66d, 0xdeec, 0x5};
static unsigned short c48 = 0xb;

static void next48(unsigned short x[3]) {
  uint64_t v = (uint64_t)x[0] | (uint64_t)x[1] << 16 | (uint64_t)x[2] << 32;
  uint64_t a = (uint64_t)a48[0] | (uint64_t)a48[1] << 16 | (uint64_t)a48[2] << 32;

  v = (a * v + c48) & 0xffffffffffffULL;
  x[0] = (unsigned short)v;
  x[1] = (unsigned short)(v >> 16);
  x[2] = (unsigned short)(v >> 32);
}

static double to_double(const unsigned short x[3]) {
  return ((x[0] / 65536.0 + x[1]) / 65536.0 + x[2]) / 65536.0;
}

double erand48(unsigned short xsubi[3]) {
  next48(xsubi);
  return to_double(xsubi);
}

long nrand48(unsigned short xsubi[3]) {
  next48(xsubi);
  return ((long)xsubi[2] << 15) + ((long)xsubi[1] >> 1);
}

long jrand48(unsigned short xsubi[3]) {
  next48(xsubi);
  return (long)(int32_t)(((uint32_t)xsubi[2] << 16) + xsubi[1]);
}

double drand48(void) {
  mrun_lock(&rand48_lock);
  double r = erand48(x48);
  mrun_unlock(&rand48_lock);
  return r;
}

long lrand48(void) {
  mrun_lock(&rand48_lock);
  long r = nrand48(x48);
  mrun_unlock(&rand48_lock);
  return r;
}

long mrand48(void) {
  mrun_lock(&rand48_lock);
  long r = jrand48(x48);
  mrun_unlock(&rand48_lock);
  return r;
}

static void reset48(void) {
  a48[0] = 0xe66d;
  a48[1] = 0xdeec;
  a48[2] = 0x5;
  c48 = 0xb;
}

void srand48(long seed) {
  mrun_lock(&rand48_lock);
  reset48();
  x48[0] = 0x330e;
  x48[1] = (unsigned short)seed;
  x48[2] = (unsigned short)((unsigned long)seed >> 16);
  mrun_unlock(&rand48_lock);
}

unsigned short* seed48(unsigned short xseed[3]) {
  static unsigned short sseed[3];

  mrun_lock(&rand48_lock);
  reset48();
  for (int i = 0; i < 3; i++) {
    sseed[i] = x48[i];
    x48[i] = xseed[i];
  }
  mrun_unlock(&rand48_lock);
  return sseed;
}

void lcong48(unsigned short p[7]) {
  mrun_lock(&rand48_lock);
  for (int i = 0; i < 3; i++) {
    x48[i] = p[i];
    a48[i] = p[3 + i];
  }
  c48 = p[6];
  mrun_unlock(&rand48_lock);
}
