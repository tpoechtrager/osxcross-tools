/* POSIX semaphores and scheduling parameters as on macOS 26 (sem-posix.expected). Darwin has named semaphores only:
   sem_init, sem_getvalue and sem_destroy fail with ENOSYS. A named semaphore is shared with another process (a child
   started with posix_spawn posts it) and between threads. The names carry the process id, so that runs at the same
   time do not share them. */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

extern char** environ;

static void res(const char* what, int r)
{
  printf("%s: %d errno %d\n", what, r, r == -1 ? errno : 0);
  errno = 0;
}

static void opened(const char* what, sem_t* s)
{
  printf("%s: %s errno %d\n", what, s == SEM_FAILED ? "failed" : "ok", s == SEM_FAILED ? errno : 0);
  errno = 0;
}

/* A name of LEN characters, unique to this process. */
static const char* name(char* buf, int len, char fill)
{
  int n = snprintf(buf, 64, "/s%d", (int)getpid());

  memset(buf + n, fill, 64 - n);
  buf[len] = 0;
  return buf;
}

static sem_t* shared;

static void* poster(void* arg)
{
  (void)arg;
  usleep(20000);
  sem_post(shared);
  return 0;
}

static void* waiter(void* arg)
{
  sem_wait(shared);
  *(int*)arg = 1;
  return 0;
}

static void* sched_of_thread(void* what)
{
  struct sched_param sp;
  int policy, r = pthread_getschedparam(pthread_self(), &policy, &sp);

  printf("thread %s: %d policy %d priority %d\n", (const char*)what, r, policy, sp.sched_priority);
  return 0;
}

static void thread_with(const char* what, pthread_attr_t* a)
{
  pthread_t t;

  if (pthread_create(&t, a, sched_of_thread, (void*)what) == 0)
    pthread_join(t, 0);
}

