// posix_spawn() with POSIX_SPAWN_SETEXEC: the program that follows has the descriptors and the working directory that
// the file actions give one after another. A call that fails changes nothing in the caller.
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;
#ifndef POSIX_SPAWN_SETSID
#define POSIX_SPAWN_SETSID 0x400
#endif
// not declared by older SDKs
int posix_spawn_file_actions_addchdir_np(posix_spawn_file_actions_t *, const char *);
int posix_spawn_file_actions_addfchdir_np(posix_spawn_file_actions_t *, int);

static char top[PATH_MAX], self[PATH_MAX], out[PATH_MAX + 16], fifo[PATH_MAX + 16], fifo2[PATH_MAX + 16];
static const char *files[] = {"kept", "a", "b", "made", "x", "sub/x", "fifo", "fifo2", ".", "sub"};

static void put(const char *path, const char *text, int mode) {
  unlink(path);
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, mode);
  (void)write(fd, text, strlen(text));
  close(fd);
  chmod(path, mode);
}

// Where the process is: the descriptors and what they are, the working directory, the group and the session.
static void state(char *s, size_t size) {
  size_t n = 0;
  char cwd[PATH_MAX];
  if (!getcwd(cwd, sizeof cwd))
    cwd[0] = 0;
  const char *where = !strcmp(cwd, top)                                           ? "top"
                      : !strncmp(cwd, top, strlen(top)) ? cwd + strlen(top) + 1 : "?";
  n += snprintf(s + n, size - n, "cwd=%s group=%s session=%s std=", where, getpgrp() == getpid() ? "own" : "old",
                getsid(0) == getpid() ? "own" : "old");
  for (int fd = 0; fd <= 2; fd++)
    n += snprintf(s + n, size - n, "%d", fcntl(fd, F_GETFD) >= 0);
  for (int fd = 20; fd < 28; fd++) {
    struct stat st, f;
    if (fstat(fd, &st))
      continue;
    const char *name = "?";
    for (size_t i = 0; i < sizeof files / sizeof files[0]; i++) {
      char path[PATH_MAX + 16];
      snprintf(path, sizeof path, "%s/%s", top, files[i]);
      if (!stat(path, &f) && f.st_ino == st.st_ino && f.st_dev == st.st_dev)
        name = files[i];
    }
    n += snprintf(s + n, size - n, " %d=%s%s", fd, name, fcntl(fd, F_GETFD) & FD_CLOEXEC ? "*" : "");
  }
}

// Whether another process finds the fcntl lock on "kept".
static int locked(void) {
  int status;
  pid_t pid = fork();
  if (!pid) {
    struct flock l = {0};
    l.l_type = F_WRLCK;
    char path[PATH_MAX + 16];
    snprintf(path, sizeof path, "%s/kept", top);
    int fd = open(path, O_RDWR);
    _exit(fd >= 0 && !fcntl(fd, F_GETLK, &l) && l.l_type != F_UNLCK);
  }
  waitpid(pid, &status, 0);
  return WEXITSTATUS(status);
}

typedef posix_spawn_file_actions_t Actions;
#define DUP(from, to) posix_spawn_file_actions_adddup2(a, from, to)
#define OPEN(fd, path) posix_spawn_file_actions_addopen(a, fd, path, O_RDONLY, 0)
#define CREATE(fd, path) posix_spawn_file_actions_addopen(a, fd, path, O_WRONLY | O_CREAT, 0644)
#define CLOSE(fd) posix_spawn_file_actions_addclose(a, fd)
#define INHERIT(fd) posix_spawn_file_actions_addinherit_np(a, fd)
#define CHDIR(path) posix_spawn_file_actions_addchdir_np(a, path)
#define FCHDIR(fd) posix_spawn_file_actions_addfchdir_np(a, fd)

