
// Process services supplied by the emulator. Pointers in this private ABI are
// widened to 64 bits, even for the 32-bit guests.
#include <stdint.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <unistd.h>
#include <emunet.h>
#include <pthread.h>

/* The kinds of the loader (syscalls/syscalls.h). */
enum { ACT_DUP2 = 1, ACT_OPEN = 2, ACT_CLOSE = 3, ACT_INHERIT = 4, ACT_CHDIR = 5, ACT_FCHDIR = 6, ACT_CTTY = 7 };

struct action {
  uint32_t kind, fd, arg, mode;
  uint64_t path;
};

struct actions {
  unsigned count;
  struct action* items;
};

struct attr {
  short flags;
  pid_t pgroup;
  uint32_t mask, def;
};

struct request {
  uint64_t path, argv, envp, actions, pid_out;
  uint32_t count, flags;
  uint64_t search; /* PATH for posix_spawnp */
  uint32_t attr_flags;
  int32_t pgroup;
  uint32_t mask, def, ignored, pad;
};

extern int emu_spawn(const struct request*);
extern int emu_wait(int, int*, int, int64_t*);
extern long emu_process(long op, long a, long b);
#define PTR(p) ((uint64_t)(uintptr_t)(p))

/* The operations of emu_process (loader: Syscalls::sysProcess). */
enum {
  P_GETUID,
  P_GETEUID,
  P_GETGID,
  P_GETEGID,
  P_GETGROUPS,
  P_GETPGID,
  P_SETPGID,
  P_GETSID,
  P_SETSID,
  P_GETRLIMIT,
  P_SETRLIMIT,
  P_GETRUSAGE
};

static long proc(long op, long a, long b) {
  long r = emu_process(op, a, b);

  if (r < 0) {
    errno = (int)-r;
    return -1;
  }

  return r;
}

/* The signal mask and the ignored signals of the caller, which a child inherits. */
static void signal_state(uint32_t* mask, uint32_t* ignored) {
  sigset_t m = 0;

  sigprocmask(SIG_BLOCK, NULL, &m);
  *mask = (uint32_t)m;
  *ignored = 0;

  for (int i = 1; i < 32; i++) {
    struct sigaction a;

    if (sigaction(i, NULL, &a) == 0 && a.sa_handler == SIG_IGN)
      *ignored |= 1u << (i - 1);
  }
}

int posix_spawn_file_actions_init(void** p) {
  struct actions* a = calloc(1, sizeof(*a));

  if (!a)
    return ENOMEM;
  *p = a;
  return 0;
}

int posix_spawn_file_actions_destroy(void** p) {
  if (!p || !*p)
    return EINVAL;
  struct actions* a = *p;

  for (unsigned i = 0; i < a->count; ++i)
    if (a->items[i].kind == ACT_OPEN || a->items[i].kind == ACT_CHDIR)
      free((void*)(uintptr_t)a->items[i].path);
  free(a->items);
  free(a);
  *p = NULL;
  return 0;
}

static int append(void** p, struct action item) {
  if (!p || !*p)
    return EINVAL;
  struct actions* a = *p;

  if (a->count >= 4096)
    return ENOMEM;
  struct action* v = realloc(a->items, (a->count + 1) * sizeof(*v));

  if (!v)
    return ENOMEM;
  a->items = v;
  v[a->count++] = item;
  return 0;
}

static int append_path(void** p, struct action item, const char* path) {
  if (!path)
    return EINVAL;
  char* copy = strdup(path);

  if (!copy)
    return ENOMEM;
  item.path = PTR(copy);
  int result = append(p, item);

  if (result)
    free(copy);
  return result;
}

int posix_spawn_file_actions_adddup2(void** p, int fd, int to) {
  if (fd < 0 || to < 0)
    return EBADF;
  struct action a = {ACT_DUP2, (uint32_t)fd, (uint32_t)to, 0, 0};
  return append(p, a);
}

