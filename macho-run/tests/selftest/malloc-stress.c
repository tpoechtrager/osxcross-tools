// More threads than the heap has caches allocate, resize, clear and free blocks of all classes and pass them to each
// other. Every byte is checked when a block changes its owner, its size, or is freed. After each round, all blocks are
// free again, and with the heap checks (heapcheck/) malloc_zone_statistics looks at all lists. ROUNDS, STEPS and THREADS
// come from the environment.
#include "malloc-test.h"

#define OWN 64
#define SHARED 512

struct block {
  void* p;
  size_t n;
  unsigned owner;
};

static long steps;
static struct block* shared[SHARED]; /* any thread takes them and puts others there */

static size_t random_size(unsigned* x) {
  unsigned r = next_random(x);

  switch (r % 64) {
    case 0: return r % 300000;                   /* also above the classes of the caches */
    case 1: case 2: case 3: return r % 40000;
    case 4: case 5: case 6: case 7: return r % 4096;
    default: return r % 1100;
  }
}

static void check_block(const struct block* b) {
  CHECK(malloc_size(b->p) >= b->n && !((uintptr_t)b->p & 15));
  CHECK(intact(b->p, b->n, b->owner));
}

static void get_block(struct block* b, unsigned owner, unsigned* x) {
  b->n = random_size(x);
  b->owner = owner;
  if (next_random(x) % 4) {
    CHECK((b->p = alloc(b->n)));
  } else {
    CHECK((b->p = alloc_zero(1, b->n)));
    for (size_t i = 0; i < b->n; i++)
      CHECK(!((char*)b->p)[i]);
  }
  fill(b->p, b->n, owner);
}

static void resize_block(struct block* b, unsigned* x) {
  size_t n = random_size(x), same = n < b->n ? n : b->n;
  uintptr_t old = (uintptr_t)b->p;

  /* The pattern depends on the address, so the copy is compared with that of the old one. */
  CHECK((b->p = resize(b->p, n ? n : 1)));
  for (size_t i = 0; i < same; i++)
    CHECK(((unsigned char*)b->p)[i] == pattern((void*)old, i, b->owner));
  b->n = n;
  fill(b->p, n, b->owner);
}

static void* work(void* arg) {
  unsigned id = (unsigned)(uintptr_t)arg, x = id * 2654435761u + 1;
  struct block own[OWN] = {{0}};

  for (long s = 0; s < steps; s++) {
    struct block* b = &own[next_random(&x) % OWN];

    if (!b->p) {
      get_block(b, id, &x);
      continue;
    }
    check_block(b);
    switch (next_random(&x) % 4) {
      case 0:
        resize_block(b, &x);
        break;
      case 1: {
        struct block* to = alloc(sizeof *to);

        *to = *b;
        to = __atomic_exchange_n(&shared[next_random(&x) % SHARED], to, __ATOMIC_ACQ_REL);
        b->p = NULL;
        if (to) {
          *b = *to;
          release(to);
          check_block(b);
        }
        break;
      }
      default:
        release(b->p);
        b->p = NULL;
    }
  }
  for (int i = 0; i < OWN; i++)
    if (own[i].p) {
      check_block(&own[i]);
      release(own[i].p);
    }
  return NULL;
}

int main(void) {
  own_caches();

  long rounds = setting("ROUNDS", 3), threads = setting("THREADS", 140);
  static pthread_t t[1000];

  CHECK(threads <= 1000);
  steps = setting("STEPS", 400);
  for (long r = 0; r < rounds; r++) {
    malloc_statistics_t before = heap_statistics();

    for (long i = 0; i < threads; i++)
      CHECK(pthread_create(&t[i], NULL, work, (void*)(uintptr_t)(r * threads + i + 1)) == 0);
    for (long i = 0; i < threads; i++)
      CHECK(pthread_join(t[i], NULL) == 0);
    for (int i = 0; i < SHARED; i++)
      if (shared[i]) {
        check_block(shared[i]);
        release(shared[i]->p);
        release(shared[i]);
        shared[i] = NULL;
      }

    malloc_statistics_t after = heap_statistics();
    CHECK(r == 0 || (after.blocks_in_use == before.blocks_in_use && after.size_in_use == before.size_in_use));
  }
  puts("malloc-stress: ok");
  return 0;
}
