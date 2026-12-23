/* File system calls that take a directory descriptor, descriptor control, locks, file system information and
   directory traversal. The loader receives fixed-width requests (FileOp operations 32 and up, files-at.cpp)
   and the structs of the SDK are filled here. read, write, close, unlink and lseek report the errno of the
   host as a negative result: the stubs are emu_read, emu_write, emu_close, emu_unlink and emu_lseek. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/uio.h>
#include <emunet.h>
#include <unistd.h>

extern int emu_file_extra(int64_t*);
extern ssize_t emu_read(int, void*, size_t);
extern ssize_t emu_write(int, const void*, size_t);
extern int emu_close(int);
extern int emu_unlink(const char*);
extern off_t emu_lseek(int, off_t, int);

#ifndef AT_FDCWD /* iOS SDKs before 8 do not have them; the values are those of later SDKs */
#define EMU_OLD_SDK 1
#define AT_FDCWD -2
#endif
#ifndef AT_EACCESS
#define AT_EACCESS 0x0010
#endif
#ifndef AT_SYMLINK_NOFOLLOW
#define AT_SYMLINK_NOFOLLOW 0x0020
#endif
#ifndef AT_SYMLINK_FOLLOW
#define AT_SYMLINK_FOLLOW 0x0040
#endif
#ifndef AT_REMOVEDIR
#define AT_REMOVEDIR 0x0080
#endif
#ifdef EMU_OLD_SDK
int fstatat(int, const char*, struct stat*, int); /* file-info.c */
#endif

#ifndef SSIZE_MAX
#define SSIZE_MAX LONG_MAX
#endif
/* The commands of later SDKs; the older ones do not define them. */
#ifndef F_FLUSH_DATA
#define F_FLUSH_DATA 40
#endif
#ifndef F_BARRIERFSYNC
#define F_BARRIERFSYNC 85
#endif
#ifndef F_GETPATH_NOFIRMLINK
#define F_GETPATH_NOFIRMLINK 102
#endif
#ifndef F_OFD_SETLK
#define F_OFD_SETLK 90
#define F_OFD_SETLKW 91
#define F_OFD_GETLK 92
#endif

enum {
  OP_OPENAT = 32,
  OP_MKDIRAT,
  OP_UNLINKAT,
  OP_RENAMEAT,
  OP_SYMLINKAT,
  OP_READLINKAT,
  OP_LINKAT,
  OP_FCHMODAT,
  OP_FCHOWNAT,
  OP_UTIMENSAT,
  OP_FACCESSAT,
  OP_FCNTL,
  OP_FLOCK,
  OP_FSYNC,
  OP_STATFS,
  OP_FCHDIR,
  OP_UMASK,
  OP_MKFIFOAT
};

/* One request: 0 or -1 with errno. The value that the loader returns goes to RES. */
static int64_t fsop(int op, int fd, const void* a, int64_t b, int64_t c, int64_t extra, int* err) {
  int64_t req[] = {op, fd, (int64_t)(uintptr_t)a, b, c, extra};
  int e = emu_file_extra(req);

  *err = e;
  return e ? -1 : req[5];
}

static int64_t call(int op, int fd, const void* a, int64_t b, int64_t c, int64_t extra) {
  int e;
  int64_t r = fsop(op, fd, a, b, c, extra, &e);

  if (e)
    errno = e;
  return r;
}

/* ---- read, write, close, unlink, lseek ---- */

/* -EMU_NET_RETRY: a socket was not ready and the loader let another green thread run; ask again. */
ssize_t read(int fd, void* buf, size_t n) {
  ssize_t r;

  do {
    r = emu_read(fd, buf, n);
  } while (r == -EMU_NET_RETRY);

  if (r < 0) {
    errno = (int)-r;
    return -1;
  }

  return r;
}

ssize_t write(int fd, const void* buf, size_t n) {
  ssize_t r;

  do {
    r = emu_write(fd, buf, n);
  } while (r == -EMU_NET_RETRY);

  if (r < 0) {
    errno = (int)-r;
    return -1;
  }

  return r;
}

