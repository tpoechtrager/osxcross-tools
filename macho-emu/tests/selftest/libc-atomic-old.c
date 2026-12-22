/* <libkern/OSAtomic.h>: the values the functions return, the spin locks, and the queues, also from several
   threads at once. The exit code is the line of the first failed check. */
#pragma clang diagnostic ignored "-Wdeprecated-declarations" /* the whole header is deprecated */
#include <TargetConditionals.h>
#include <libkern/OSAtomic.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#define CHECK(c)     \
  do {               \
    if (!(c))        \
      exit(__LINE__ % 100 + 1); \
  } while (0)

/* The SDK of iOS 4.2 has no 64-bit operations for arm and old macros only; the newer ones declare all. */
typedef int64_t __attribute__((aligned(8))) i64a;

struct node {
  int value;
  struct node* link;
};

static volatile int32_t counter;
static volatile i64a counter64;
static OSSpinLock lock = OS_SPINLOCK_INIT;
static long plain;
static OSQueueHead queue = OS_ATOMIC_QUEUE_INIT;
static struct node nodes[4][200];

static void* work(void* arg) {
  struct node* n = nodes[(intptr_t)arg];

  for (int i = 0; i < 200; i++) {
    OSAtomicIncrement32(&counter);
    OSAtomicAdd64Barrier(0x100000001LL, &counter64);
    OSSpinLockLock(&lock);
    plain++;
    OSSpinLockUnlock(&lock);
    n[i].value = 1;
    OSAtomicEnqueue(&queue, &n[i], offsetof(struct node, link));
  }

  return NULL;
}

int main(void) {
  volatile int32_t v = 5;
  volatile uint32_t u = 0xf0;
  volatile i64a w = 0x1ffffffffLL;

  CHECK(OSAtomicAdd32(3, &v) == 8);
  CHECK(OSAtomicAdd32Barrier(-10, &v) == -2);
  CHECK(OSAtomicIncrement32Barrier(&v) == -1);
  CHECK(OSAtomicDecrement32(&v) == -2);
  CHECK(OSAtomicAdd64(1, &w) == 0x200000000LL);
  CHECK(OSAtomicDecrement64(&w) == 0x1ffffffffLL);
  CHECK(OSAtomicIncrement64Barrier(&w) == 0x200000000LL);
  CHECK(OSAtomicOr32(0x0f, &u) == 0xff);
  CHECK(OSAtomicAnd32Barrier(0x3c, &u) == 0x3c);
  CHECK(OSAtomicXor32(0xff, &u) == 0xc3);
  CHECK(OSAtomicOr32Orig(0x10, &u) == 0xc3 && u == 0xd3);
  CHECK(OSAtomicAnd32OrigBarrier(0x0f, &u) == 0xd3 && u == 0x03);
  CHECK(OSAtomicXor32Orig(0x01, &u) == 0x03 && u == 0x02);

  v = 1;
  CHECK(!OSAtomicCompareAndSwap32(2, 3, &v) && v == 1);
  CHECK(OSAtomicCompareAndSwap32Barrier(1, 3, &v) && v == 3);
  CHECK(!OSAtomicCompareAndSwap64(1, 2, &w) && OSAtomicCompareAndSwap64Barrier(0x200000000LL, 7, &w) && w == 7);
  volatile int vi = 4;
  volatile long vl = 4;
  void* volatile vp = (void*)&v;
  CHECK(OSAtomicCompareAndSwapInt(4, 5, &vi) && vi == 5);
  CHECK(!OSAtomicCompareAndSwapLongBarrier(5, 6, &vl) && OSAtomicCompareAndSwapLong(4, 6, &vl) && vl == 6);
  CHECK(OSAtomicCompareAndSwapPtr((void*)&v, (void*)&u, &vp) && vp == (void*)&u);
  CHECK(!OSAtomicCompareAndSwapPtrBarrier((void*)&v, NULL, &vp));

  unsigned char bits[3] = {0, 0, 0};
  CHECK(!OSAtomicTestAndSet(0, bits) && bits[0] == 0x80);
  CHECK(!OSAtomicTestAndSetBarrier(15, bits) && bits[1] == 0x01);
  CHECK(OSAtomicTestAndSet(15, bits) && OSAtomicTestAndClear(15, bits) && bits[1] == 0);
  CHECK(!OSAtomicTestAndClearBarrier(17, bits) && bits[2] == 0);
  OSMemoryBarrier();

  OSSpinLock l = OS_SPINLOCK_INIT;
  CHECK(OSSpinLockTry(&l));
  CHECK(!OSSpinLockTry(&l));
  OSSpinLockUnlock(&l);
  CHECK(OSSpinLockTry(&l));

  struct node a, b;
  OSQueueHead q = OS_ATOMIC_QUEUE_INIT;
  CHECK(!OSAtomicDequeue(&q, offsetof(struct node, link)));
  OSAtomicEnqueue(&q, &a, offsetof(struct node, link));
  OSAtomicEnqueue(&q, &b, offsetof(struct node, link));
  CHECK(OSAtomicDequeue(&q, offsetof(struct node, link)) == &b);
  CHECK(OSAtomicDequeue(&q, offsetof(struct node, link)) == &a);
  CHECK(!OSAtomicDequeue(&q, offsetof(struct node, link)));

#if TARGET_OS_OSX
  OSFifoQueueHead f = OS_ATOMIC_FIFO_QUEUE_INIT;
  CHECK(!OSAtomicFifoDequeue(&f, offsetof(struct node, link)));
  OSAtomicFifoEnqueue(&f, &a, offsetof(struct node, link));
  OSAtomicFifoEnqueue(&f, &b, offsetof(struct node, link));
  CHECK(OSAtomicFifoDequeue(&f, offsetof(struct node, link)) == &a);
  CHECK(OSAtomicFifoDequeue(&f, offsetof(struct node, link)) == &b);
  CHECK(!OSAtomicFifoDequeue(&f, offsetof(struct node, link)));
  OSAtomicFifoEnqueue(&f, &b, offsetof(struct node, link));
  CHECK(OSAtomicFifoDequeue(&f, offsetof(struct node, link)) == &b);
#endif

  pthread_t t[4];
  for (int i = 0; i < 4; i++)
    CHECK(!pthread_create(&t[i], NULL, work, (void*)(intptr_t)i));
  for (int i = 0; i < 4; i++)
    pthread_join(t[i], NULL);
  CHECK(counter == 800 && plain == 800 && counter64 == 800 * 0x100000001LL);
  int seen = 0;
  struct node* n;
  while ((n = OSAtomicDequeue(&queue, offsetof(struct node, link))))
    seen += n->value;
  CHECK(seen == 800);
  return 0;
}