int posix_spawn_file_actions_addclose(void** p, int fd) {
  if (fd < 0)
    return EBADF;
  struct action a = {ACT_CLOSE, (uint32_t)fd, 0, 0, 0};
  return append(p, a);
}

int posix_spawn_file_actions_addopen(void** p, int fd, const char* path, int flags, mode_t mode) {
  if (fd < 0)
    return EBADF;
  struct action a = {ACT_OPEN, (uint32_t)fd, (uint32_t)flags, (uint32_t)mode, 0};
  return append_path(p, a, path);
}

int posix_spawn_file_actions_addinherit_np(void** p, int fd) {
  if (fd < 0)
    return EBADF;
  struct action a = {ACT_INHERIT, (uint32_t)fd, 0, 0, 0};
  return append(p, a);
}

int posix_spawn_file_actions_addchdir(void** p, const char* path) {
  struct action a = {ACT_CHDIR, 0, 0, 0, 0};
  return append_path(p, a, path);
}

int posix_spawn_file_actions_addchdir_np(void** p, const char* path) {
  return posix_spawn_file_actions_addchdir(p, path);
}

int posix_spawn_file_actions_addfchdir(void** p, int fd) {
  if (fd < 0)
    return EBADF;
  struct action a = {ACT_FCHDIR, (uint32_t)fd, 0, 0, 0};
  return append(p, a);
}

int posix_spawn_file_actions_addfchdir_np(void** p, int fd) {
  return posix_spawn_file_actions_addfchdir(p, fd);
}

#define SPAWN_SETSIGDEF 0x4
#define SPAWN_SETSIGMASK 0x8

int posix_spawnattr_init(void** p) {
  struct attr* a = calloc(1, sizeof(*a));

  if (!a)
    return ENOMEM;
  *p = a;
  return 0;
}

int posix_spawnattr_destroy(void** p) {
  if (!p || !*p)
    return EINVAL;
  free(*p);
  *p = NULL;
  return 0;
}

#define ATTR(p) ((struct attr*)*(p))

int posix_spawnattr_setflags(void** p, short flags) {
  if (!p || !*p)
    return EINVAL;
  ATTR(p)->flags = flags;
  return 0;
}

int posix_spawnattr_getflags(void* const* p, short* flags) {
  if (!p || !*p)
    return EINVAL;
  *flags = ATTR(p)->flags;
  return 0;
}

int posix_spawnattr_setpgroup(void** p, pid_t pgroup) {
  if (!p || !*p)
    return EINVAL;
  ATTR(p)->pgroup = pgroup;
  return 0;
}

int posix_spawnattr_getpgroup(void* const* p, pid_t* pgroup) {
  if (!p || !*p)
    return EINVAL;
  *pgroup = ATTR(p)->pgroup;
  return 0;
}

int posix_spawnattr_setsigmask(void** p, const sigset_t* s) {
  if (!p || !*p)
    return EINVAL;
  ATTR(p)->mask = *s;
  return 0;
}

int posix_spawnattr_getsigmask(void* const* p, sigset_t* s) {
  if (!p || !*p)
    return EINVAL;
  *s = ATTR(p)->mask;
  return 0;
}

int posix_spawnattr_setsigdefault(void** p, const sigset_t* s) {
  if (!p || !*p)
    return EINVAL;
  ATTR(p)->def = *s;
  return 0;
}

int posix_spawnattr_getsigdefault(void* const* p, sigset_t* s) {
  if (!p || !*p)
    return EINVAL;
  *s = ATTR(p)->def;
  return 0;
}

/* The x86_64 clang of the Command Line Tools 26.3 sets POSIX_SPAWN_CLOEXEC_DEFAULT. The loader reports a flag it
   does not implement (POSIX_SPAWN_START_SUSPENDED, the scheduler flags) with ENOTSUP. */
