// getcontext, setcontext, makecontext and swapcontext: switching between two stacks, arguments of the function,
// uc_link, locals across the switches and the signal mask of a context. The exit code is the number of the first
// check that fails.
#define _XOPEN_SOURCE 600
#define _DARWIN_C_SOURCE
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

static ucontext_t main_context, job_context, finish_context;
static int steps, sum, finished;
static double scaled;

static void job(int a, int b, int c, int d, int e, int f, int g, int h, int i, int j) {
  volatile double x = a + 0.5;
  sum = a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j;
  for (int k = 0; k < 1000; k++) {
    char text[64];
    snprintf(text, sizeof text, "%.2f %d", x + k, k);
    if (atoi(strchr(text, ' ') + 1) != k || swapcontext(&job_context, &main_context))
      return;
    steps++;
  }
  scaled = x * 2;
}

static void no_arguments(void) {
  finished = 1;
}

int main(void) {
  static char stack[2][128 * 1024];

  CHECK(getcontext(&job_context) == 0);
  job_context.uc_stack.ss_sp = stack[0];
  job_context.uc_stack.ss_size = sizeof stack[0];
  job_context.uc_link = &main_context;
  makecontext(&job_context, (void (*)(void))job, 10, 1, 2, 3, 4, 5, 6, 7, 8, 9, -10);
  volatile int rounds = 0;
  int a = n * 3, b = n * 5, c = n * 7, d = n * 11;
  for (; rounds <= 1000; rounds++) {
    CHECK(swapcontext(&main_context, &job_context) == 0);
    n--;
  }
  CHECK(a == n * 3 - 3 && b == n * 5 - 5 && c == n * 7 - 7 && d == n * 11 - 11);
  CHECK(steps == 1000 && sum == 1 + 4 + 9 + 16 + 25 + 36 + 49 + 64 + 81 - 100 && scaled == 3.0);

  // uc_link and a function without arguments; getcontext returns a second time through setcontext.
  volatile int returns = 0;
  CHECK(getcontext(&finish_context) == 0);
  if (++returns == 1) {
    CHECK(getcontext(&job_context) == 0);
    job_context.uc_stack.ss_sp = stack[1];
    job_context.uc_stack.ss_size = sizeof stack[1];
    job_context.uc_link = &finish_context;
    makecontext(&job_context, no_arguments, 0);
    setcontext(&job_context);
    return 100;
  }
  CHECK(returns == 2 && finished == 1);

  sigset_t block, now;
  sigemptyset(&block);
  sigaddset(&block, SIGUSR1);
  volatile int masked = 0;
  CHECK(getcontext(&finish_context) == 0);
  if (!masked) {
    masked = 1;
    sigprocmask(SIG_BLOCK, &block, 0);
    setcontext(&finish_context);
    return 101;
  }
  CHECK(sigprocmask(SIG_BLOCK, 0, &now) == 0 && !sigismember(&now, SIGUSR1));
  return 0;
}
