// Waits in a call of the host, after a line on the standard output, and selftest.sh kills the helper meanwhile. MODE
// names the call.
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

static int waits(const char* mode) {
  int s[2], st;
  char c;

  if (!strcmp(mode, "read"))
    return (int)read(0, &c, 1);
  if (!strcmp(mode, "recv"))
    return socketpair(AF_UNIX, SOCK_STREAM, 0, s) != 0 || recv(s[0], &c, 1, 0);
  if (!strcmp(mode, "accept")) {
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    s[0] = socket(AF_INET, SOCK_STREAM, 0);
    return bind(s[0], (struct sockaddr*)&a, sizeof a) != 0 || listen(s[0], 1) != 0 || accept(s[0], NULL, NULL);
  }
  if (!strcmp(mode, "wait")) {
    pid_t pid = fork();
    if (pid == 0) // until selftest.sh closes the pipe
      _exit((int)read(0, &c, 1));
    return waitpid(pid, &st, 0) != pid;
  }
  if (!strcmp(mode, "vfork")) { // only the parent waits for its helper, which selftest.sh kills
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    pid_t pid = vfork();
    if (pid == 0)
      _exit((int)read(0, &c, 1));
    return waitpid(pid, &st, 0) != pid;
  }
  if (!strcmp(mode, "child")) { // the helper of a fork is not a child of its loader
    pid_t pid = fork();
    if (pid == 0) {
      char line[32];
      write(1, line, (size_t)snprintf(line, sizeof line, "%d\n", (int)getpid()));
      _exit((int)read(0, &c, 1));
    }
    return waitpid(pid, &st, 0) != pid || !WIFEXITED(st) || WEXITSTATUS(st) == 0;
  }
  return 1;
}

static void* thread(void* mode) {
  waits(mode);
  return NULL;
}

int main(int argc, char** argv) {
  const char* mode = argc > 1 ? argv[1] : "";
  pthread_t t;

  if (strcmp(mode, "child") != 0)
    write(1, "ready\n", 6);
  if (!strcmp(mode, "thread"))
    return pthread_create(&t, NULL, thread, "read") != 0 || pthread_join(t, NULL) != 0;
  return waits(mode);
}