static int spawn(int* pid, const char* path, void* const* file_actions, void* const* attr,
                 char* const argv[], char* const envp[], int flags) {
  if (!path || !argv)
    return EINVAL;
  struct actions* a = file_actions ? *file_actions : NULL;
  struct attr* at = attr ? *attr : NULL;
  const char* search = getenv("PATH");
  struct request r = {PTR(path), PTR(argv), PTR(envp), PTR(a ? a->items : NULL), PTR(pid),
                      a ? a->count : 0, (uint32_t)flags, PTR(search ? search : "/usr/bin:/bin")};

  signal_state(&r.mask, &r.ignored);

  if (at) {
    r.attr_flags = (uint16_t)at->flags;
    r.pgroup = at->pgroup;
    if (at->flags & SPAWN_SETSIGMASK)
      r.mask = at->mask;
    r.def = at->def;
  }

  return emu_spawn(&r);
}

int posix_spawn(int* pid, const char* path, void* const* actions, void* const* attr,
                char* const argv[], char* const envp[]) {
  return spawn(pid, path, actions, attr, argv, envp, 0);
}

int posix_spawnp(int* pid, const char* path, void* const* actions, void* const* attr,
                 char* const argv[], char* const envp[]) {
  return spawn(pid, path, actions, attr, argv, envp, 1);
}

/* struct rusage from the 18 values of the loader (Syscalls::writeUsage). */
static void to_rusage(const int64_t* v, struct rusage* u) {
  memset(u, 0, sizeof(*u));
  u->ru_utime.tv_sec = v[0];
  u->ru_utime.tv_usec = (suseconds_t)v[1];
  u->ru_stime.tv_sec = v[2];
  u->ru_stime.tv_usec = (suseconds_t)v[3];
  u->ru_maxrss = v[4];
  u->ru_ixrss = v[5];
  u->ru_idrss = v[6];
  u->ru_isrss = v[7];
  u->ru_minflt = v[8];
  u->ru_majflt = v[9];
  u->ru_nswap = v[10];
  u->ru_inblock = v[11];
  u->ru_oublock = v[12];
  u->ru_msgsnd = v[13];
  u->ru_msgrcv = v[14];
  u->ru_nsignals = v[15];
  u->ru_nvcsw = v[16];
  u->ru_nivcsw = v[17];
}

pid_t wait4(pid_t pid, int* status, int options, struct rusage* usage) {
  int64_t v[18];
  int r;

  /* -EMU_NET_RETRY: the loader let other green threads run, or a handler with SA_RESTART interrupted the wait. */
  do {
    r = emu_wait(pid, status, options, usage ? v : NULL);
  } while (r == -EMU_NET_RETRY);

  if (r < 0) {
    errno = -r;
    return -1;
  }

  if (usage) {
    if (r > 0)
      to_rusage(v, usage);
    else
      memset(usage, 0, sizeof(*usage));
  }

  return r;
}

pid_t wait3(int* status, int options, struct rusage* usage) {
  return wait4(-1, status, options, usage);
}

pid_t waitpid(pid_t pid, int* status, int options) {
  return wait4(pid, status, options, NULL);
}

int getrusage(int who, struct rusage* usage) {
  int64_t v[18];

  if (proc(P_GETRUSAGE, who, (long)(uintptr_t)v) < 0)
    return -1;
  to_rusage(v, usage);
  return 0;
}

extern int emu_fork(void);
extern void emu_mach_after_fork(void); /* mach-ipc.c: the child has no Mach port rights */
extern int emu_execve(const char*, char* const[], char* const[], const uint32_t*);
extern char** environ;

/* pthread_atfork: PREPARE in the reverse order of registration before the fork, PARENT and CHILD in the order of
   registration after it. */
#define MAX_ATFORK 64
static void (*atfork[MAX_ATFORK][3])(void);
static int n_atfork;

