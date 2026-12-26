// The *at calls with AT_FDCWD, relative directory descriptors and the flags: openat, mkdirat, unlinkat, renameat,
// symlinkat, readlinkat, linkat, fchmodat, fchownat, utimensat, futimens, and the errors of Darwin. The exit code
// is the number of the first failed check.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef AT_FDCWD
#define AT_FDCWD -2
#define AT_SYMLINK_NOFOLLOW 0x20
#define AT_SYMLINK_FOLLOW 0x40
#define AT_REMOVEDIR 0x80
#endif
#ifndef O_DIRECTORY
#define O_DIRECTORY 0x100000
#endif
extern int fstatat(int, const char*, struct stat*, int);
extern int openat(int, const char*, int, ...);
extern int mkdirat(int, const char*, mode_t);
extern int unlinkat(int, const char*, int);
extern int renameat(int, const char*, int, const char*);
extern int symlinkat(const char*, int, const char*);
extern ssize_t readlinkat(int, const char*, char*, size_t);
extern int linkat(int, const char*, int, const char*, int);
extern int fchmodat(int, const char*, mode_t, int);
extern int fchownat(int, const char*, uid_t, gid_t, int);
extern int utimensat(int, const char*, const struct timespec[2], int);
extern int futimens(int, const struct timespec[2]);

static int n;
#define CHECK(c)                                                                   \
  do {                                                                             \
    n++;                                                                           \
    if (!(c)) {                                                                    \
      fprintf(stderr, "check %d failed, line %d, errno %d\n", n, __LINE__, errno); \
      return n;                                                                    \
    }                                                                              \
  } while (0)

