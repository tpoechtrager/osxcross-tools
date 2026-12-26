/* The end of a program that has used the manager thread of libdispatch (timers and sources) and whose main leaves with
   pthread_exit. The manager does not keep it running once nothing is left that it waits for. While there is something,
   the program goes on, also after the workers have ended, which they do after 5 s without work: hence the waits of 6 s.
   Each case runs in a child of fork, all at the same time.
   macOS 27.3.1 agrees in "after". Otherwise the end depends there on how many workers the kernel has started: the same
   program ends at once with work left, ends after 5 s or stays for ever. So the output does not come from macOS. */
#include <dispatch/dispatch.h>
#include <mach/mach.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <TargetConditionals.h>
#if TARGET_OS_WATCH /* the watchOS SDK marks them unavailable; the C library of the emulator has them */
extern pid_t watch_fork(void) __asm__("_fork");
extern mach_msg_return_t watch_mach_msg(mach_msg_header_t*, mach_msg_option_t, mach_msg_size_t, mach_msg_size_t,
                                        mach_port_name_t, mach_msg_timeout_t, mach_port_name_t) __asm__("_mach_msg");
#define fork watch_fork
#define mach_msg watch_mach_msg
#endif

static dispatch_queue_t q;
static dispatch_source_t source;
static mach_port_t port;
static int ticks;

static void handler(void) {
  printf("handler\n");
}

static void block(void* text) {
  printf("%s\n", (char*)text);
}

static void after(double s, char* text) {
  dispatch_after_f(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(s * NSEC_PER_SEC)), q, text, block);
}

static void signals(void* sem) {
  printf("timer of the handler\n");
  dispatch_semaphore_signal(sem);
}

static void uses_timer(void) {
  dispatch_semaphore_t sem = dispatch_semaphore_create(0);

  dispatch_after_f(dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_MSEC), q, sem, signals);
  dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER);
}

static void tick(void* arg) {
  (void)arg;
  printf("tick\n");
  if (++ticks == 2)
    dispatch_source_cancel(source);
}

static void readable(void* arg) {
  char c = 0;

  (void)arg;
  if (read(0, &c, 1) == 1)
    printf("read %c\n", c);
  dispatch_source_cancel(source);
}

static void received(void* arg) {
  struct {
    mach_msg_header_t h;
    char more[64];
  } m = {{0}};

  (void)arg;
  printf("receive %d\n", (int)mach_msg(&m.h, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof m, port, 0, MACH_PORT_NULL));
  dispatch_source_cancel(source);
}

static void ends_program(void* arg) {
  (void)arg;
  exit(3);
}

static void* forks(void* arg) {
  pid_t p;
  int s = -1;

  usleep(200000); /* the manager waits by then */
  p = fork();
  if (!p)
    pthread_exit(NULL);
  waitpid(p, &s, 0);
  printf("child status %d\n", s);
  return arg;
}

static void queues_more(void* arg) {
  sleep(6);
  dispatch_async_f(dispatch_queue_create("more", NULL), "more", block);
  (void)arg;
}

static void make(dispatch_source_type_t type, uintptr_t handle, dispatch_function_t f) {
  source = dispatch_source_create(type, handle, 0, q);
  dispatch_source_set_event_handler_f(source, f);
}

/* Gives the idle manager work, and ends at once. */
static void* thread(void* c) {
  sleep(6);
  if (!strcmp(c, "thread")) {
    after(0.1, "block");
  } else if (!strcmp(c, "resume")) {
    dispatch_resume(source);
  } else {
    mach_msg_header_t m = {.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0), .msgh_size = sizeof m,
                           .msgh_remote_port = port};

    mach_msg(&m, MACH_SEND_MSG, sizeof m, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL);
  }
  return NULL;
}

