/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* getiopolicy_np and setiopolicy_np: the policies are only kept, no I/O behaves differently. Which combinations
   exist, which may not be set (EPERM) and which values read back differently was measured on macOS 26. */
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <sys/resource.h>

#define TYPES 15

/* IOPOL_* of <sys/resource.h>; the old SDKs lack most of them. */
enum { SCOPE_PROCESS, SCOPE_THREAD, SCOPE_BG };
enum { POL_DEFAULT, POL_IMPORTANT, POL_THROTTLE = 3, POL_UTILITY };
enum { DATALESS_OFF = 1, DATALESS_ON };
#define P (1 << SCOPE_PROCESS)
#define T (1 << SCOPE_THREAD)
#define BG (1 << SCOPE_BG)

/* The scopes that can be read, those whose policy is not permitted to be set and the policies (a bit each) that can
   be set elsewhere. */
static const struct {
  unsigned char read, denied, values;
} types[TYPES] = {
    [0] = {P | T | BG, 0, 0x3f}, [1] = {P, P, 0x03},     [2] = {P | T, 0, 0x03},  [3] = {P | T, 0, 0x07},
    [4] = {P, P, 0x03},          [5] = {P, 0, 0x03},     [6] = {P, P, 0x03},      [7] = {P | T, P | T, 0},
    [8] = {P | T, P | T, 0x07},  [9] = {P, P, 0},        [10] = {P, P, 0},        [11] = {P, 0, 0x02},
    [12] = {P, 0, 0x02},         [13] = {P | T, P | T, 0x03}, [14] = {P | T, P | T, 0}};

/* The policies of the process and of the Darwin background scope, each plus 1 (0: the default). */
static unsigned char process_policy[TYPES], background_policy;

/* The types that a thread can set (disk, atime updates, dataless files): a byte each in the value of a key. */
extern int mrun_private_key_create(unsigned long*, void (*)(void*)); /* pthread-stubs.c */
static pthread_key_t key;
static pthread_once_t key_once = PTHREAD_ONCE_INIT;

static void make_key(void) {
  mrun_private_key_create(&key, 0);
}

static int shift(int type) {
  return type == 0 ? 0 : type == 2 ? 8 : 16;
}

int getiopolicy_np(int type, int scope) {
  unsigned v;

  if (type < 0 || type >= TYPES || scope < 0 || scope > 2 || !(types[type].read & (1 << scope))) {
    errno = EINVAL;
    return -1;
  }

  if (scope == SCOPE_BG)
    return background_policy ? background_policy - 1 : POL_UTILITY;
  if (scope == SCOPE_THREAD) {
    if (types[type].denied & T)
      return 0;
    pthread_once(&key_once, make_key);
    v = ((uintptr_t)pthread_getspecific(key) >> shift(type)) & 0xff;
    return v ? (int)v - 1 : 0;
  }
  v = __atomic_load_n(&process_policy[type], __ATOMIC_RELAXED);
  /* A process starts with the files of dataless folders materialized. */
  return v ? (int)v - 1 : type == 3 ? DATALESS_ON : 0;
}

int setiopolicy_np(int type, int scope, int policy) {
  unsigned stored;

  if (type < 0 || type >= TYPES || scope < 0 || scope > 2 || !(types[type].read & (1 << scope))) {
    errno = EINVAL;
    return -1;
  }

  /* values 0 marks the types that refuse every value with EPERM */
  if ((types[type].denied & (1 << scope)) && (!types[type].values || (policy >= 0 && policy < 8 &&
                                                                     (types[type].values >> policy & 1)))) {
    errno = EPERM;
    return -1;
  }

  if (policy < 0 || policy >= 8 || !(types[type].values >> policy & 1) ||
      (scope == SCOPE_BG && policy != POL_DEFAULT && policy != POL_THROTTLE &&
       policy != POL_UTILITY)) {
    errno = EINVAL;
    return -1;
  }

  stored = (unsigned)policy;
  if (type == 0 && policy == POL_IMPORTANT)
    stored = POL_DEFAULT;

  if (scope == SCOPE_BG) {
    background_policy = (unsigned char)((stored == POL_DEFAULT ? POL_UTILITY : stored) + 1);
  } else if (scope == SCOPE_THREAD) {
    uintptr_t all;

    pthread_once(&key_once, make_key);
    all = (uintptr_t)pthread_getspecific(key) & ~((uintptr_t)0xff << shift(type));
    pthread_setspecific(key, (void*)(all | (uintptr_t)(stored + 1) << shift(type)));
  } else {
    if (type == 3 && policy == POL_DEFAULT)
      stored = DATALESS_OFF;
    __atomic_store_n(&process_policy[type], (unsigned char)(stored + 1), __ATOMIC_RELAXED);
  }

  return 0;
}