int close(int fd) {
  int r = emu_close(fd);

  if (r < 0) {
    errno = -r;
    return -1;
  }

  return 0;
}

/* libuv calls this name of close. */
int close_nocancel(int fd) __asm("_close$NOCANCEL");
int close_nocancel(int fd) {
  return close(fd);
}

int unlink(const char* path) {
  int r = emu_unlink(path);

  if (r < 0) {
    errno = -r;
    return -1;
  }

  return 0;
}

off_t lseek(int fd, off_t offset, int whence) {
  off_t r = emu_lseek(fd, offset, whence);

  if (r < 0) {
    errno = (int)-r;
    return -1;
  }

  return r;
}

/* readv and writev take the vectors one after the other: a short transfer ends the call. A vector that fails
   after data was transferred reports the data. */
#ifndef IOV_MAX
#define IOV_MAX 1024
#endif

ssize_t readv(int fd, const struct iovec* iov, int count) {
  ssize_t total = 0;
  size_t sum = 0;

  if (count < 0 || count > IOV_MAX) {
    errno = EINVAL;
    return -1;
  }

  for (int i = 0; i < count; i++) {
    sum += iov[i].iov_len;

    if ((ssize_t)iov[i].iov_len < 0 || sum > (size_t)SSIZE_MAX) {
      errno = EINVAL;
      return -1;
    }
  }

  for (int i = 0; i < count; i++) {
    if (!iov[i].iov_len)
      continue;
    ssize_t n = read(fd, iov[i].iov_base, iov[i].iov_len);

    if (n < 0)
      return total ? total : -1;
    total += n;

    if ((size_t)n < iov[i].iov_len)
      break;
  }

  return total;
}

ssize_t writev(int fd, const struct iovec* iov, int count) {
  ssize_t total = 0;
  size_t sum = 0;

  if (count < 0 || count > IOV_MAX) {
    errno = EINVAL;
    return -1;
  }

  for (int i = 0; i < count; i++) {
    sum += iov[i].iov_len;

    if ((ssize_t)iov[i].iov_len < 0 || sum > (size_t)SSIZE_MAX) {
      errno = EINVAL;
      return -1;
    }
  }

  for (int i = 0; i < count; i++) {
    if (!iov[i].iov_len)
      continue;
    ssize_t n = write(fd, iov[i].iov_base, iov[i].iov_len);

    if (n < 0)
      return total ? total : -1;
    total += n;

    if ((size_t)n < iov[i].iov_len)
      break;
  }

  return total;
}

/* ---- calls with a directory descriptor ---- */

int openat(int fd, const char* path, int flags, ...) {
  int mode = 0;

  if (flags & O_CREAT) {
    va_list ap;
    va_start(ap, flags);
    mode = va_arg(ap, int);
    va_end(ap);
  }

  return (int)call(OP_OPENAT, fd, path, flags, mode, 0);
}

int mkdirat(int fd, const char* path, mode_t mode) {
  return (int)call(OP_MKDIRAT, fd, path, 0, mode, 0);
}

int mkfifoat(int fd, const char* path, mode_t mode) {
  return (int)call(OP_MKFIFOAT, fd, path, 0, mode, 0);
}

int mkfifo(const char* path, mode_t mode) {
  return mkfifoat(AT_FDCWD, path, mode);
}

int unlinkat(int fd, const char* path, int flag) {
  return (int)call(OP_UNLINKAT, fd, path, flag, 0, 0);
}

int renameat(int fromfd, const char* from, int tofd, const char* to) {
  return (int)call(OP_RENAMEAT, fromfd, from, (int64_t)(uintptr_t)to, tofd, 0);
}

int symlinkat(const char* target, int fd, const char* path) {
  return (int)call(OP_SYMLINKAT, fd, target, (int64_t)(uintptr_t)path, 0, 0);
}

ssize_t readlinkat(int fd, const char* path, char* buf, size_t size) {
  return (ssize_t)call(OP_READLINKAT, fd, path, (int64_t)(uintptr_t)buf, (int64_t)size, 0);
}