int pthread_atfork(void (*prepare)(void), void (*parent)(void), void (*child)(void)) {
  if (n_atfork == MAX_ATFORK)
    return ENOMEM;
  atfork[n_atfork][0] = prepare;
  atfork[n_atfork][1] = parent;
  atfork[n_atfork][2] = child;
  n_atfork++;
  return 0;
}

static void atfork_prepare(void) {
  for (int i = n_atfork - 1; i >= 0; i--)
    if (atfork[i][0])
      atfork[i][0]();
}

static void atfork_after(int child) {
  for (int i = 0; i < n_atfork; i++)
    if (atfork[i][child ? 2 : 1])
      atfork[i][child ? 2 : 1]();
}

#ifdef __LP64__
/* --native with real threads cannot copy the process (the loader answers emu_fork with ENOTSUP). fork (fork.S) then
   starts a child that runs in the parent's process, on its stack, until it calls execve or _exit, as after vfork. The
   child's dup2 and close are not carried out but recorded and passed to the new process as file actions, so the
   descriptors of the parent stay as they are. execve starts the program as posix_spawn does, _exit starts a shell that
   exits with the status, and the parent continues in fork with the pid of that process. Anything else that the child
   changes (memory, the working directory, signal handlers) it changes for the parent too. */
extern void emu_fork_resume(long pid) __attribute__((noreturn)); /* fork.S */

static struct {
  int active;
  pthread_t thread;
  void* actions;
} vfork_child;

long emu_fork_try(void) { /* called by fork.S; -1000 starts the child described above */
  int r;

  atfork_prepare();
  r = emu_fork();
  /* The child of the -1000 path runs in this process until execve or _exit, as after vfork, which runs no handlers
     of pthread_atfork: the PARENT handlers release what PREPARE took. */
  atfork_after(r == 0);
  if (r == -ENOTSUP)
    return -1000;
  if (r < 0) {
    errno = -r;
    return -1;
  }
  if (r == 0)
    emu_mach_after_fork();

  return r;
}

void emu_fork_begin(void) {
  posix_spawn_file_actions_init(&vfork_child.actions);
  vfork_child.thread = pthread_self();
  vfork_child.active = 1;
}

static int in_vfork_child(void) {
  return vfork_child.active && pthread_equal(vfork_child.thread, pthread_self());
}

static void vfork_done(long pid, int err) {
  posix_spawn_file_actions_destroy(&vfork_child.actions);
  vfork_child.active = 0;
  if (pid < 0)
    errno = err;
  emu_fork_resume(pid);
}

static int vfork_exec(const char* path, char* const argv[], char* const envp[]) {
  pid_t pid;
  int e = spawn(&pid, path, &vfork_child.actions, NULL, argv, envp, 0);

  if (e) {
    errno = e;
    return -1;
  }

  vfork_done(pid, 0);
  return 0;
}

void emu_vfork_exit(int status) {
  if (!in_vfork_child())
    return;

  char cmd[16] = "exit ";
  char digits[4];
  int n = 0, len = 5;
  unsigned v = (unsigned)status & 0xff;

  do
    digits[n++] = (char)('0' + v % 10);
  while ((v /= 10) != 0);
  while (n)
    cmd[len++] = digits[--n];
  cmd[len] = 0;

  char* const argv[] = {"sh", "-c", cmd, NULL};
  pid_t pid;
  int e = spawn(&pid, "/bin/sh", NULL, NULL, argv, environ, 0);

  vfork_done(e ? -1 : pid, e);
}

int emu_vfork_close(int fd) { /* 1 when the call was recorded */
  return in_vfork_child() && !posix_spawn_file_actions_addclose(&vfork_child.actions, fd);
}

/* login_tty in the child of a vfork-like fork: the new program becomes a session leader with FD as its controlling terminal. 1 when recorded. */
int emu_vfork_ctty(int fd) {
  struct action a = {ACT_CTTY, (uint32_t)fd, 0, 0, 0};

  return in_vfork_child() && !append(&vfork_child.actions, a);
}
#else
int emu_vfork_close(int fd) {
  (void)fd;
  return 0;
}