static void in_child(char* c) {
  pthread_t t;

  q = dispatch_get_global_queue(0, 0);
  atexit(handler);
  if (!strcmp(c, "after")) {
    after(0.1, "block");
  } else if (!strcmp(c, "late")) {
    after(6, "block");
  } else if (!strcmp(c, "cancel") || !strcmp(c, "atexit")) {
    if (*c == 'a')
      atexit(uses_timer);
    make(DISPATCH_SOURCE_TYPE_TIMER, 0, tick);
    dispatch_source_set_timer(source, dispatch_time(DISPATCH_TIME_NOW, 60 * NSEC_PER_SEC), DISPATCH_TIME_FOREVER, 0);
    dispatch_resume(source);
    dispatch_source_cancel(source);
  } else if (!strcmp(c, "period") || !strcmp(c, "resume")) {
    make(DISPATCH_SOURCE_TYPE_TIMER, 0, tick);
    dispatch_source_set_timer(source, dispatch_time(DISPATCH_TIME_NOW, 0), (*c == 'p' ? 6000 : 10) * NSEC_PER_MSEC, 0);
    if (*c == 'p')
      dispatch_resume(source);
    else
      pthread_create(&t, NULL, thread, c);
  } else if (!strcmp(c, "read")) {
    make(DISPATCH_SOURCE_TYPE_READ, 0, readable);
    dispatch_resume(source);
  } else if (!strcmp(c, "mach")) {
    mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &port);
    make(DISPATCH_SOURCE_TYPE_MACH_RECV, port, received);
    dispatch_resume(source);
    pthread_create(&t, NULL, thread, c);
  } else if (!strcmp(c, "thread")) {
    after(0, "first");
    pthread_create(&t, NULL, thread, c);
  } else if (!strcmp(c, "work")) {
    after(0, "first");
    dispatch_async_f(q, NULL, queues_more);
  } else if (!strcmp(c, "fork")) {
    after(6, "block");
    pthread_create(&t, NULL, forks, NULL);
  } else if (!strcmp(c, "main")) {
    dispatch_after_f(dispatch_time(DISPATCH_TIME_NOW, 6 * NSEC_PER_SEC), q, NULL, ends_program);
    dispatch_main();
  } else if (!strcmp(c, "signal")) {
    /* The source never fires in the emulator, but the program must stay. With green threads the loader ends it with
       status 122, as nothing can wake it up. */
    signal(SIGUSR1, SIG_IGN);
    make(DISPATCH_SOURCE_TYPE_SIGNAL, SIGUSR1, tick);
    dispatch_resume(source);
  }
  pthread_exit(NULL);
}

int main(void) {
  static char* const cases[] = {"after", "cancel", "atexit", "late",   "period", "resume", "read",
                                "mach",  "thread", "work",   "fork", "main",   "signal"};
  enum { N = sizeof cases / sizeof *cases };
  pid_t p[N];
  int out[N], in[N];

  for (int i = 0; i < N; i++) {
    int o[2], n[2];

    if (pipe(o) || pipe(n))
      return 1;
    p[i] = fork();
    if (!p[i]) {
      dup2(n[0], 0);
      dup2(o[1], 1);
      for (int j = 0; j < i; j++) {
        close(out[j]);
        close(in[j]);
      }
      close(o[0]);
      close(o[1]);
      close(n[0]);
      close(n[1]);
      in_child(cases[i]);
    }
    close(o[1]);
    close(n[0]);
    out[i] = o[0];
    in[i] = n[1];
  }
  sleep(7);
  for (int i = 0; i < N; i++) {
    char text[1000];
    size_t n = 0;
    ssize_t r;
    int status = -1;

    if (!strcmp(cases[i], "read") && write(in[i], "x", 1) != 1)
      return 1;
    if (!strcmp(cases[i], "signal"))
      kill(p[i], SIGKILL);
    while (n < sizeof text - 1 && (r = read(out[i], text + n, sizeof text - 1 - n)) > 0)
      n += (size_t)r;
    text[n] = 0;
    waitpid(p[i], &status, 0);
    if (!strcmp(cases[i], "signal") && status == 122 << 8)
      status = SIGKILL;
    printf("== %s status %#x\n%s", cases[i], (unsigned)status, text);
  }
  return 0;
}
