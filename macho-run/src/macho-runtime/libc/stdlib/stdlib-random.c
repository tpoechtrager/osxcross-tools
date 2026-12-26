/* rand, random and their relatives with the sequences of macOS (Libc's rand.c and random.c): the same seed
   gives the same numbers. */
#include <mrun-fork.h>
#include <stddef.h>
#include <stdint.h>
#include <errno.h>

extern void mrun_lock(volatile int* lock);
extern void mrun_unlock(volatile int* lock);
extern long write(int, const void*, unsigned long);

static volatile int rand_lock;
MRUN_FORK_LOCK(rand_lock, MRUN_RANK_VALUE);

/* rand_r: Park and Miller's minimal standard generator, with the seed taken as unsigned 32 bits. */
int rand_r(unsigned* ctx) {
  int64_t hi, lo, x;

  if (*ctx == 0)
    *ctx = 123459876;
  hi = *ctx / 127773;
  lo = *ctx % 127773;
  x = 16807 * lo - 2836 * hi;
  if (x < 0)
    x += 0x7fffffff;
  *ctx = (unsigned)x;
  return (int)(x % 0x80000000LL);
}

static unsigned rand_next = 1;

void srand(unsigned seed) {
  mrun_lock(&rand_lock);
  rand_next = seed;
  mrun_unlock(&rand_lock);
}

int rand(void) {
  mrun_lock(&rand_lock);
  int r = rand_r(&rand_next);
  mrun_unlock(&rand_lock);
  return r;
}

/* random: the additive feedback generator of 4.3BSD, TYPE_0 to TYPE_4 by the size of the state. */
#define MAX_TYPES 5
#define TYPE_0 0
#define TYPE_3 3
static const int degrees[MAX_TYPES] = {0, 7, 15, 31, 63};
static const int seps[MAX_TYPES] = {0, 3, 1, 3, 1};

static uint32_t randtbl[32] = {
    TYPE_3,     0x991539b1, 0x16a5bce3, 0x6774a4cd, 0x3e01511e, 0x4e508aaa, 0x61048c05, 0xf5500617,
    0x846b7115, 0x6a19892c, 0x896a97af, 0xdb48f936, 0x14898454, 0x37ffd106, 0xb58bff9c, 0x59e17104,
    0xcf918a49, 0x09378c83, 0x52c7a471, 0x8d293ea9, 0x1f4fc301, 0xc3db71be, 0x39b44e1c, 0xf8a44ef9,
    0x4c8b80b1, 0x19edc328, 0x87bf4bdd, 0xc9b240e5, 0xe9ee4b1b, 0x4382aee7, 0x535b6b41, 0xf3bec5da};
static uint32_t* fptr = &randtbl[4];
static uint32_t* rptr = &randtbl[1];
static uint32_t* state = &randtbl[1];
static int rand_type = TYPE_3, rand_deg = 31, rand_sep = 3;
static uint32_t* end_ptr = &randtbl[32];

static uint32_t good_rand(int32_t x) {
  int32_t hi, lo;

  if (x == 0)
    x = 123459876;
  hi = x / 127773;
  lo = x % 127773;
  x = 16807 * lo - 2836 * hi;
  if (x < 0)
    x += 0x7fffffff;
  return (uint32_t)x;
}

static long random_locked(void) {
  uint32_t i;

  if (rand_type == TYPE_0) {
    state[0] = i = good_rand((int32_t)state[0]);
  } else {
    *fptr += *rptr;
    i = (*fptr >> 1) & 0x7fffffff;
    if (++fptr >= end_ptr) {
      fptr = state;
      ++rptr;
    } else if (++rptr >= end_ptr) {
      rptr = state;
    }
  }
  return (long)i;
}

static void srandom_locked(unsigned x) {
  int i, lim;

  state[0] = x;
  if (rand_type == TYPE_0) {
    lim = 50;
  } else {
    for (i = 1; i < rand_deg; i++)
      state[i] = good_rand((int32_t)state[i - 1]);
    fptr = &state[rand_sep];
    rptr = &state[0];
    lim = 10 * rand_deg;
  }
  for (i = 0; i < lim; i++)
    (void)random_locked();
}

long random(void) {
  mrun_lock(&rand_lock);
  long r = random_locked();
  mrun_unlock(&rand_lock);
  return r;
}

void srandom(unsigned x) {
  mrun_lock(&rand_lock);
  srandom_locked(x);
  mrun_unlock(&rand_lock);
}

static void save_state(void) {
  state[-1] = rand_type == TYPE_0 ? (uint32_t)rand_type : (uint32_t)(MAX_TYPES * (rptr - state) + rand_type);
}

char* initstate(unsigned seed, char* arg_state, size_t n) {
  char* ostate = (char*)&state[-1];

  if (n < 8) {
    char msg[] = "random: not enough state (0 bytes); ignored.\n";

    msg[26] = (char)('0' + n); /* n < 8 */
    write(2, msg, sizeof msg - 1);
    return 0;
  }
  mrun_lock(&rand_lock);
  save_state();
  if (n < 32)
    rand_type = 0;
  else if (n < 64)
    rand_type = 1;
  else if (n < 128)
    rand_type = 2;
  else if (n < 256)
    rand_type = 3;
  else
    rand_type = 4;
  rand_deg = degrees[rand_type];
  rand_sep = seps[rand_type];
  state = &((uint32_t*)arg_state)[1];
  end_ptr = &state[rand_deg];
  srandom_locked(seed);
  save_state();
  mrun_unlock(&rand_lock);
  return ostate;
}

char* setstate(const char* arg_state) {
  uint32_t* new_state = (uint32_t*)arg_state;
  uint32_t type = new_state[0] % MAX_TYPES, rear = new_state[0] / MAX_TYPES;
  char* ostate = (char*)&state[-1];

  mrun_lock(&rand_lock);
  save_state();
  rand_type = type;
  rand_deg = degrees[type];
  rand_sep = seps[type];
  state = &new_state[1];
  if (rand_type != TYPE_0) {
    rptr = &state[rear];
    fptr = &state[(rear + rand_sep) % rand_deg];
  }
  end_ptr = &state[rand_deg];
  mrun_unlock(&rand_lock);
  return ostate;
}
