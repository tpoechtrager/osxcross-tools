// thread_suspend, thread_resume, thread_get_state and thread_set_state on threads in all kinds of places: in code of
// the program, in the C library, in waits and system calls, on their way out, with signals pending. ROUNDS=N sets the
// number of rounds of the parts that depend on timing.
#include <errno.h>
#include <mach/mach.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ucontext.h>
#include <unistd.h>

static int fails, rounds = 40;

#define CHECK(cond)                                                                        \
  do {                                                                                     \
    if (!(cond)) {                                                                         \
      fprintf(stderr, "thread-suspend: line %d: %s\n", __LINE__, #cond);                   \
      __atomic_add_fetch(&fails, 1, __ATOMIC_SEQ_CST);                                     \
    }                                                                                      \
  } while (0)

#define LOAD(v) __atomic_load_n(&(v), __ATOMIC_SEQ_CST)
#define STORE(v, x) __atomic_store_n(&(v), x, __ATOMIC_SEQ_CST)
#define WAIT_FOR(cond)                                             \
  do {                                                             \
    int left = 20000;                                              \
    while (!(cond) && left--)                                      \
      usleep(1000);                                                \
    CHECK(cond);                                                   \
  } while (0)

#if defined(__x86_64__)
typedef x86_thread_state64_t state_t;
#define FLAVOR x86_THREAD_STATE64
#define COUNT x86_THREAD_STATE64_COUNT
#define SP(s) (s).__rsp
#define KEPT(s) (s).__r12
#define COPY(s) (s).__rbx
#elif defined(__i386__)
typedef x86_thread_state32_t state_t;
#define FLAVOR x86_THREAD_STATE32
#define COUNT x86_THREAD_STATE32_COUNT
#define SP(s) (s).__esp
#define KEPT(s) (s).__esi
#define COPY(s) (s).__edi
#elif defined(__aarch64__)
typedef arm_thread_state64_t state_t;
#define FLAVOR ARM_THREAD_STATE64
#define COUNT ARM_THREAD_STATE64_COUNT
#define SP(s) arm_thread_state64_get_sp(s)
#define KEPT(s) (s).__x[19]
#define COPY(s) (s).__x[20]
#ifndef arm_thread_state64_get_sp
#define arm_thread_state64_get_sp(s) (s).__sp
#endif
#else
typedef arm_thread_state_t state_t;
#define FLAVOR ARM_THREAD_STATE
#define COUNT ARM_THREAD_STATE_COUNT
#define SP(s) (s).__sp
#define KEPT(s) (s).__r[4]
#define COPY(s) (s).__r[5]
#endif

// Copies KEPT to COPY until COPY becomes 0, and returns KEPT. The program sees no memory access, so only the state of
// the thread shows the values, and only thread_set_state ends the loop. The compare of COPY with 0 comes before the copy.
static unsigned long spin_registers(unsigned long v) {
  unsigned long r;

#if defined(__x86_64__)
  __asm__ volatile("movq %1, %%r12\n movq %1, %%rbx\n1: testq %%rbx, %%rbx\n jne 1b\n movq %%r12, %0"
                   : "=r"(r) : "r"(v) : "r12", "rbx", "cc");
#elif defined(__i386__)
  __asm__ volatile("movl %1, %%esi\n movl %1, %%edi\n1: testl %%edi, %%edi\n jne 1b\n movl %%esi, %0"
                   : "=a"(r) : "a"(v) : "esi", "edi", "cc");
#elif defined(__aarch64__)
  unsigned long long w = v, x;
  __asm__ volatile("mov x19, %1\n mov x20, %1\n1: cbnz x20, 1b\n mov %0, x19"
                   : "=r"(x) : "r"(w) : "x19", "x20");
  r = (unsigned long)x;
#else
  __asm__ volatile("mov r4, %1\n mov r5, %1\n1: cmp r5, #0\n bne 1b\n mov %0, r4"
                   : "=r"(r) : "r"(v) : "r4", "r5", "cc");
#endif
  return r;
}

static kern_return_t get_state(mach_port_t t, state_t* s) {
  mach_msg_type_number_t n = COUNT;

  return thread_get_state(t, FLAVOR, (thread_state_t)s, &n);
}

static int on_stack(pthread_t t, const state_t* s) {
  unsigned long top = (unsigned long)pthread_get_stackaddr_np(t), sp = (unsigned long)SP(*s);

  return sp <= top && sp > top - pthread_get_stacksize_np(t);
}

// ---- A thread that counts: it stands still from the return of thread_suspend on, and the calls nest ----

static volatile unsigned long counter;
static int stop;

static void* count(void* a) {
  while (!LOAD(stop))
    counter++;
  return a;
}

static void test_count(void) {
  pthread_t t;
  STORE(stop, 0);
  counter = 0;
  pthread_create(&t, 0, count, 0);
  mach_port_t p = pthread_mach_thread_np(t);

  for (int i = 0; i < rounds; i++) {
    unsigned long c = counter;

    WAIT_FOR(counter != c);
    CHECK(thread_suspend(p) == KERN_SUCCESS);
    c = counter;
    CHECK(thread_suspend(p) == KERN_SUCCESS);

    state_t s;
    memset(&s, 0, sizeof s);
    CHECK(get_state(p, &s) == KERN_SUCCESS && on_stack(t, &s));
    CHECK(thread_resume(p) == KERN_SUCCESS);
    usleep(i < 5 ? 5000 : 50);
    CHECK(counter == c);
    CHECK(thread_resume(p) == KERN_SUCCESS);
    CHECK(thread_resume(p) == KERN_FAILURE);
    CHECK(get_state(p, &s) == KERN_SUCCESS && on_stack(t, &s)); // of a thread that runs
  }

  unsigned long c = counter;
  WAIT_FOR(counter != c);
  STORE(stop, 1);
  pthread_join(t, 0);
}

// ---- Registers that no signal frame or system call would show ----

static int spinning;

static void* spin(void* a) {
  STORE(spinning, 1);
  return (void*)spin_registers((unsigned long)a);
}

static const unsigned long value = 0x12345679, other = 0x7654321;

static void test_registers(void) {
  pthread_t t;
  void* r = 0;
  state_t s;

  STORE(spinning, 0);
  pthread_create(&t, 0, spin, (void*)value);
  mach_port_t p = pthread_mach_thread_np(t);
  WAIT_FOR(LOAD(spinning));
  for (int i = 0; i < 1000 && (get_state(p, &s) != KERN_SUCCESS || COPY(s) != value); i++)
    usleep(1000);

  CHECK(thread_suspend(p) == KERN_SUCCESS);
  memset(&s, 0, sizeof s);
  CHECK(get_state(p, &s) == KERN_SUCCESS);
  CHECK(KEPT(s) == value && COPY(s) == value && on_stack(t, &s));
  KEPT(s) = other;
  COPY(s) = 0;
  CHECK(thread_set_state(p, FLAVOR, (thread_state_t)&s, COUNT) == KERN_SUCCESS);
  memset(&s, 0, sizeof s);
  CHECK(get_state(p, &s) == KERN_SUCCESS && KEPT(s) == other && COPY(s) == 0);
  CHECK(thread_resume(p) == KERN_SUCCESS);
  pthread_join(t, &r);
  CHECK(r == (void*)other);
}

// A signal handler sees the same registers in its context and can change them.
static void change_context(int sig, siginfo_t* si, void* uc) {
  state_t* s = &((ucontext_t*)uc)->uc_mcontext->__ss;

  (void)sig;
  (void)si;
  if (COPY(*s) != value) // not in the loop yet
    return;
  CHECK(KEPT(*s) == value);
  KEPT(*s) = other;
  COPY(*s) = 0;
  STORE(spinning, 0);
}

static void test_context(void) {
  struct sigaction sa;
  pthread_t t;
  void* r = 0;

  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = change_context;
  sa.sa_flags = SA_SIGINFO;
  sigaction(SIGUSR2, &sa, 0);
  STORE(spinning, 0);
  pthread_create(&t, 0, spin, (void*)value);
  WAIT_FOR(LOAD(spinning));
  for (int i = 0; i < 1000 && LOAD(spinning); i++) {
    pthread_kill(t, SIGUSR2);
    usleep(1000);
  }
  pthread_join(t, &r);
  CHECK(r == (void*)other);
}

// ---- Threads that wait: what ends the wait during the suspension takes effect after it ----

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static int waiting, go, woke, pipefd[2];

static void* wait_cond(void* a) {
  pthread_mutex_lock(&mu);
  STORE(waiting, 1);
  while (!go)
    pthread_cond_wait(&cv, &mu);
  STORE(woke, 1);
  pthread_mutex_unlock(&mu);
  return a;
}

static void* wait_mutex(void* a) {
  STORE(waiting, 1);
  pthread_mutex_lock(&mu);
  STORE(woke, 1);
  pthread_mutex_unlock(&mu);
  return a;
}

static void* wait_read(void* a) {
  char c = 0;

  STORE(waiting, 1);
  CHECK(read(pipefd[0], &c, 1) == 1 && c == 'x');
  STORE(woke, 1);
  return a;
}

static void* wait_sleep(void* a) {
  STORE(waiting, 1);
  usleep(20000);
  STORE(woke, 1);
  while (!LOAD(go)) // it must not end before it is resumed
    usleep(1000);
  return a;
}

static void test_wait(void* (*fn)(void*)) {
  for (int i = 0; i < 6; i++) {
    pthread_t t;
    state_t s;

    STORE(waiting, 0);
    STORE(woke, 0);
    STORE(go, 0);
    if (fn == wait_mutex)
      pthread_mutex_lock(&mu);
    pthread_create(&t, 0, fn, 0);
    mach_port_t p = pthread_mach_thread_np(t);
    WAIT_FOR(LOAD(waiting));
    usleep(i & 1 ? 5000 : 0); // it waits already, or is on its way there

    if (fn == wait_cond) { // the thread must not be stopped with the mutex held
      pthread_mutex_lock(&mu);
      go = 1;
    }

    CHECK(thread_suspend(p) == KERN_SUCCESS);
    int early = LOAD(woke);
    CHECK(get_state(p, &s) == KERN_SUCCESS && on_stack(t, &s));

    if (fn == wait_cond) {
      pthread_cond_signal(&cv);
      pthread_mutex_unlock(&mu);
    } else if (fn == wait_mutex) {
      pthread_mutex_unlock(&mu);
    } else if (fn == wait_read) {
      CHECK(write(pipefd[1], "x", 1) == 1);
    }

    usleep(fn == wait_sleep ? 40000 : 5000);
    CHECK(LOAD(woke) == early);
    CHECK(fn == wait_sleep || !early);
    CHECK(thread_resume(p) == KERN_SUCCESS);
    if (fn == wait_sleep)
      STORE(go, 1);
    pthread_join(t, 0);
    CHECK(LOAD(woke));
  }
}

// ---- A thread that suspends itself ----

static int before, after;

static void* suspend_self(void* a) {
  for (int i = 1; i <= 5; i++) {
    STORE(before, i);
    CHECK(thread_suspend(pthread_mach_thread_np(pthread_self())) == KERN_SUCCESS);
    STORE(after, i);
  }
  return a;
}

static void test_self(void) {
  pthread_t t;
  STORE(before, 0);
  STORE(after, 0);
  pthread_create(&t, 0, suspend_self, 0);
  mach_port_t p = pthread_mach_thread_np(t);

  for (int i = 1; i <= 5; i++) {
    kern_return_t k;

    WAIT_FOR(LOAD(before) == i);
    usleep(2000);
    CHECK(LOAD(after) == i - 1);
    while ((k = thread_resume(p)) == KERN_FAILURE) // it has not come to thread_suspend yet
      usleep(1000);
    CHECK(k == KERN_SUCCESS);
    WAIT_FOR(LOAD(after) == i);
  }

  pthread_join(t, 0);
}

// ---- A thread that ends meanwhile ----

static void* short_life(void* a) {
  for (volatile long i = 0; i < (long)a; i++)
    ;
  return a;
}

static void test_exit(void) {
  for (int i = 0; i < rounds * 4; i++) {
    pthread_t t;
    void* r = 0;
    state_t s;
    long work = (i % 20) * 200;

    CHECK(pthread_create(&t, 0, short_life, (void*)work) == 0);
    mach_port_t p = pthread_mach_thread_np(t);

    if (thread_suspend(p) == KERN_SUCCESS) {
      get_state(p, &s);
      thread_resume(p);
    }

    pthread_join(t, &r);
    CHECK(r == (void*)work);
  }
}

// ---- Signals ----

static int handled;

static void on_usr1(int sig) {
  (void)sig;
  __atomic_add_fetch(&handled, 1, __ATOMIC_SEQ_CST);
}

static void* sleep_loop(void* a) {
  while (!LOAD(stop))
    usleep(500);
  return a;
}

static void test_signal(void* (*fn)(void*)) {
  struct sigaction sa;
  pthread_t t;

  memset(&sa, 0, sizeof sa);
  sa.sa_handler = on_usr1;
  sigaction(SIGUSR1, &sa, 0);
  STORE(stop, 0);
  STORE(handled, 0);
  pthread_create(&t, 0, fn, 0);
  mach_port_t p = pthread_mach_thread_np(t);

  for (int i = 0; i < 10; i++) {
    CHECK(thread_suspend(p) == KERN_SUCCESS);
    CHECK(pthread_kill(t, SIGUSR1) == 0);
    usleep(3000);
    CHECK(LOAD(handled) == i);
    CHECK(thread_resume(p) == KERN_SUCCESS);
    WAIT_FOR(LOAD(handled) == i + 1);
  }

  STORE(stop, 1);
  pthread_join(t, 0);
}

// ---- Stop the world: threads in the allocator, in locks, waits, mappings and system calls ----

#define NBUSY 6
static struct {
  unsigned long n;
  char pad[120];
} work[NBUSY];
static pthread_mutex_t turn_mu = PTHREAD_MUTEX_INITIALIZER; // two threads take turns
static pthread_cond_t turn_cv = PTHREAD_COND_INITIALIZER;
static int turn = 1;

static void* busy(void* a) {
  int id = (int)(long)a;

  while (!LOAD(stop)) {
    switch (id) {
      case 0: {
        char* p = malloc(100 + work[id].n % 5000);
        CHECK(p != 0);
        memset(p, 1, 100);
        free(p);
        break;
      }

      case 1:
      case 2:
        pthread_mutex_lock(&turn_mu);
        while (turn != id && !LOAD(stop))
          pthread_cond_wait(&turn_cv, &turn_mu);
        turn = 3 - id;
        pthread_cond_signal(&turn_cv);
        pthread_mutex_unlock(&turn_mu);
        break;

      case 3: {
        char* p = mmap(0, 65536, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        CHECK(p != MAP_FAILED);
        p[0] = p[65535] = 1;
        munmap(p, 65536);
        break;
      }

      case 4: {
        char c = 'y';
        CHECK(write(pipefd[1], &c, 1) == 1 && read(pipefd[0], &c, 1) == 1 && c == 'y');
        break;
      }

      case 5:
        usleep(50);
        break;
    }

    // Each system call starts a new time slice with --green-threads, so a thread that makes one after the other would
    // keep its turn.
    sched_yield();
    __atomic_add_fetch(&work[id].n, 1, __ATOMIC_SEQ_CST);
  }

  return a;
}

static void test_world(void) {
  pthread_t t[NBUSY];
  mach_port_t self = mach_thread_self();
  unsigned long seen[NBUSY], start[NBUSY];

  STORE(stop, 0);
  for (long i = 0; i < NBUSY; i++) {
    start[i] = work[i].n;
    pthread_create(&t[i], 0, busy, (void*)i);
  }

  for (int r = 0; r < rounds; r++) {
    thread_act_array_t list;
    mach_msg_type_number_t n = 0, stopped = 0;

    usleep(200);
    CHECK(task_threads(mach_task_self(), &list, &n) == KERN_SUCCESS);

    // Between the first thread_suspend and the last thread_resume, no call that takes a lock of the C library.
    for (mach_msg_type_number_t i = 0; i < n; i++)
      if (list[i] != self)
        stopped += thread_suspend(list[i]) == KERN_SUCCESS;
    for (int i = 0; i < NBUSY; i++)
      seen[i] = LOAD(work[i].n);

    int states = 0, moved = 0;
    thread_act_array_t again;
    mach_msg_type_number_t m = 0;
    kern_return_t k = task_threads(mach_task_self(), &again, &m);

    for (mach_msg_type_number_t i = 0; i < n; i++) {
      state_t s;

      if (list[i] != self)
        states += get_state(list[i], &s) == KERN_SUCCESS && SP(s) != 0;
    }

    for (volatile int i = 0; i < 20000; i++)
      ;
    for (int i = 0; i < NBUSY; i++)
      moved += seen[i] != LOAD(work[i].n);
    for (mach_msg_type_number_t i = 0; i < n; i++)
      if (list[i] != self)
        thread_resume(list[i]);

    CHECK(stopped == NBUSY && states == NBUSY && moved == 0);
    CHECK(k == KERN_SUCCESS && m == n);
    vm_deallocate(mach_task_self(), (vm_address_t)list, n * sizeof *list);
    vm_deallocate(mach_task_self(), (vm_address_t)again, m * sizeof *again);
  }

  for (int i = 0; i < NBUSY; i++)
    WAIT_FOR(LOAD(work[i].n) != start[i]);
  pthread_mutex_lock(&turn_mu);
  STORE(stop, 1);
  pthread_cond_broadcast(&turn_cv);
  pthread_mutex_unlock(&turn_mu);
  for (int i = 0; i < NBUSY; i++)
    pthread_join(t[i], 0);
}

// ---- Several threads that suspend the same one ----

static mach_port_t target;

static void* suspender(void* a) {
  for (int i = 0; i < rounds; i++) {
    CHECK(thread_suspend(target) == KERN_SUCCESS);
    unsigned long c = counter;

    for (volatile int k = 0; k < 500; k++)
      ;
    CHECK(counter == c);
    CHECK(thread_resume(target) == KERN_SUCCESS);
  }
  return a;
}

static void test_suspenders(void) {
  pthread_t t, s[3];
  STORE(stop, 0);
  pthread_create(&t, 0, count, 0);
  target = pthread_mach_thread_np(t);
  for (int i = 0; i < 3; i++)
    pthread_create(&s[i], 0, suspender, 0);
  for (int i = 0; i < 3; i++)
    pthread_join(s[i], 0);
  CHECK(thread_resume(target) == KERN_FAILURE);
  STORE(stop, 1);
  pthread_join(t, 0);
}

// PART=name runs only one part.
#define part(name, call)                                                 \
  do {                                                                   \
    if (!getenv("PART") || !strcmp(getenv("PART"), name)) {              \
      call;                                                              \
      printf("%s\n", name);                                              \
    }                                                                    \
  } while (0)

int main(void) {
  if (getenv("ROUNDS"))
    rounds = atoi(getenv("ROUNDS"));
  CHECK(pipe(pipefd) == 0);
  part("count", test_count());
  part("registers", test_registers());
  part("context", test_context());
  part("cond", test_wait(wait_cond));
  part("mutex", test_wait(wait_mutex));
  part("sleep", test_wait(wait_sleep));
  part("read", test_wait(wait_read));
  part("self", test_self());
  part("exit", test_exit());
  part("signal", test_signal(count));
  part("signal-sleep", test_signal(sleep_loop));
  part("world", test_world());
  part("suspenders", test_suspenders());
  if (fails)
    return 1;
  printf("thread-suspend: ok\n");
  return 0;
}