int emu_vfork_ctty(int fd) {
  (void)fd;
  return 0;
}

void emu_vfork_exit(int status) {
  (void)status;
}

pid_t fork(void) {
  int r;

  atfork_prepare();
  r = emu_fork();
  atfork_after(r == 0);
  if (r < 0) {
    errno = -r;
    return -1;
  }
  if (r == 0)
    emu_mach_after_fork();

  return r;
}
#endif

int execve(const char* path, char* const argv[], char* const envp[]) {
  uint32_t sig[2];

#ifdef __LP64__
  if (in_vfork_child())
    return vfork_exec(path, argv, envp);
#endif

  signal_state(&sig[0], &sig[1]);
  int r = emu_execve(path, argv, envp, sig);
  errno = r < 0 ? -r : EIO;
  return -1;
}

int execv(const char* path, char* const argv[]) {
  return execve(path, argv, environ);
}

pid_t wait(int* status) {
  return waitpid(-1, status, 0);
}

extern int emu_dup2(int, int);

int dup2(int from, int to) {
#ifdef __LP64__
  if (in_vfork_child() && from != to)
    return posix_spawn_file_actions_adddup2(&vfork_child.actions, from, to) ? -1 : to;
#endif

  int r = emu_dup2(from, to);

  if (r < 0) {
    errno = -r;
    return -1;
  }

  return r;
}

extern int emu_pipe(int*);

int pipe(int fds[2]) {
  int r = emu_pipe(fds);

  if (r < 0) {
    errno = -r;
    return -1;
  }

  return 0;
}

/* New in macOS 27; the SDK declares it weak, and programs built for older versions call it when their configure
   script found it. The flags are set after the pipe is made, not atomically. */
#ifndef O_CLOEXEC /* SDKs before iOS 5 */
#define O_CLOEXEC 0x1000000
#endif

int pipe2(int fds[2], int flags) {
  if (flags & ~(O_CLOEXEC | O_NONBLOCK)) {
    errno = EINVAL;
    return -1;
  }

  if (pipe(fds))
    return -1;

  for (int i = 0; i < 2; i++) {
    if ((flags & O_CLOEXEC) && fcntl(fds[i], F_SETFD, FD_CLOEXEC))
      return -1;
    if ((flags & O_NONBLOCK) && fcntl(fds[i], F_SETFL, O_NONBLOCK))
      return -1;
  }

  return 0;
}

/* PATH search over execve with the current environ (not the original environment: setenv must count).
   ENOENT and ENOTDIR go on to the next directory, EACCES is remembered. */
int execvp(const char* file, char* const argv[]) {
  const char* path;
  int eacces = 0;
  char buf[1024];

  if (!*file) {
    errno = ENOENT;
    return -1;
  }

  if (strchr(file, '/'))
    return execve(file, argv, environ);

  path = getenv("PATH");

  if (!path)
    path = "/usr/bin:/bin";

  for (;;) {
    const char* end = strchr(path, ':');
    size_t dir = end ? (size_t)(end - path) : strlen(path), flen = strlen(file);

    if (dir + flen + 2 <= sizeof(buf)) {
      if (dir) {
        memcpy(buf, path, dir);
        buf[dir] = '/';
        memcpy(buf + dir + 1, file, flen + 1);
      } else {
        memcpy(buf, file, flen + 1); /* an empty entry is the current directory */
      }

      execve(buf, argv, environ);

      if (errno == EACCES)
        eacces = 1;
      else if (errno != ENOENT && errno != ENOTDIR)
        return -1;
    }

    if (!end)
      break;

    path = end + 1;
  }

  errno = eacces ? EACCES : ENOENT;
  return -1;
}