int linkat(int fromfd, const char* from, int tofd, const char* to, int flag) {
  return (int)call(OP_LINKAT, fromfd, from, (int64_t)(uintptr_t)to, tofd, flag);
}

int fchmodat(int fd, const char* path, mode_t mode, int flag) {
  struct stat st;

  if (flag == AT_SYMLINK_NOFOLLOW) {
    if (fstatat(fd, path, &st, flag))
      return -1;
    if (S_ISLNK(st.st_mode))
      return 0; /* see lchmod */
    flag = 0;
  }

  return (int)call(OP_FCHMODAT, fd, path, flag, mode, 0);
}

int chown(const char* path, uid_t uid, gid_t gid) {
  return (int)call(OP_FCHOWNAT, AT_FDCWD, path, uid, gid, 0);
}

int lchown(const char* path, uid_t uid, gid_t gid) {
  return (int)call(OP_FCHOWNAT, AT_FDCWD, path, uid, gid, AT_SYMLINK_NOFOLLOW);
}

int fchown(int fd, uid_t uid, gid_t gid) {
  return (int)call(OP_FCHOWNAT, fd, 0, uid, gid, 0);
}

int fchownat(int fd, const char* path, uid_t uid, gid_t gid, int flag) {
  return (int)call(OP_FCHOWNAT, fd, path, uid, gid, flag);
}

/* Times in nanoseconds for the loader; -1 is "now", -2 leaves the time as it is (UTIME_NOW and UTIME_OMIT of
   Darwin are -1 and -2 in tv_nsec; the iPhoneOS 4.2 SDK does not define them). */
static int64_t ns(const struct timespec* t) {
  if (!t || t->tv_nsec == -1)
    return -1;
  if (t->tv_nsec == -2)
    return -2;
  if (t->tv_nsec < 0 || t->tv_nsec >= 1000000000)
    return INT64_MIN;
  return (int64_t)t->tv_sec * 1000000000 + t->tv_nsec;
}

static int times(int fd, const char* path, const struct timespec t[2], int flag) {
  int64_t a = ns(t), m = t ? ns(t + 1) : -1;

  if (a == INT64_MIN || m == INT64_MIN) {
    errno = EINVAL;
    return -1;
  }

  return (int)call(OP_UTIMENSAT, fd, path, a, m, flag);
}

int utimensat(int fd, const char* path, const struct timespec t[2], int flag) {
  return times(fd, path, t, flag);
}

int futimens(int fd, const struct timespec t[2]) {
  return times(fd, 0, t, 0);
}

int faccessat(int fd, const char* path, int mode, int flag) {
  return (int)call(OP_FACCESSAT, fd, path, mode, flag, 0);
}

int access(const char* path, int mode) {
  return (int)call(OP_FACCESSAT, AT_FDCWD, path, mode, 0, 0);
}

int fchdir(int fd) {
  return (int)call(OP_FCHDIR, fd, 0, 0, 0, 0);
}

/* The mask applies to the files that the host creates for the program. */
mode_t umask(mode_t mask) {
  return (mode_t)call(OP_UMASK, 0, 0, 0, mask & 0777, 0);
}

/* ---- descriptors, locks ---- */

int fcntl(int fd, int cmd, ...) {
  va_list ap;
  int64_t arg = 0;

  va_start(ap, cmd);
  switch (cmd) {
    case F_GETFD:
    case F_GETFL:
    case F_GETOWN:
    case F_FULLFSYNC:
    case F_BARRIERFSYNC:
    case F_FLUSH_DATA:
      break;
    case F_GETLK:
    case F_SETLK:
    case F_SETLKW:
    case F_PREALLOCATE:
    case F_GETPATH:
    case F_GETPATH_NOFIRMLINK:
    case F_OFD_GETLK:
    case F_OFD_SETLK:
    case F_OFD_SETLKW:
      arg = (int64_t)(uintptr_t)va_arg(ap, void*);
      break;
    default:
      arg = va_arg(ap, int);
      break;
  }

  va_end(ap);

  /* EMU_NET_RETRY: a handler with SA_RESTART interrupted the wait for a lock. */
  int e, r;

  do {
    r = (int)fsop(OP_FCNTL, fd, 0, cmd, arg, 0, &e);
  } while (e == EMU_NET_RETRY);
  if (e)
    errno = e;
  return r;
}

