/* Threads that call _dyld_register_func_for_add_image at the same time: dlopen calls every one of them.
   Each round is a child process with an empty list of its own. */
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <pthread.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

#define N 4
#define EACH 8
static volatile int ready, armed, calls;

#define F(n)                                                              \
  static void f##n(const struct mach_header* m, intptr_t s) {             \
    (void)m, (void)s;                                                     \
    if (armed)                                                            \
      __atomic_fetch_add(&calls, 1, __ATOMIC_SEQ_CST);                    \
  }
F(0) F(1) F(2) F(3) F(4) F(5) F(6) F(7)
static void (*f[EACH])(const struct mach_header*, intptr_t) = {f0, f1, f2, f3, f4, f5, f6, f7};

static void* work(void* a) {
  __atomic_add_fetch(&ready, 1, __ATOMIC_SEQ_CST);
  while (ready != N)
    ;
  for (int i = 0; i < EACH; i++)
    _dyld_register_func_for_add_image(f[i]);
  return a;
}

static int round_of_threads(void) {
  pthread_t t[N];

  for (int i = 0; i < N; i++)
    if (pthread_create(&t[i], 0, work, 0))
      return 2;
  for (int i = 0; i < N; i++)
    pthread_join(t[i], 0);

  armed = 1;
  if (!dlopen("@executable_path/sub/libdldep.dylib", RTLD_NOW)) {
    puts(dlerror());
    return 3;
  }
  if (calls != N * EACH)
    printf("%d of %d callbacks ran\n", calls, N * EACH);
  return calls != N * EACH;
}

int main(void) {
  for (int r = 0; r < 20; r++) {
    int st = 0;
    pid_t p = fork();

    if (!p) {
      int rc = round_of_threads();
      fflush(stdout);
      _exit(rc);
    }
    if (p < 0 || waitpid(p, &st, 0) != p || st)
      return 1;
  }
  return 0;
}
