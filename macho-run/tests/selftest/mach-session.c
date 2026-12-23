/* Ends by the signal of the first argument after a Mach port of the process was used by a child. */
#include <mach/mach.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc, char** argv) {
  mach_port_t port;
  int status;

  if (argc != 2 || mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &port))
    return 1;

  pid_t child = fork();
  if (!child)
    _exit(mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &port) != 0);
  if (waitpid(child, &status, 0) != child || status)
    return 2;

  raise(atoi(argv[1]));
  return 3;
}