static void actions(int c, Actions *a) {
  switch (c) {
  case 1: DUP(22, 22); DUP(20, 20); break;
  case 2: OPEN(21, "a"); DUP(21, 24); break;
  case 3: OPEN(20, "b"); DUP(20, 24); break;
  case 4: DUP(20, 24); OPEN(20, "b"); break;
  case 5: DUP(20, 27); DUP(21, 20); DUP(27, 21); CLOSE(27); break;
  case 6: CLOSE(20); OPEN(20, "b"); break;
  case 7: CLOSE(20); DUP(21, 20); CLOSE(21); break;
  case 8: INHERIT(22); break;
  case 9: CHDIR("sub"); OPEN(23, "x"); CHDIR(".."); OPEN(24, "x"); CHDIR("sub"); break;
  case 10: FCHDIR(25); OPEN(23, "x"); CHDIR(".."); OPEN(24, "x"); FCHDIR(25); CLOSE(25); break;
  case 11: INHERIT(20); DUP(20, 23); break;                 // CLOEXEC_DEFAULT
  case 12: DUP(21, 20); OPEN(24, "/dev/fd/20"); break;
  case 13: CLOSE(0); OPEN(0, "a"); DUP(0, 23); break;
  case 14: CHDIR("sub"); break;                              // the program is "./me"
  case 15: FCHDIR(25); break;                                // the same
  case 16: // another thread changes 20 while the second open waits
  case 35: DUP(20, 24); OPEN(26, "fifo"); OPEN(27, "fifo2"); break; // 35: 20 has close-on-exec
  case 17: DUP(20, 24); break;                               // a record lock on "kept"
  case 18: break;                                            // SETPGROUP
  case 19: break;                                            // SETSID
  // calls that fail
  case 20: CREATE(21, "made-new"); CLOSE(20); CHDIR("sub"); break; // the program is missing
  case 21: CLOSE(20); CHDIR("sub"); break;                   // not executable
  case 22: CLOSE(20); DUP(20, 24); break;
  case 23: CLOSE(20); DUP(21, 20); CHDIR("sub"); OPEN(24, "no-such-file"); break;
  case 24: CLOSE(20); CLOSE(99); break;
  case 25: CLOSE(20); CHDIR("no-such-dir"); break;
  case 26: CLOSE(20); CHDIR("a"); break;
  case 27: CLOSE(20); FCHDIR(22); break;
  case 28: CHDIR("sub"); CLOSE(20); break;                   // no such process group
  case 29: CHDIR("sub"); CLOSE(20); break;                   // SETSID of a group leader
  case 30: CLOSE(20); CLOSE(20); break;
  case 31: OPEN(25, "sub"); FCHDIR(25); CLOSE(25); break;
  case 32: CLOSE(20); break;                              // SETSID after SETPGROUP
  case 33: DUP(20, 24); CLOSE(20); break;                   // a record lock, and the program is missing
  case 34: DUP(20, 24); CLOSE(20); break;                   // a record lock
  case 36: DUP(21, 20); CHDIR("/dev/fd/20"); OPEN(24, "x"); break; // 20 and 21 are directories
  case 37: CLOSE(0); INHERIT(0); break;
  case 38: CLOSE(0); CLOSE(0); break;
  // another thread takes the permission to search "sub" away while the second open waits
  case 39: CLOSE(20); CHDIR("sub"); OPEN(26, fifo); OPEN(27, fifo2); break;
  }
}

// Acts while the spawn waits in its second open: that of "fifo" for a writer shows that the actions before it are done.
static void *change(void *arg) {
  int c = *(int *)arg, fd;
  while ((fd = open(fifo, O_WRONLY | O_NONBLOCK)) < 0)
    usleep(1000);
  close(fd);
  if (c == 39)
    chmod("sub", 0600);
  else {
    fd = open("b", O_RDONLY);
    dup2(fd, 20);
    dup2(fd, 22);
    close(fd);
  }
  close(open(fifo2, O_WRONLY));
  return 0;
}

static void put_at(int number, const char *name, int flags) {
  int fd = open(name, flags);
  dup2(fd, number);
  close(fd);
}

static void attempt(int c, char *result, size_t size) {
  int report[2];
  pipe(report);
  pid_t pid = fork();
  if (!pid) {
    alarm(10);
    close(report[0]);
    static const char *names[] = {"kept", "a", "a"};
    for (int i = 0; i < 3; i++) { // 20, 21 and 22, the last with close-on-exec
      int fd = open(names[i], O_RDWR);
      dup2(fd, 20 + i);
      close(fd);
    }
    close(21);
    if (c == 36) {
      put_at(20, ".", O_RDONLY);
      put_at(21, "sub", O_RDONLY);
    }
    if (c == 35)
      fcntl(20, F_SETFD, FD_CLOEXEC);
    if (c == 10 || c == 15) {
      int fd = open("sub", O_RDONLY);
      dup2(fd, 25);
      close(fd);
    }
    if (c == 5 || c == 7 || c == 12 || c == 23) {
      int fd = open("a", O_RDONLY);
      dup2(fd, 21);
      close(fd);
    }
    fcntl(22, F_SETFD, FD_CLOEXEC);
    if (c == 17 || c == 33 || c == 34) {
      struct flock l = {0};
      l.l_type = F_WRLCK;
      fcntl(20, F_SETLK, &l);
    }
    pthread_t t;
    if (c == 16 || c == 35 || c == 39)
      pthread_create(&t, 0, change, &c);
    Actions a;
    posix_spawnattr_t at;
    posix_spawn_file_actions_init(&a);
    posix_spawnattr_init(&at);
    short flags = POSIX_SPAWN_SETEXEC;
    if (c == 11)
      flags |= POSIX_SPAWN_CLOEXEC_DEFAULT;
    if (c == 18 || c == 28 || c == 32) {
      flags |= POSIX_SPAWN_SETPGROUP;
      posix_spawnattr_setpgroup(&at, c == 28 ? 999999 : 0);
    }
    if (c == 19 || c == 29 || c == 32)
      flags |= POSIX_SPAWN_SETSID;
    if (c == 29)
      setpgid(0, 0);
    posix_spawnattr_setflags(&at, flags);
    actions(c, &a);
    const char *path = c == 14 || c == 15 ? "./me" : c == 20 || c == 33 ? "./no-such-program" : c == 21 ? "./noexec" : self;
    char number[16], reportfd[16];
    snprintf(number, sizeof number, "%d", c);
    snprintf(reportfd, sizeof reportfd, "%d", report[1]);
    char *av[] = {(char *)path, "-state", top, out, number, 0};
    char before[512], after[512], line[1200];
    state(before, sizeof before);
    int rc = posix_spawn(0, path, &a, &at, av, environ);
    state(after, sizeof after);
    int n = snprintf(line, sizeof line, "error %d, %s", rc, strcmp(before, after) ? after : "unchanged");
    if (c == 33)
      n += snprintf(line + n, sizeof line - n, locked() ? " locked" : " unlocked");
    write(report[1], line, n);
    _exit(0);
  }
  close(report[1]);
  ssize_t n = read(report[0], result, size - 1);
  close(report[0]);
  int status;
  waitpid(pid, &status, 0);
  if (n > 0) {
    result[n] = 0;
    return;
  }
  if (WIFSIGNALED(status)) {
    snprintf(result, size, "killed by signal %d", WTERMSIG(status));
    unlink(out);
    return;
  }
  // it ran: what it says
  int fd = open(out, O_RDONLY);
  n = read(fd, result, size - 1);
  close(fd);
  unlink(out);
  result[n > 0 ? n : 0] = 0;
}