int main(void) {
  char top[64], a[96], b[96], cwd[1024], buf[64];
  struct stat st, st2;
  struct timespec ts[2] = {{1000000000, 5}, {1100000000, 7}};
  snprintf(top, sizeof top, "/tmp/mrun-fs-at-%d", (int)getpid());
  CHECK(mkdir(top, 0755) == 0);
  int d1 = open(top, O_RDONLY | O_DIRECTORY);
  CHECK(d1 >= 0);

  // mkdirat and openat relative to a descriptor
  CHECK(mkdirat(d1, "sub", 0750) == 0 && mkdirat(d1, "sub", 0750) == -1 && errno == EEXIST);
  int d2 = openat(d1, "sub", O_RDONLY | O_DIRECTORY);
  CHECK(d2 >= 0 && d2 != d1);
  int f = openat(d2, "file", O_RDWR | O_CREAT | O_EXCL, 0640);
  CHECK(f >= 0 && write(f, "data", 4) == 4);
  CHECK(openat(d2, "file", O_RDWR | O_CREAT | O_EXCL, 0640) == -1 && errno == EEXIST);
  snprintf(a, sizeof a, "%s/sub/file", top);
  CHECK(stat(a, &st) == 0 && st.st_size == 4 && (st.st_mode & 07777) == 0640);
  CHECK(openat(d2, "nofile", O_RDONLY) == -1 && errno == ENOENT);
  CHECK(openat(d2, a, O_RDONLY) >= 0); // absolute: the descriptor is ignored
  CHECK(openat(99999, "file", O_RDONLY) == -1 && errno == EBADF);
  CHECK(openat(f, "file", O_RDONLY) == -1 && errno == ENOTDIR);
  CHECK(openat(99999, a, O_RDONLY) >= 0);

  // openat with AT_FDCWD relative to the working directory
  CHECK(getcwd(cwd, sizeof cwd) && chdir(top) == 0);
  int g = openat(AT_FDCWD, "sub/file", O_RDONLY);
  CHECK(g >= 0 && read(g, buf, 4) == 4 && !memcmp(buf, "data", 4));
  CHECK(chdir(cwd) == 0);

  // symlinkat, readlinkat, and the flag of fstatat
  CHECK(symlinkat("file", d2, "link") == 0 && symlinkat("file", d2, "link") == -1 && errno == EEXIST);
  memset(buf, 0, sizeof buf);
  CHECK(readlinkat(d2, "link", buf, sizeof buf) == 4 && !memcmp(buf, "file", 4));
  CHECK(readlinkat(d2, "file", buf, sizeof buf) == -1 && errno == EINVAL);
  CHECK(readlinkat(d2, "nolink", buf, sizeof buf) == -1 && errno == ENOENT);
  CHECK(fstatat(d2, "link", &st, AT_SYMLINK_NOFOLLOW) == 0 && S_ISLNK(st.st_mode));

  // linkat: a hard link; AT_SYMLINK_FOLLOW links the target of a symbolic link
  CHECK(linkat(d2, "file", d1, "hard", 0) == 0);
  CHECK(fstatat(d1, "hard", &st, 0) == 0 && st.st_nlink == 2 && st.st_size == 4);
  CHECK(linkat(d2, "link", d1, "viafollow", AT_SYMLINK_FOLLOW) == 0);
  CHECK(fstatat(d1, "viafollow", &st, AT_SYMLINK_NOFOLLOW) == 0 && S_ISREG(st.st_mode) && st.st_nlink == 3);
  CHECK(linkat(d2, "file", d1, "hard", 0) == -1 && errno == EEXIST);
  CHECK(linkat(d2, "nofile", d1, "x", 0) == -1 && errno == ENOENT);
  CHECK(linkat(d2, "file", 99999, "x", 0) == -1 && errno == EBADF);

  // renameat between two directories, and rename onto a directory that is not empty
  CHECK(renameat(d1, "hard", d2, "moved") == 0);
  CHECK(fstatat(d1, "hard", &st, 0) == -1 && errno == ENOENT && fstatat(d2, "moved", &st, 0) == 0);
  CHECK(mkdirat(d1, "full", 0755) == 0 && mkdirat(d1, "full/inner", 0755) == 0);
  CHECK(mkdirat(d1, "empty", 0755) == 0);
  CHECK(renameat(d1, "empty", d1, "full") == -1 && errno == ENOTEMPTY && errno == 66);
  CHECK(renameat(d1, "nofile", d1, "x") == -1 && errno == ENOENT);

  // fchmodat, fchownat (no change), utimensat with a descriptor, with AT_FDCWD and for a link
  CHECK(fchmodat(d2, "file", 0600, 0) == 0 && fstatat(d2, "file", &st, 0) == 0 && (st.st_mode & 07777) == 0600);
  CHECK(fchmodat(d2, "nofile", 0600, 0) == -1 && errno == ENOENT);
  CHECK(fchmodat(99999, "file", 0600, 0) == -1 && errno == EBADF);
  CHECK(fchmodat(d2, "file", 0600, 0x1234) == -1 && errno == EINVAL);
  CHECK(fchownat(d2, "file", (uid_t)-1, (gid_t)-1, 0) == 0);
  CHECK(fchownat(d2, "nofile", (uid_t)-1, (gid_t)-1, 0) == -1 && errno == ENOENT);
  CHECK(utimensat(d2, "file", ts, 0) == 0 && fstatat(d2, "file", &st, 0) == 0);
  CHECK(st.st_atimespec.tv_sec == 1000000000 && st.st_atimespec.tv_nsec == 5 && st.st_mtimespec.tv_nsec == 7);
  struct timespec omit[2] = {{0, -2}, {1200000000, 0}}; // UTIME_OMIT, then a time
  CHECK(utimensat(d2, "file", omit, 0) == 0 && fstatat(d2, "file", &st2, 0) == 0);
  CHECK(st2.st_atimespec.tv_sec == 1000000000 && st2.st_mtimespec.tv_sec == 1200000000 && st2.st_mtimespec.tv_nsec == 0);
  CHECK(utimensat(d2, "link", ts, AT_SYMLINK_NOFOLLOW) == 0 && fstatat(d2, "link", &st, AT_SYMLINK_NOFOLLOW) == 0);
  CHECK(st.st_mtimespec.tv_sec == 1100000000 && st.st_mtimespec.tv_nsec == 7);
  CHECK(fstatat(d2, "file", &st, 0) == 0 && st.st_mtimespec.tv_sec == 1200000000); // the target did not change
  CHECK(futimens(f, ts) == 0 && fstat(f, &st) == 0 && st.st_mtimespec.tv_sec == 1100000000);
  struct timespec now[2] = {{0, -1}, {0, -1}}; // UTIME_NOW
  CHECK(futimens(f, now) == 0 && fstat(f, &st) == 0 && st.st_mtimespec.tv_sec > 1600000000);
  CHECK(utimensat(d2, "nofile", ts, 0) == -1 && errno == ENOENT);
  CHECK(futimens(99999, ts) == -1 && errno == EBADF);

  // unlinkat: a file, a directory (needs AT_REMOVEDIR; Darwin gives EPERM without), the errors
  CHECK(unlinkat(d1, "full", 0) == -1 && errno == EPERM && errno == 1);
  CHECK(unlinkat(d1, "full", AT_REMOVEDIR) == -1 && errno == ENOTEMPTY);
  CHECK(unlinkat(d1, "full/inner", AT_REMOVEDIR) == 0 && unlinkat(d1, "full", AT_REMOVEDIR) == 0);
  CHECK(unlinkat(d1, "empty", AT_REMOVEDIR) == 0);
  CHECK(unlinkat(d2, "file", AT_REMOVEDIR) == -1 && errno == ENOTDIR);
  CHECK(unlinkat(d2, "nofile", 0) == -1 && errno == ENOENT);
  CHECK(unlinkat(99999, "file", 0) == -1 && errno == EBADF);
  CHECK(unlinkat(d2, "file", 0x1234) == -1 && errno == EINVAL);
  CHECK(unlink(top) == -1 && errno == EPERM);
  CHECK(unlinkat(d2, "file", 0) == 0 && unlinkat(d2, "link", 0) == 0 && unlinkat(d2, "moved", 0) == 0);
  CHECK(unlinkat(d1, "viafollow", 0) == 0);
  CHECK(unlinkat(d1, "sub", AT_REMOVEDIR) == 0);

  close(g);
  close(f);
  close(d2);
  close(d1);
  CHECK(rmdir(top) == 0);
  puts("fs-at: ok");
  return 0;
}
