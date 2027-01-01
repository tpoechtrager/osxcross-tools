// __ulock_wait and __ulock_wake fail with the negated error with ULF_NO_ERRNO, else with -1 and errno.
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

int __ulock_wait(uint32_t operation, void *addr, uint64_t value, uint32_t microseconds);
int __ulock_wake(uint32_t operation, void *addr, uint64_t value);

#define NO_ERRNO 0x01000000

#define CHECK(call, result, error)                                                                                     \
  do {                                                                                                                 \
    errno = 0;                                                                                                         \
    int r = (call);                                                                                                    \
    if (r != (result) || errno != (error)) {                                                                           \
      printf("ulock-errno: line %d: %s = %d (errno %d)\n", __LINE__, #call, r, errno);                                 \
      return 1;                                                                                                        \
    }                                                                                                                  \
  } while (0)

static void nothing(int sig) { (void)sig; }

static pid_t signalSoon(void) {
  pid_t pid = fork();
  if (!pid) {
    usleep(200000);
    kill(getppid(), SIGUSR1);
    _exit(0);
  }
  return pid;
}

int main(void) {
  alarm(20);
  static uint32_t word = 5;
  *(volatile uint32_t *)&word = 0;
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = nothing;
  sigaction(SIGUSR1, &sa, 0);

  CHECK(__ulock_wait(1, &word, 1, 1000), 0, 0);
  CHECK(__ulock_wait(1, &word, 0, 1000), -1, ETIMEDOUT);
  CHECK(__ulock_wake(1, &word, 0), -1, ENOENT);
  pid_t pid = signalSoon();
  CHECK(__ulock_wait(1, &word, 0, 5000000), -1, EINTR);
  waitpid(pid, 0, 0);

  CHECK(__ulock_wait(1 | NO_ERRNO, &word, 1, 1000), 0, 0);
  CHECK(__ulock_wait(1 | NO_ERRNO, &word, 0, 1000), -ETIMEDOUT, 0);
  CHECK(__ulock_wake(1 | NO_ERRNO, &word, 0), -ENOENT, 0);
  pid = signalSoon();
  CHECK(__ulock_wait(1 | NO_ERRNO, &word, 0, 5000000), -EINTR, 0);
  waitpid(pid, 0, 0);

  printf("ulock-errno: ok\n");
  return 0;
}
