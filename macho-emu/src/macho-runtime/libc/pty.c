/* Pseudo terminals: posix_openpt opens the host's /dev/ptmx, the rest asks the loader (src/loader/syscalls/extras.cpp).
   The slave has the name of the host (/dev/pts/N), not /dev/ttysNNN. login_tty and forkpty give the child its descriptors
   and make it the controlling terminal of a new session. forkpty fails with ENOTSUP where fork works as vfork. */
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <termios.h>
#include <unistd.h>
#include <util.h>
#include <emu-extras.h>
#include <emu-old-sdk.h>

static long pty_call(int op, uint64_t a0, uint64_t a1, uint64_t a2) {
  uint64_t block[8] = {a0, a1, a2, 0, 0, 0, 0, 0};
  long r = emu_extras(op, block);

  if (r < 0) {
    errno = (int)-r;
    return -1;
  }

  return r;
}

int posix_openpt(int flags) {
  return open("/dev/ptmx", flags);
}

int grantpt(int fd) {
  return (int)pty_call(EXTRAS_PTY_GRANT, (uint64_t)(int64_t)fd, 0, 0);
}

int unlockpt(int fd) {
  return (int)pty_call(EXTRAS_PTY_UNLOCK, (uint64_t)(int64_t)fd, 0, 0);
}

int ptsname_r(int fd, char* buf, size_t len) {
  return pty_call(EXTRAS_PTY_NAME, (uint64_t)(int64_t)fd, (uint64_t)(uintptr_t)buf, len) < 0 ? -1 : 0;
}

/* The name is in a buffer that the next call overwrites, as on Darwin. */
char* ptsname(int fd) {
  static char name[128];

  return ptsname_r(fd, name, sizeof name) < 0 ? NULL : name;
}

int openpty(int* amaster, int* aslave, char* name, struct termios* termp, struct winsize* winp) {
  int master = posix_openpt(O_RDWR | O_NOCTTY), slave;
  char slave_name[128];

  if (master < 0)
    return -1;

  if (grantpt(master) < 0 || unlockpt(master) < 0 || ptsname_r(master, slave_name, sizeof slave_name) != 0 ||
      (slave = open(slave_name, O_RDWR | O_NOCTTY)) < 0) {
    int saved = errno;

    close(master);
    errno = saved ? saved : EIO;
    return -1;
  }

  if (termp)
    tcsetattr(slave, TCSAFLUSH, termp);
  if (winp)
    ioctl(slave, TIOCSWINSZ, winp);

  *amaster = master;
  *aslave = slave;

  if (name)
    strcpy(name, slave_name);
  return 0;
}

extern int emu_vfork_ctty(int fd);

/* A new session with FD as the controlling terminal, then FD on 0, 1 and 2. In the child of a vfork-like fork the
   session and the terminal are for the new program (the loader applies them when it starts it). */
int login_tty(int fd) {
  if (!emu_vfork_ctty(fd)) {
    setsid();
    pty_call(EXTRAS_TERM_CTTY, (uint64_t)(int64_t)fd, 0, 0);
  }

  if (dup2(fd, 0) < 0 || dup2(fd, 1) < 0 || dup2(fd, 2) < 0)
    return -1;
  if (fd > 2)
    close(fd);
  return 0;
}

/* Needs a fork that copies the process: with the vfork-like fork of --native with real threads, the child would
   return from forkpty into the frame that the parent resumes in. */
pid_t forkpty(int* amaster, char* name, struct termios* termp, struct winsize* winp) {
  int master, slave;

  if (pty_call(EXTRAS_FORK_COPIES, 0, 0, 0) != 1) {
    errno = ENOTSUP;
    return -1;
  }

  if (openpty(&master, &slave, name, termp, winp) < 0)
    return -1;

  pid_t pid = emu_c_fork();

  if (pid < 0) {
    close(master);
    close(slave);
    return -1;
  }

  if (pid == 0) {
    close(master);
    login_tty(slave);
    return 0;
  }

  *amaster = master;
  close(slave);
  return pid;
}
