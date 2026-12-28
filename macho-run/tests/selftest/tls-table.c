// x86_64: __tlv_bootstrap finds a thread-local variable that was used before in the table of the thread, without the C
// function. It changes no register but rax in both ways. Each thread has values of its own, also when it gets the
// number of a thread that has ended, on a stack of the program, while keys are destroyed, and in a child of fork.
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(x)                                           \
  do {                                                     \
    if (!(x)) {                                            \
      fprintf(stderr, "line %d: %s\n", __LINE__, #x);      \
      _exit(1);                                            \
    }                                                      \
  } while (0)

__thread int first = 7;
__thread int second = 8;
__thread char zeros[5000];

#ifdef __x86_64__
struct descriptor {
  void* (*get)(struct descriptor*);
  uintptr_t key, offset;
};

static struct descriptor* descriptor_of_first(void) {
  struct descriptor* d;

  __asm__("movq _first@TLVP(%%rip), %0" : "=r"(d));
  return d;
}

// Calls the function of the descriptor with a value in every register that a call may change.
static void* get(struct descriptor* d) {
  static const uint64_t in[2] __attribute__((aligned(16))) = {0x1122334455667788, 0x99aabbccddeeff00};
  uint64_t r[8], x[4][2];
  void* p;

  __asm__ volatile(
      "movdqa %[in], %%xmm0\n\tmovdqa %%xmm0, %%xmm1\n\tmovdqa %%xmm0, %%xmm6\n\tmovdqa %%xmm0, %%xmm7\n\t"
      "movl $1, %%esi\n\tmovl $2, %%edx\n\tmovl $3, %%ecx\n\tmovl $4, %%r8d\n\tmovl $5, %%r9d\n\tmovl $6, %%r10d\n\t"
      "movl $7, %%r11d\n\tmovq %[d], %%rdi\n\tcall *(%%rdi)\n\t"
      "movq %%rsi, %[r]\n\tmovq %%rdx, 8+%[r]\n\tmovq %%rcx, 16+%[r]\n\tmovq %%r8, 24+%[r]\n\tmovq %%r9, 32+%[r]\n\t"
      "movq %%r10, 40+%[r]\n\tmovq %%r11, 48+%[r]\n\tmovq %%rdi, 56+%[r]\n\t"
      "movdqu %%xmm0, %[x]\n\tmovdqu %%xmm1, 16+%[x]\n\tmovdqu %%xmm6, 32+%[x]\n\tmovdqu %%xmm7, 48+%[x]"
      : "=a"(p), [r] "=m"(r), [x] "=m"(x)
      : [in] "m"(in), [d] "b"(d)
      : "rsi", "rdx", "rcx", "r8", "r9", "r10", "r11", "rdi", "xmm0", "xmm1", "xmm6", "xmm7", "memory", "cc");
  for (unsigned i = 0; i < 7; i++)
    CHECK(r[i] == i + 1);
  CHECK(r[7] == (uintptr_t)d);
  for (int i = 0; i < 4; i++)
    CHECK(!memcmp(x[i], in, 16));
  return p;
}

// The table has an entry for the image now: the key is its place, and %gs:-24 the address of the table.
static void check_table(void) {
  struct descriptor* d = descriptor_of_first();
  char *table, *block;

  CHECK(d->key && d->key % 8 == 0 && d->key <= 256 * 8);
  __asm__ volatile("movq %%gs:-24, %0" : "=r"(table));
  block = *(char**)(table + d->key);
  CHECK(block && block + d->offset == (char*)&first && get(d) == &first);
}
#else
static void check_table(void) {}
#endif

static pthread_key_t key;
static int late;

// A destructor uses the variables again.
static void at_end(void* arg) {
  CHECK(first == (int)(intptr_t)arg && second == 8);
  __atomic_add_fetch(&late, 1, __ATOMIC_SEQ_CST);
}

static void* thread(void* arg) {
  int id = (int)(intptr_t)arg;

#ifdef __x86_64__
  struct descriptor* d = descriptor_of_first();
  void* p = get(d); /* the first use in this thread */

  CHECK(p == &first);
#endif
  CHECK(first == 7 && second == 8);
  for (unsigned i = 0; i < sizeof zeros; i++)
    CHECK(!zeros[i]);
  check_table();
  memset(zeros, 1, sizeof zeros);
  first = id;
  CHECK(pthread_setspecific(key, arg) == 0);
  for (int i = 0; i < 1000; i++) {
    CHECK(first == id);
    if (i % 100 == 0)
      sched_yield();
  }
  return &first;
}

static volatile sig_atomic_t handled;
static void on_signal(int s) {
  (void)s;
  CHECK(first == 1);
  check_table();
  handled = 1;
}

int main(void) {
  static char stack[64 * 1024];
  stack_t st = {.ss_sp = stack, .ss_size = sizeof stack};
  struct sigaction sa;
  pthread_t t[8];
  int status;

  CHECK(pthread_key_create(&key, at_end) == 0);
#ifdef __x86_64__
  CHECK(!descriptor_of_first()->key);
#endif
  CHECK(first == 7);
  check_table();
  first = 1;
  for (int round = 0; round < 20; round++) {
    for (int i = 0; i < 8; i++)
      CHECK(pthread_create(&t[i], NULL, thread, (void*)(intptr_t)(100 + i)) == 0);
    for (int i = 0; i < 8; i++)
      CHECK(pthread_join(t[i], NULL) == 0);
  }
  CHECK(late == 160 && first == 1);

  memset(&sa, 0, sizeof sa);
  sa.sa_handler = on_signal;
  sa.sa_flags = SA_ONSTACK;
  CHECK(sigaltstack(&st, NULL) == 0 && sigaction(SIGUSR1, &sa, NULL) == 0 && raise(SIGUSR1) == 0 && handled);

  pid_t pid = fork();
  CHECK(pid >= 0);
  if (!pid) {
    CHECK(first == 1);
    check_table();
    CHECK(pthread_create(&t[0], NULL, thread, (void*)5L) == 0 && pthread_join(t[0], NULL) == 0);
    CHECK(first == 1);
    _exit(0);
  }
  CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
  puts("tls-table: ok");
  return 0;
}
