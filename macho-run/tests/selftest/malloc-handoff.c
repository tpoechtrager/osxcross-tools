// Threads allocate blocks and hand them to others that check and free them, through a queue of fixed length. The live
// set is small all the time, so the heap must not grow after the start, and the totals of malloc_zone_statistics are
// right in the end. BLOCKS is the number of blocks of each pair; more than 2097152 move more than 2 GB from one thread
// to another, which the counters of a 32-bit program must stand.
#include "malloc-test.h"

#define PAIRS 2
#define SLOTS 256
#define REGIONS 16 /* of 1 MB each */

static long blocks;
static struct queue {
  unsigned* volatile slot[SLOTS];
  uintptr_t seen[REGIONS]; /* that the blocks came from */
  int regions, early_regions;
} queues[PAIRS];

static size_t size_of(long i) {
  return i % 8 ? 1024 : 16 + (size_t)(i / 8 % 64) * 16;
}

static void see(struct queue* q, const void* p) {
  uintptr_t region = (uintptr_t)p >> 20;

  for (int i = 0; i < q->regions; i++)
    if (q->seen[i] == region)
      return;
  CHECK(q->regions < REGIONS);
  q->seen[q->regions++] = region;
}

static void* produce(void* arg) {
  struct queue* q = arg;

  for (long i = 0; i < blocks; i++) {
    unsigned* volatile* s = &q->slot[i % SLOTS];
    size_t words = size_of(i) / sizeof(unsigned);
    unsigned* p = alloc(size_of(i));

    CHECK(p);
    p[0] = (unsigned)i;
    p[words - 1] = ~(unsigned)i;
    p[1] = (unsigned)(q - queues);
    see(q, p);
    if (i == blocks / 10)
      q->early_regions = q->regions;
    while (__atomic_load_n(s, __ATOMIC_ACQUIRE))
      sched_yield();
    __atomic_store_n(s, p, __ATOMIC_RELEASE);
  }
  return NULL;
}

static void* consume(void* arg) {
  struct queue* q = arg;

  for (long i = 0; i < blocks; i++) {
    unsigned* volatile* s = &q->slot[i % SLOTS];
    size_t words = size_of(i) / sizeof(unsigned);
    unsigned* p;

    while (!(p = __atomic_load_n(s, __ATOMIC_ACQUIRE)))
      sched_yield();
    __atomic_store_n(s, NULL, __ATOMIC_RELEASE);
    CHECK(p[0] == (unsigned)i && p[words - 1] == ~(unsigned)i && p[1] == (unsigned)(q - queues));
    release(p);
  }
  return NULL;
}

static void run(long n) {
  pthread_t t[2 * PAIRS];

  blocks = n;
  memset(queues, 0, sizeof queues);
  for (int i = 0; i < 2 * PAIRS; i++)
    CHECK(pthread_create(&t[i], NULL, i % 2 ? consume : produce, &queues[i / 2]) == 0);
  for (int i = 0; i < 2 * PAIRS; i++)
    CHECK(pthread_join(t[i], NULL) == 0);
}

int main(void) {
  run(100); /* the C library allocates the records of the threads once */

  malloc_statistics_t before = heap_statistics();
  run(setting("BLOCKS", 20000));
  malloc_statistics_t after = heap_statistics();

  CHECK(after.blocks_in_use == before.blocks_in_use && after.size_in_use == before.size_in_use);
  /* The queues hold up to 512 KB. The maximum counts what the caches of the four threads got and gave with a delay, usually
     up to 2 MB each. All blocks together are 37 MB. */
  CHECK(after.max_size_in_use < 10 << 20);
  for (int i = 0; i < PAIRS; i++)
    CHECK(queues[i].regions <= queues[i].early_regions + 3);
  puts("malloc-handoff: ok");
  return 0;
}
