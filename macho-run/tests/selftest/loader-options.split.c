/* What the loader does around a program: --timeout in a host call, --trace, cleanup after a signal. */
//--- hang-read.c
/* --timeout must end a run that waits in a host call: this read blocks until the pipe that feeds
   stdin has data or is closed (selftest.sh keeps the writer open for 20 seconds). */
#include <unistd.h>
int main(void)
{
  char c;
  return read(0, &c, 1) == 1 ? 0 : 3;
}
//--- trace.c
/* A short Open, Write, Read, Unlink, Exit sequence for the check of --trace. argv[1] is the name of a scratch file. */
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv) {
  char buf[16];
  int fd;
  if (argc < 2) return 1;
  fd = open(argv[1], O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (fd < 0 || write(fd, "traced", 6) != 6) return 2;
  close(fd);
  fd = open(argv[1], O_RDONLY);
  if (fd < 0 || read(fd, buf, sizeof buf) != 6) return 3;
  close(fd);
  if (write(1, buf, 6) != 6) return 4;
  if (unlink(argv[1])) return 5;
  if (open("/no/such/trace-file", O_RDONLY) != -1) return 6;
  exit(7);
}
//--- mach-session.c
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