int main(int argc, char** argv)
{
  char nm[64], nm2[64];
  sem_t u, *s, *s2;
  int v = -5;

  if (argc > 2 && strcmp(argv[1], "child") == 0)
    {
      s = sem_open(argv[2], 0);
      if (s == SEM_FAILED)
        return 1;
      usleep(50000);
      sem_post(s);
      sem_post(s);
      return sem_close(s) == 0 ? 0 : 2;
    }

  errno = 0;
  res("sem_init", sem_init(&u, 0, 1));
  res("sem_getvalue", sem_getvalue(&u, &v));
  printf("  value %d\n", v);
  res("sem_destroy", sem_destroy(&u));

  name(nm, 12, 'a');
  sem_unlink(nm);
  s = sem_open(nm, O_CREAT | O_EXCL, 0600, 2);
  opened("sem_open O_CREAT | O_EXCL", s);
  res("sem_getvalue of a named one", sem_getvalue(s, &v));
  opened("sem_open O_CREAT | O_EXCL again", sem_open(nm, O_CREAT | O_EXCL, 0600, 2));
  s2 = sem_open(nm, 0);
  opened("sem_open of the existing one", s2);
  printf("  same pointer %d\n", s2 == s);
  res("sem_trywait", sem_trywait(s));
  res("sem_trywait through the second", sem_trywait(s2));
  res("sem_trywait at 0", sem_trywait(s));
  res("sem_post", sem_post(s));
  res("sem_wait", sem_wait(s));

  /* Another process posts twice. */
  char* cargv[] = {argv[0], "child", nm, 0};
  pid_t pid;
  int st = -1;
  int sp = posix_spawn(&pid, argv[0], 0, 0, cargv, environ);
  printf("posix_spawn: %d\n", sp);
  res("sem_wait for the child", sem_wait(s));
  res("sem_wait for the child again", sem_wait(s));
  if (sp == 0)
    waitpid(pid, &st, 0);
  printf("child status %d\n", st);
  res("sem_trywait after the child", sem_trywait(s));

  /* Threads of this process. */
  pthread_t t;
  int done = 0;
  shared = s;
  pthread_create(&t, 0, poster, 0);
  res("sem_wait for a thread", sem_wait(s));
  pthread_join(t, 0);
  pthread_create(&t, 0, waiter, &done);
  usleep(20000);
  res("sem_post to a waiting thread", sem_post(s));
  pthread_join(t, 0);
  printf("  waiter done %d\n", done);

  res("sem_close of the second", sem_close(s2));
  res("sem_close of the second again", sem_close(s2));
  res("sem_unlink", sem_unlink(nm));
  res("sem_unlink again", sem_unlink(nm));
  res("sem_post after sem_unlink", sem_post(s));
  res("sem_trywait after sem_unlink", sem_trywait(s));
  res("sem_close", sem_close(s));
  opened("sem_open of a removed one", sem_open(nm, 0));
  opened("sem_open with a value above SEM_VALUE_MAX", sem_open(nm, O_CREAT, 0600, (unsigned)SEM_VALUE_MAX + 1));
  printf("SEM_VALUE_MAX %ld\n", (long)SEM_VALUE_MAX);
  s = sem_open(nm, O_CREAT, 0600, (unsigned)SEM_VALUE_MAX);
  opened("sem_open with SEM_VALUE_MAX", s);
  res("sem_post at SEM_VALUE_MAX", sem_post(s));
  sem_close(s);
  sem_unlink(nm);
  for (int len = 29; len <= 32; len++)
    {
      s = sem_open(name(nm2, len, 'b'), O_CREAT, 0600, 0);
      printf("name of %d characters: ", len);
      opened("sem_open", s);
      if (s != SEM_FAILED)
        {
          sem_close(s);
          sem_unlink(nm2);
        }
    }
  s = sem_open(nm + 1, O_CREAT, 0600, 1);
  opened("sem_open without /", s);
  res("sem_unlink with /", sem_unlink(nm));
  res("sem_unlink without /", sem_unlink(nm + 1));
  sem_close(s);
  snprintf(nm2, sizeof nm2, "%s/x", nm);
  s = sem_open(nm2, O_CREAT, 0600, 1);
  opened("sem_open with two /", s);
  sem_close(s);
  res("sem_unlink with two /", sem_unlink(nm2));
  res("sem_close of other memory", sem_close(&u));
  res("sem_post of other memory", sem_post(&u));

  /* Scheduling parameters. */
  printf("SCHED_OTHER %d SCHED_RR %d SCHED_FIFO %d\n", SCHED_OTHER, SCHED_RR, SCHED_FIFO);
  for (int policy = 0; policy <= 5; policy++)
    printf("policy %d: min %d max %d\n", policy, sched_get_priority_min(policy), sched_get_priority_max(policy));
  res("sched_yield", sched_yield());
  struct sched_param prm;
  int policy, r = pthread_getschedparam(pthread_self(), &policy, &prm);
  printf("pthread_getschedparam: %d policy %d priority %d\n", r, policy, prm.sched_priority);
  static const int set[][2] = {{SCHED_OTHER, 47}, {SCHED_OTHER, 100}, {SCHED_OTHER, 0}, {SCHED_RR, 31},
                               {SCHED_FIFO, 20}, {0, 31}, {3, 31}, {7, 31}};
  for (size_t i = 0; i < sizeof set / sizeof set[0]; i++)
    {
      prm.sched_priority = set[i][1];
      r = pthread_setschedparam(pthread_self(), set[i][0], &prm);
      printf("pthread_setschedparam %d %d: %d", set[i][0], set[i][1], r);
      prm.sched_priority = -1;
      r = pthread_getschedparam(pthread_self(), &policy, &prm);
      printf(", then %d policy %d priority %d\n", r, policy, prm.sched_priority);
    }
  thread_with("default", 0);
  pthread_attr_t a;
  pthread_attr_init(&a);
  for (int p = 0; p <= 5; p++)
    printf("pthread_attr_setschedpolicy %d: %d\n", p, pthread_attr_setschedpolicy(&a, p));
  pthread_attr_init(&a);
  pthread_attr_getschedparam(&a, &prm);
  pthread_attr_getschedpolicy(&a, &policy);
  printf("attributes: policy %d priority %d\n", policy, prm.sched_priority);
  thread_with("default attributes", &a);
  pthread_attr_setschedpolicy(&a, SCHED_FIFO);
  prm.sched_priority = 20;
  pthread_attr_setschedparam(&a, &prm);
  thread_with("SCHED_FIFO 20", &a);
  pthread_attr_setinheritsched(&a, PTHREAD_EXPLICIT_SCHED);
  thread_with("SCHED_FIFO 20 explicit", &a);
  pthread_attr_init(&a);
  prm.sched_priority = 100;
  pthread_attr_setschedparam(&a, &prm);
  thread_with("priority 100", &a);
  return 0;
}
