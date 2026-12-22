/* Calls through function pointers: in initialized data, from the C library, passed to it as callbacks, through a weak
   import that is missing, after setjmp and makecontext, and to blocks. Exits with the number of the check that failed. */
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE
#include <Block.h>
#include <dispatch/dispatch.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#include <unistd.h>
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

#define CHECK(n, cond) \
  do { \
    if (!(cond)) { \
      printf("check %d failed\n", n); \
      exit(n); \
    } \
  } while (0)

extern int not_there(int) __attribute__((weak_import));

static int add(int a, int b) {
  return a + b;
}

static int sub(int a, int b) {
  return a - b;
}

static int descending(const void* a, const void* b) {
  return *(const int*)b - *(const int*)a;
}

struct op {
  const char* name;
  int (*fn)(int, int);
};

static struct op ops[] = {{"add", add}, {"sub", sub}};
static int (*const table[])(int, int) = {add, sub, 0};
static int (*print)(const char*, ...) = printf;
static int (*missing)(int) = not_there;
static size_t (*length)(const char*) = strlen;
static const char* text = &"12345"[1]; /* a pointer without a signature, with an addend */

static jmp_buf jump;

__attribute__((noinline)) static void leave(int depth) {
  if (depth)
    leave(depth - 1);
  else
    longjmp(jump, 7);
  __asm__ volatile("");
}

static ucontext_t main_context, other;
static int context_arg;

static void context_entry(int v) {
  context_arg = v;
  swapcontext(&other, &main_context);
  context_arg++;
}

static int at_exit_ran;

static void at_exit(void) {
  at_exit_ran = 1;
  write(1, "atexit\n", 7);
}

static int counter;

__attribute__((constructor)) static void constructor(void) {
  counter = 100;
}

int main(void) {
  int v[] = {3, 9, 1, 7}, key = 7;

  setvbuf(stdout, 0, _IONBF, 0);
  CHECK(1, counter == 100);
  CHECK(2, ops[0].fn(2, 3) == 5 && ops[1].fn(2, 3) == -1 && table[1](9, 4) == 5 && !table[2]);
  CHECK(3, !missing && !not_there);
  CHECK(4, length(text) == 4 && *text == '2');
  qsort(v, 4, sizeof *v, descending);
  CHECK(5, v[0] == 9 && v[3] == 1);
  CHECK(6, bsearch(&key, v, 4, sizeof *v, descending) == &v[1]);
  print("print %d\n", 1);

  volatile int calls = 0;
  int r = setjmp(jump);

  calls++;
  if (!r)
    leave(5);
  CHECK(7, r == 7 && calls == 2);

  static char stack[65536];

  getcontext(&other);
  other.uc_stack.ss_sp = stack;
  other.uc_stack.ss_size = sizeof stack;
  other.uc_link = &main_context;
  makecontext(&other, (void (*)(void))context_entry, 1, 41);
  CHECK(8, !swapcontext(&main_context, &other) && context_arg == 41);
  CHECK(9, !swapcontext(&main_context, &other) && context_arg == 42);

  __block int sum = 0;
  int (^blk)(int) = Block_copy(^(int x) {
    sum += x + key;
    return sum;
  });

  CHECK(10, blk(1) == 8 && blk(2) == 17 && sum == 17);
  dispatch_queue_t q = dispatch_queue_create("test", 0);

  for (int i = 0; i < 10; i++)
    dispatch_async(q, ^{
      blk(0);
    });
  dispatch_sync(q, ^{
    sum++;
  });
  CHECK(11, sum == 17 + 70 + 1);
  Block_release(blk);
  dispatch_release(q);

  void* label = &&target;

  goto *label;
  CHECK(12, 0);
target:
  atexit(at_exit);
  puts("done");
  return 0;
}