/* execl, execle and execlp: the arguments up to the NULL into an array on the stack. */
#define LIST_ARGS(first, ap, argv)                                                                 \
  size_t n_ = 1;                                                                                   \
  va_start(ap, first);                                                                             \
  while (va_arg(ap, char*))                                                                        \
    n_++;                                                                                          \
  va_end(ap);                                                                                      \
  char* argv[n_ + 1];                                                                              \
  argv[0] = (char*)(first);                                                                        \
  va_start(ap, first);                                                                             \
  for (size_t i_ = 1; i_ <= n_; i_++)                                                              \
    argv[i_] = va_arg(ap, char*);

int execl(const char* path, const char* arg0, ...) {
  va_list ap;
  LIST_ARGS(arg0, ap, argv);
  va_end(ap);
  return execve(path, argv, environ);
}

int execle(const char* path, const char* arg0, ...) {
  va_list ap;
  LIST_ARGS(arg0, ap, argv);
  char* const* envp = va_arg(ap, char* const*);
  va_end(ap);
  return execve(path, argv, envp);
}

int execlp(const char* file, const char* arg0, ...) {
  va_list ap;
  LIST_ARGS(arg0, ap, argv);
  va_end(ap);
  return execvp(file, argv);
}

/* system: /bin/sh -c through posix_spawn. The caller ignores SIGINT and SIGQUIT and blocks SIGCHLD while it
   waits, as POSIX describes; the child gets the caller's mask and dispositions. A shell that cannot be started
   gives the status of exit(127). */
int system(const char* command) {
  if (!command)
    return access("/bin/sh", X_OK) == 0;

  struct sigaction ign, intr, quit;
  sigset_t chld, old, def;
  void* attr;
  int status = -1, e;
  pid_t pid;
  char* argv[] = {"sh", "-c", (char*)command, NULL};

  memset(&ign, 0, sizeof(ign));
  ign.sa_handler = SIG_IGN;
  sigaction(SIGINT, &ign, &intr);
  sigaction(SIGQUIT, &ign, &quit);
  sigemptyset(&chld);
  sigaddset(&chld, SIGCHLD);
  sigprocmask(SIG_BLOCK, &chld, &old);
  sigemptyset(&def);
  if (intr.sa_handler != SIG_IGN)
    sigaddset(&def, SIGINT);
  if (quit.sa_handler != SIG_IGN)
    sigaddset(&def, SIGQUIT);

  e = posix_spawnattr_init(&attr);
  if (!e) {
    posix_spawnattr_setsigmask(&attr, &old);
    posix_spawnattr_setsigdefault(&attr, &def);
    posix_spawnattr_setflags(&attr, SPAWN_SETSIGDEF | SPAWN_SETSIGMASK);
    e = posix_spawn(&pid, "/bin/sh", NULL, &attr, argv, environ);
    posix_spawnattr_destroy(&attr);
  }

  if (!e) {
    while (waitpid(pid, &status, 0) < 0) {
      if (errno != EINTR) {
        status = -1;
        break;
      }
    }
  } else {
    status = 127 << 8;
  }

  sigaction(SIGINT, &intr, NULL);
  sigaction(SIGQUIT, &quit, NULL);
  sigprocmask(SIG_SETMASK, &old, NULL);
  return status;
}

uid_t getuid(void) {
  return (uid_t)emu_process(P_GETUID, 0, 0);
}

uid_t geteuid(void) {
  return (uid_t)emu_process(P_GETEUID, 0, 0);
}

gid_t getgid(void) {
  return (gid_t)emu_process(P_GETGID, 0, 0);
}

gid_t getegid(void) {
  return (gid_t)emu_process(P_GETEGID, 0, 0);
}

int getgroups(int n, gid_t* groups) {
  return (int)proc(P_GETGROUPS, n, (long)(uintptr_t)groups);
}

pid_t getpgid(pid_t pid) {
  return (pid_t)proc(P_GETPGID, pid, 0);
}

pid_t getpgrp(void) {
  return getpgid(0);
}