int dup(int fd) {
  return fcntl(fd, F_DUPFD, 0);
}

int flock(int fd, int op) {
  int e;

  /* EMU_NET_RETRY: a handler with SA_RESTART interrupted the wait for the lock. */
  do {
    fsop(OP_FLOCK, fd, 0, op, 0, 0, &e);
  } while (e == EMU_NET_RETRY);
  if (e) {
    errno = e;
    return -1;
  }
  return 0;
}

int fsync(int fd) {
  return (int)call(OP_FSYNC, fd, 0, 0, 0, 0);
}

int fdatasync(int fd) {
  return (int)call(OP_FSYNC, fd, 0, 1, 0, 0);
}

/* ---- file system information ---- */

/* The record of the loader: 13 words, then the three names. */
struct fsrec {
  int64_t bsize, iosize, blocks, bfree, bavail, files, ffree, fsid0, fsid1, owner, type, flags, subtype;
  char fstypename[16], mntonname[1024], mntfromname[1024];
};

static int fsinfo(int fd, const char* path, struct fsrec* r) {
  return (int)call(OP_STATFS, fd, path, 0, (int64_t)(uintptr_t)r, 0);
}

static int fsfill(struct statfs* s, const struct fsrec* r) {
  memset(s, 0, sizeof *s);
  s->f_bsize = (uint32_t)r->bsize;
  s->f_iosize = (int32_t)r->iosize;
  s->f_blocks = r->blocks;
  s->f_bfree = r->bfree;
  s->f_bavail = r->bavail;
  s->f_files = r->files;
  s->f_ffree = r->ffree;
  s->f_fsid.val[0] = (int32_t)r->fsid0;
  s->f_fsid.val[1] = (int32_t)r->fsid1;
  s->f_owner = (uid_t)r->owner;
  s->f_type = (uint32_t)r->type;
  s->f_flags = (uint32_t)r->flags;
  s->f_fssubtype = (uint32_t)r->subtype;
  strlcpy(s->f_fstypename, r->fstypename, sizeof s->f_fstypename);
  strlcpy(s->f_mntonname, r->mntonname, sizeof s->f_mntonname);
  strlcpy(s->f_mntfromname, r->mntfromname, sizeof s->f_mntfromname);
  return 0;
}

int statfs(const char* path, struct statfs* s) {
  struct fsrec local;

  if (fsinfo(-1, path, &local))
    return -1;
  return fsfill(s, &local);
}

int fstatfs(int fd, struct statfs* s) {
  struct fsrec local;

  if (fd < 0) {
    errno = EBADF;
    return -1;
  }

  if (fsinfo(fd, 0, &local))
    return -1;
  return fsfill(s, &local);
}

/* statvfs as Darwin derives it from statfs: the counts saturate at 32 bits. */
static unsigned sat(uint64_t v) {
  return v > 0xffffffffu ? 0xffffffffu : (unsigned)v;
}

static int vfsfill(struct statvfs* v, const struct fsrec* r) {
  memset(v, 0, sizeof *v);
  v->f_bsize = (unsigned long)r->iosize;
  v->f_frsize = (unsigned long)r->bsize;
  v->f_blocks = sat((uint64_t)r->blocks);
  v->f_bfree = sat((uint64_t)r->bfree);
  v->f_bavail = sat((uint64_t)r->bavail);
  v->f_files = sat((uint64_t)r->files);
  v->f_ffree = sat((uint64_t)r->ffree);
  v->f_favail = sat((uint64_t)r->ffree);
  v->f_fsid = (unsigned long)(uint32_t)r->fsid0;
  v->f_flag = (r->flags & 1 ? ST_RDONLY : 0) | (r->flags & 8 ? ST_NOSUID : 0);
  v->f_namemax = 255;
  return 0;
}

