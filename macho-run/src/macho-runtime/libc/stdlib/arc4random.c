/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* arc4random and arc4random_buf: a generator in the program, seeded with random numbers of the host, as a call of the
   loader for each number takes several microseconds.

   It is the ChaCha20 block function of RFC 8439 with "fast key erasure": a key makes RANDOM_BLOCKS blocks of output, the
   first 32 bytes are the next key and overwrite this one, and each byte handed out is cleared.  The memory therefore
   says nothing about earlier numbers.  The key changes every time, so the nonce is always 0. */
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

extern unsigned long mrun_tself(void);
extern int mrun_entropy(void* buf, unsigned long n); /* n up to 256; 0 or a negative error */

#define RANDOM_BLOCKS 8
#define RANDOM_RESEED (1 << 20) /* bytes after which a generator takes a new seed from the host */
#define GENERATORS 64

/* A thread takes the generator of its number, or one after it if another thread holds that or a signal handler has
   interrupted the holder.  So nobody waits, and fork need not take the locks. */
static struct generator {
  volatile int lock;
  unsigned process; /* random_process at the last seed; 0: never */
  int left;         /* bytes until the next seed */
  unsigned have;    /* unused bytes at the end of out */
  union {
    uint32_t key[8];
    unsigned char out[RANDOM_BLOCKS * 64];
  } u;
} generators[GENERATORS];

/* Counted by the child of fork: it has the generators of its parent and must not use them as they are. */
static volatile unsigned random_process = 1;

void mrun_random_after_fork(void) {
  if (!++random_process)
    random_process = 1;
}

/* The block function of RFC 8439, 2.3.  The machine is little endian, as the RFC wants the words. */
void mrun_chacha20_block(const uint32_t state[16], uint32_t out[16]) {
  uint32_t x[16];

  for (int i = 0; i < 16; i++)
    x[i] = state[i];
#define ROTL(v, n) ((v) << (n) | (v) >> (32 - (n)))
#define QUARTER(a, b, c, d)                                                                 \
  (x[a] += x[b], x[d] = ROTL(x[d] ^ x[a], 16), x[c] += x[d], x[b] = ROTL(x[b] ^ x[c], 12), \
   x[a] += x[b], x[d] = ROTL(x[d] ^ x[a], 8), x[c] += x[d], x[b] = ROTL(x[b] ^ x[c], 7))
  for (int i = 0; i < 10; i++) {
    QUARTER(0, 4, 8, 12);
    QUARTER(1, 5, 9, 13);
    QUARTER(2, 6, 10, 14);
    QUARTER(3, 7, 11, 15);
    QUARTER(0, 5, 10, 15);
    QUARTER(1, 6, 11, 12);
    QUARTER(2, 7, 8, 13);
    QUARTER(3, 4, 9, 14);
  }
  for (int i = 0; i < 16; i++)
    out[i] = x[i] + state[i];
}

static void seed(void* p, size_t n) {
  if (mrun_entropy(p, n) != 0)
    abort();
}

/* New output for a generator that has none. */
static void refill(struct generator* g, unsigned process) {
  uint32_t state[16] = {0x61707865, 0x3320646e, 0x79622d32, 0x6b206574};

  if (g->process != process || g->left <= 0) {
    seed(g->u.key, sizeof g->u.key);
    g->process = process;
    g->left = RANDOM_RESEED;
  }

  for (int i = 0; i < 8; i++)
    state[4 + i] = g->u.key[i];
  for (; state[12] < RANDOM_BLOCKS; state[12]++)
    mrun_chacha20_block(state, (uint32_t*)g->u.out + 16 * state[12]);
  g->have = sizeof g->u.out - sizeof g->u.key;

  memset(state, 0, sizeof state);
  __asm__ volatile("" : : "r"(state) : "memory"); /* the compiler must not leave the memset out */
}

static void fill(unsigned char* p, size_t n, unsigned process) {
  const unsigned long first = mrun_tself();
  struct generator* g = 0;

  for (int i = 0; i < 8 && !g; i++) {
    struct generator* a = &generators[(first + i) % GENERATORS];
    int free = 0;

    if (__atomic_compare_exchange_n(&a->lock, &free, 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
      g = a;
  }

  if (!g) {
    for (size_t k; n; p += k, n -= k)
      seed(p, k = n < 256 ? n : 256);
    return;
  }

  while (n) {
    if (g->process != process || !g->have)
      refill(g, process);

    size_t k = n < g->have ? n : g->have;
    unsigned char* from = g->u.out + sizeof g->u.out - g->have;

    memcpy(p, from, k);
    memset(from, 0, k);
    g->have -= k;
    g->left -= (int)k;
    p += k;
    n -= k;
  }

  __atomic_store_n(&g->lock, 0, __ATOMIC_RELEASE);
}

void arc4random_buf(void* buf, size_t n) {
  unsigned process;

  /* Again if a signal handler has called fork meanwhile: the parent gets the same numbers. */
  do {
    process = random_process;
    fill(buf, n, process);
  } while (process != random_process);
}

uint32_t arc4random(void) {
  uint32_t r;

  arc4random_buf(&r, sizeof r);
  return r;
}