static const char *expected[] = {0,
#include "spawn-setexec.inc"
};

// What macho-run does where it differs from macOS, which is accepted too, or null. With POSIX_SPAWN_SETEXEC, macOS
// fails with EBADF for an action on a descriptor with close-on-exec (cases 1 and 8), fails to fchdir to a directory
// that an action opened (31), and kills the caller when it cannot set the process group or the session (28, 29, 32). It
// also gives the new program the descriptors as they were at the call, which another thread changes in cases 16 and 35
// (35 fails there for the close-on-exec flag, as case 1). It keeps a record lock of a descriptor that an action closes
// (34), has no directory at "/dev/fd/N" (36), and does not look at the permission of a directory again after the
// action that entered it (39).
static const char *other(int c) {
  switch (c) {
  case 1:
  case 8: return "cwd=top group=old session=old std=111 20=kept 22=a";
  case 16:
  case 35: return "cwd=top group=old session=old std=111 20=b 22=b 24=kept 26=fifo 27=fifo2";
  case 28:
  case 29:
  case 32: return "error 1, unchanged";
  case 31: return "cwd=sub group=old session=old std=111 20=kept";
  case 34: return "cwd=top group=old session=old std=111 24=kept unlocked";
  case 36: return "cwd=sub group=old session=old std=111 20=sub 21=sub 24=sub/x";
  case 39: return "error 13, unchanged";
  }
  return 0;
}

int main(int argc, char **argv) {
  if (argc > 4 && !strcmp(argv[1], "-state")) {
    char s[600];
    strcpy(top, argv[2]);
    state(s, sizeof s - 32);
    if (atoi(argv[4]) == 17 || atoi(argv[4]) == 34)
      strcat(s, locked() ? " locked" : " unlocked");
    int fd = open(argv[3], O_WRONLY | O_CREAT | O_TRUNC, 0644);
    write(fd, s, strlen(s));
    return 0;
  }

  alarm(40);
  realpath(argv[0], self);
  mkdir("spawn-setexec.dir", 0755);
  chdir("spawn-setexec.dir");
  getcwd(top, sizeof top);
  snprintf(out, sizeof out, "%s/out", top);
  mkdir("sub", 0755);
  put("kept", "0123456789", 0644);
  put("a", "a", 0644);
  put("b", "b", 0644);
  put("x", "x", 0644);
  put("sub/x", "x", 0644);
  put("sub/noexec", "#!/bin/sh\n", 0644);
  unlink("sub/me");
  symlink(self, "sub/me");
  snprintf(fifo, sizeof fifo, "%s/fifo", top);
  snprintf(fifo2, sizeof fifo2, "%s/fifo2", top);
  unlink("fifo");
  mkfifo("fifo", 0644);
  unlink("fifo2");
  mkfifo("fifo2", 0644);

  int failed = 0;
  int count = (int)(sizeof expected / sizeof expected[0]);
  for (int c = 1; c < 40; c++) {
    char result[1200];
    unlink("made-new");
    attempt(c, result, sizeof result);
    chmod("sub", 0755);
    if (c == 20) // the file actions have made their file all the same
      strcat(result, access("made-new", F_OK) ? ", no file" : ", file made");
    if (argc > 1 && !strcmp(argv[1], "-record"))
      printf("  \"%s\", // %d\n", result, c);
    else if (c >= count || (strcmp(result, expected[c]) && (!other(c) || strcmp(result, other(c))))) {
      printf("spawn-setexec: case %d: %s\n", c, result);
      failed = 1;
    }
  }
  if (!failed)
    printf("spawn-setexec: ok\n");
  return failed;
}