int setpgid(pid_t pid, pid_t pgid) {
  return (int)proc(P_SETPGID, pid, pgid);
}

pid_t getsid(pid_t pid) {
  return (pid_t)proc(P_GETSID, pid, 0);
}

pid_t setsid(void) {
  return (pid_t)proc(P_SETSID, 0, 0);
}

/* rlim_t is 64 bits on every Darwin target. */
int getrlimit(int what, struct rlimit* r) {
  uint64_t v[2];

  if (proc(P_GETRLIMIT, what, (long)(uintptr_t)v) < 0)
    return -1;
  r->rlim_cur = v[0];
  r->rlim_max = v[1];
  return 0;
}

int setrlimit(int what, const struct rlimit* r) {
  uint64_t v[2] = {r->rlim_cur, r->rlim_max};

  return proc(P_SETRLIMIT, what, (long)(uintptr_t)v) < 0 ? -1 : 0;
}

/* ---- user ids and priorities, as for a process without privileges on macOS 26 ----
   The ids cannot change: the calls succeed for the current real or effective id and fail with EPERM otherwise (a
   process of root changes nothing either). */
static int id_ok(long id, long real, long eff) {
  return id == real || id == eff || geteuid() == 0;
}

static int id_result(int ok) {
  if (ok)
    return 0;
  errno = EPERM;
  return -1;
}

int setuid(uid_t u) {
  return id_result(id_ok(u, getuid(), geteuid()));
}

int seteuid(uid_t u) {
  return id_result(id_ok(u, getuid(), geteuid()));
}

int setreuid(uid_t r, uid_t e) {
  return id_result((r == (uid_t)-1 || id_ok(r, getuid(), geteuid())) && (e == (uid_t)-1 || id_ok(e, getuid(), geteuid())));
}

int setgid(gid_t g) {
  return id_result(id_ok(g, getgid(), getegid()));
}

int setegid(gid_t g) {
  return id_result(id_ok(g, getgid(), getegid()));
}

int setregid(gid_t r, gid_t e) {
  return id_result((r == (gid_t)-1 || id_ok(r, getgid(), getegid())) && (e == (gid_t)-1 || id_ok(e, getgid(), getegid())));
}

/* The ids cannot change after the start, so only a difference of the real and effective ids counts. */
int issetugid(void) {
  return getuid() != geteuid() || getgid() != getegid();
}

/* The emulator cannot change the group list, so the call fails also for root. */
int setgroups(int n, const gid_t* groups) {
  (void)n;
  (void)groups;
  errno = EPERM;
  return -1;
}

/* The nice value of the process is kept here (without effect on the host) and starts at 0 in every process. Other
   processes report 0. macOS clamps a value to -20..20 and refuses to lower it without privileges (EACCES). */
static int nice_value;

static int priority_target(int which, id_t who) {
  if (which < PRIO_PROCESS || which > PRIO_USER) {
    errno = EPERM; /* macOS 26 for which 7 */
    return -1;
  }
  if (which == PRIO_PROCESS && who != 0 && (pid_t)who != getpid())
    return kill((pid_t)who, 0) == 0 || errno == EPERM ? 1 : -1; /* ESRCH from kill */
  return 0;
}

int getpriority(int which, id_t who) {
  int t = priority_target(which, who);

  if (t < 0)
    return -1;
  return t ? 0 : nice_value;
}

int setpriority(int which, id_t who, int value) {
  int t = priority_target(which, who);

  if (t < 0)
    return -1;
  value = value < -20 ? -20 : value > 20 ? 20 : value;
  if (value < nice_value && geteuid() != 0) {
    errno = EACCES;
    return -1;
  }
  if (!t)
    nice_value = value;
  return 0;
}

int getdtablesize(void) {
  struct rlimit rl;

  return getrlimit(RLIMIT_NOFILE, &rl) ? -1 : rl.rlim_cur > 0x7fffffff ? 0x7fffffff : (int)rl.rlim_cur;
}
