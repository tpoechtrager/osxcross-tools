/* Threads that call _dyld_register_func_for_add_image at the same time: dlopen calls every one of them.
   Each round is a child process with an empty list of its own. A callback that another callback registers while dlopen
   adds two images hears of each image once. Then fork while a thread holds the lock of
   dlopen: fork must not wait for it, and the child must be able to take it. */
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <pthread.h>
#include <signal.h>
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

static struct {
  const void* mh;
  int calls;
} seen[1024];
static int nseen, twice, registered;

static void late(const struct mach_header* mh, intptr_t slide) {
  (void)slide;
  for (int i = 0; i < nseen; i++)
    if (seen[i].mh == mh)
      twice += ++seen[i].calls > 1;
  seen[nseen].mh = mh;
  seen[nseen++].calls = 1;
}

static void early(const struct mach_header* mh, intptr_t slide) {
  (void)mh, (void)slide;
  if (armed && !registered) {
    registered = 1;
    _dyld_register_func_for_add_image(late);
  }
}

static int register_in_callback(void) {
  _dyld_register_func_for_add_image(early);
  armed = 1;
  uint32_t before = _dyld_image_count();
  if (!dlopen("@executable_path/sub/libdlplugin.dylib", RTLD_NOW)) {
    puts(dlerror());
    return 3;
  }
  if (_dyld_image_count() != before + 2 || !registered)
    return 4;
  if (twice || nseen != (int)_dyld_image_count())
    printf("%d images, %d heard of, %d calls too many\n", (int)_dyld_image_count(), nseen, twice);
  return twice || nseen != (int)_dyld_image_count();
}

static volatile int inside, release;

/* Runs under the lock of dlopen. */
static void slow(const struct mach_header* mh, intptr_t slide) {
  (void)mh, (void)slide;
  inside = 1;
  while (!release)
    usleep(1000);
}

static void* hold(void* a) {
  _dyld_register_func_for_add_image(slow);
  return a;
}

/* The child of fork must end within 3 s. An alarm would not reach a child that waits for a mutex. */
static int ends(pid_t p) {
  int st = 0;
  for (int i = 0; i < 3000; i++) {
    if (waitpid(p, &st, WNOHANG) == p)
      return !st;
    usleep(1000);
  }
  kill(p, SIGKILL);
  waitpid(p, &st, 0);
  return 0;
}

static int fork_in_callback(void) {
  pthread_t t;

  if (pthread_create(&t, 0, hold, 0))
    return 2;
  while (!inside)
    usleep(1000);
  pid_t p = fork();
  if (!p) {
    _dyld_register_func_for_remove_image(slow); /* takes the lock */
    _exit(0);
  }
  int ok = p > 0 && ends(p);
  release = 1;
  pthread_join(t, 0);
  if (!ok)
    puts("fork while dlopen is locked: the child hangs");
  return !ok;
}

int main(void) {
  for (int r = 0; r < 21; r++) {
    int st = 0;
    pid_t p = fork();

    if (!p) {
      int rc = r < 20 ? round_of_threads() : register_in_callback();
      fflush(stdout);
      _exit(rc);
    }
    if (p < 0 || waitpid(p, &st, 0) != p || st)
      return 1;
  }
  return fork_in_callback();
}