int statvfs(const char* path, struct statvfs* v) {
  struct fsrec r;

  if (fsinfo(-1, path, &r))
    return -1;
  return vfsfill(v, &r);
}

int fstatvfs(int fd, struct statvfs* v) {
  struct fsrec r;

  if (fd < 0) {
    errno = EBADF;
    return -1;
  }

  if (fsinfo(fd, 0, &r))
    return -1;
  return vfsfill(v, &r);
}

/* ---- directories ---- */

/* The entries are copies of the whole struct, so that they can be freed one by one. */
#ifdef EMU_OLD_SDK /* the prototypes of the iPhoneOS 4.2 SDK */
int scandir(const char* path, struct dirent*** list, int (*select)(struct dirent*),
            int (*compar)(const void*, const void*)) {
#else
int scandir(const char* path, struct dirent*** list, int (*select)(const struct dirent*),
            int (*compar)(const struct dirent**, const struct dirent**)) {
#endif
  DIR* d = opendir(path);
  struct dirent **v = 0, *e;
  size_t n = 0, cap = 0;

  if (!d)
    return -1;

  while ((e = readdir(d))) {
    if (select && !select(e))
      continue;

    if (n == cap) {
      struct dirent** nv = realloc(v, (cap = cap ? cap * 2 : 16) * sizeof *v);

      if (!nv)
        goto nomem;
      v = nv;
    }

    if (!(v[n] = malloc(sizeof **v)))
      goto nomem;
    memcpy(v[n++], e, sizeof **v);
  }

  closedir(d);

  if (compar && n > 1)
    qsort(v, n, sizeof *v, (int (*)(const void*, const void*))compar);
  *list = v;
  return (int)n;

nomem:
  while (n)
    free(v[--n]);
  free(v);
  closedir(d);
  errno = ENOMEM;
  return -1;
}

#ifdef EMU_OLD_SDK
int alphasort(const void* a, const void* b) {
  return strcmp((*(const struct dirent* const*)a)->d_name, (*(const struct dirent* const*)b)->d_name);
}
#else
int alphasort(const struct dirent** a, const struct dirent** b) {
  return strcmp((*a)->d_name, (*b)->d_name);
}
#endif

/* ---- ftw and nftw ----
   PHYS and the other flags are those of Darwin (ftw.h). Depth-first, the entries of a directory in the order of
   readdir. A callback that returns non-zero ends the walk with that value. */
struct walk {
  int (*nfn)(const char*, const struct stat*, int, struct FTW*);
  int (*fn)(const char*, const struct stat*, int);
  int flags;
  dev_t dev;
};

static int walk_one(struct walk* w, char* path, size_t len, int level, size_t base) {
  struct stat st;
  int type, r, isdir;
  struct FTW ftw = {(int)base, level};

  if ((w->flags & FTW_PHYS) ? lstat(path, &st) : stat(path, &st)) {
    int e = errno;

    if (!(w->flags & FTW_PHYS) && e == ENOENT && lstat(path, &st) == 0)
      type = FTW_SLN;
    else
      type = FTW_NS;

    // Darwin reports a start path that cannot be examined as an error and does not call the function.
    if (level == 0 && type == FTW_NS) {
      errno = e;
      return -1;
    }

    memset(&st, 0, sizeof st);
    return w->nfn ? w->nfn(path, &st, type, &ftw) : w->fn(path, &st, type);
  }

  if (level == 0)
    w->dev = st.st_dev;
  isdir = S_ISDIR(st.st_mode);

  if ((w->flags & FTW_MOUNT) && level > 0 && st.st_dev != w->dev)
    return 0;

  if (!isdir) {
    type = S_ISLNK(st.st_mode) ? FTW_SL : FTW_F;
    return w->nfn ? w->nfn(path, &st, type, &ftw) : w->fn(path, &st, type);
  }

  DIR* d = opendir(path);

  if (!d) {
    type = FTW_DNR;
    return w->nfn ? w->nfn(path, &st, type, &ftw) : w->fn(path, &st, type);
  }

  if (!(w->flags & FTW_DEPTH)) {
    r = w->nfn ? w->nfn(path, &st, FTW_D, &ftw) : w->fn(path, &st, FTW_D);

    if (r) {
      closedir(d);
      return r;
    }
  }

  struct dirent* e;

  while ((e = readdir(d))) {
    size_t n = strlen(e->d_name);

    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
      continue;

    if (len + 1 + n >= PATH_MAX) {
      continue;
    }

    size_t at = len;

    if (len && path[len - 1] != '/')
      path[at++] = '/';
    memcpy(path + at, e->d_name, n + 1);
    r = walk_one(w, path, at + n, level + 1, at);
    path[len] = 0;

    if (r) {
      closedir(d);
      return r;
    }
  }

  closedir(d);

  if (w->flags & FTW_DEPTH)
    return w->nfn ? w->nfn(path, &st, FTW_DP, &ftw) : w->fn(path, &st, FTW_DP);
  return 0;
}

static int walk(struct walk* w, const char* path) {
  char buf[PATH_MAX];
  size_t len = strlen(path), base = 0;

  if (!len) {
    errno = ENOENT;
    return -1;
  }

  if (len >= sizeof buf) {
    errno = ENAMETOOLONG;
    return -1;
  }

  memcpy(buf, path, len + 1);

  for (size_t i = 0; i < len; i++)
    if (buf[i] == '/' && i + 1 < len)
      base = i + 1;
  return walk_one(w, buf, len, 0, base);
}

int nftw(const char* path, int (*fn)(const char*, const struct stat*, int, struct FTW*), int nopenfd, int flags) {
  struct walk w = {fn, 0, flags, 0};

  (void)nopenfd;
  return walk(&w, path);
}

int ftw(const char* path, int (*fn)(const char*, const struct stat*, int), int nopenfd) {
  struct walk w = {0, fn, 0, 0};

  (void)nopenfd;
  return walk(&w, path);
}

/* ---- BSD calls, as for a process without privileges on macOS 26 ---- */

/* No file system of the host stores Darwin's file flags: clearing them succeeds, setting one fails with ENOTSUP. */
static int set_flags(const char* path, uint32_t flags, int nofollow) {
  struct stat st;

  if ((nofollow ? lstat : stat)(path, &st))
    return -1;
  if (flags) {
    errno = ENOTSUP;
    return -1;
  }
  return 0;
}

int chflags(const char* path, unsigned int flags) {
  return set_flags(path, flags, 0);
}

int lchflags(const char* path, unsigned int flags) {
  return set_flags(path, flags, 1);
}

int fchflags(int fd, unsigned int flags) {
  struct stat st;

  if (fstat(fd, &st))
    return -1;
  if (flags) {
    errno = ENOTSUP;
    return -1;
  }
  return 0;
}

/* Linux cannot change the mode of a symbolic link. Darwin can, and ignores it when it follows the link: programs that
   copy files, such as cp and tar, report an error if this fails. */
int lchmod(const char* path, mode_t mode) {
  struct stat st;

  if (lstat(path, &st))
    return -1;
  if (S_ISLNK(st.st_mode))
    return 0;
  return chmod(path, mode);
}

/* Only a FIFO can be made without privileges. */
int mknodat(int fd, const char* path, mode_t mode, dev_t dev) {
  (void)dev;
  if (S_ISFIFO(mode))
    return mkfifoat(fd, path, mode & 07777);
  errno = EPERM;
  return -1;
}

int mknod(const char* path, mode_t mode, dev_t dev) {
  return mknodat(AT_FDCWD, path, mode, dev);
}

/* Buffers are written by the host as it sees fit. */
void sync(void) {
}

static ssize_t pvector(int fd, const struct iovec* iov, int count, off_t at, int out) {
  ssize_t total = 0;

  if (count < 0 || count > IOV_MAX || at < 0) {
    errno = EINVAL;
    return -1;
  }

  for (int i = 0; i < count; i++) {
    if (!iov[i].iov_len)
      continue;
    ssize_t n = out ? pwrite(fd, iov[i].iov_base, iov[i].iov_len, at + total)
                    : pread(fd, iov[i].iov_base, iov[i].iov_len, at + total);

    if (n < 0)
      return total ? total : -1;
    total += n;

    if ((size_t)n < iov[i].iov_len)
      break;
  }

  return total;
}

ssize_t preadv(int fd, const struct iovec* iov, int count, off_t at) {
  return pvector(fd, iov, count, at, 0);
}

ssize_t pwritev(int fd, const struct iovec* iov, int count, off_t at) {
  return pvector(fd, iov, count, at, 1);
}

/* lockf() locks a section from the current offset, as BSD does it with fcntl record locks. */
int lockf(int fd, int func, off_t size) {
  struct flock l;

  memset(&l, 0, sizeof l);
  l.l_whence = SEEK_CUR;
  l.l_len = size;
  l.l_type = F_WRLCK;

  switch (func) {
    case F_ULOCK:
      l.l_type = F_UNLCK;
      return fcntl(fd, F_SETLK, &l);
    case F_LOCK:
      return fcntl(fd, F_SETLKW, &l);
    case F_TLOCK:
      return fcntl(fd, F_SETLK, &l);
    case F_TEST:
      if (fcntl(fd, F_GETLK, &l))
        return -1;
      if (l.l_type == F_UNLCK || l.l_pid == getpid())
        return 0;
      errno = EAGAIN;
      return -1;
  }

  errno = EINVAL;
  return -1;
}

/* ---- POSIX shared memory ---- */

/* An object is a file in /dev/shm of the host, so that processes share it by name. A host without it (a chroot, an
   Android kernel with a plain Linux system) gets a directory of the user in /tmp instead, where the objects of other
   users cannot be seen. Unlike on macOS, ftruncate can change the size of an object again and does not round it up to
   whole pages, and read and write work on it. */
#define SHM_NAME_MAX 31 /* PSHMNAMLEN */
#define SHM_PATH_MAX (64 + SHM_NAME_MAX)

/* The directory of the objects. -1: errno. */
static int shm_dir(char* dir, size_t size) {
  struct stat st;

  if (access("/dev/shm", W_OK | X_OK) == 0) {
    strlcpy(dir, "/dev/shm", size);
    return 0;
  }

  snprintf(dir, size, "/tmp/macho-run-shm.%u", (unsigned)geteuid());
  if (mkdir(dir, 0700) == 0)
    return chmod(dir, 0700); /* whatever the umask is */
  if (errno != EEXIST || lstat(dir, &st))
    return -1;
  if (!S_ISDIR(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 077)) { /* someone else made it */
    errno = EACCES;
    return -1;
  }
  return 0;
}

static int shm_path(const char* name, char* path, size_t size) {
  if (strlen(name) > SHM_NAME_MAX) {
    errno = ENAMETOOLONG;
    return -1;
  }

  if (shm_dir(path, size))
    return -1;
  strlcat(path, "/darwin.", size);
  size_t n = strlen(path);

  /* A '/' inside the name is part of the name. */
  for (const char* p = name[0] == '/' ? name + 1 : name; *p && n + 1 < size; p++)
    path[n++] = *p == '/' ? '\\' : *p;
  path[n] = 0;
  return 0;
}

int shm_open(const char* name, int flags, ...) {
  char path[SHM_PATH_MAX];
  int mode = 0;

  if (flags & O_CREAT) {
    va_list ap;
    va_start(ap, flags);
    mode = va_arg(ap, int);
    va_end(ap);
  }

  if (shm_path(name, path, sizeof path))
    return -1;

  int fd = open(path, flags | O_NOFOLLOW, mode);

  if (fd >= 0)
    fcntl(fd, F_SETFD, FD_CLOEXEC);
  return fd;
}

int shm_unlink(const char* name) {
  char path[SHM_PATH_MAX];

  return shm_path(name, path, sizeof path) ? -1 : unlink(path);
}
