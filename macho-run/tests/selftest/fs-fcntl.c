// open flags, fcntl (descriptor and status flags, F_DUPFD, F_GETPATH, locks, F_FULLFSYNC), flock, dup, fsync, and
// the errno values of Darwin for descriptors. The exit code is the number of the first failed check.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef O_DIRECTORY
#define O_DIRECTORY 0x100000
#endif
#ifndef O_CLOEXEC
#define O_CLOEXEC 0x1000000
#endif
#ifndef F_DUPFD_CLOEXEC
#define F_DUPFD_CLOEXEC 67
#endif
#ifndef F_FULLFSYNC
#define F_FULLFSYNC 51
#endif
#ifndef F_GETPATH
#define F_GETPATH 50
#endif
#ifndef F_OFD_SETLK
#define F_OFD_SETLK 90
#define F_OFD_GETLK 92
#endif
extern int fsync(int);
extern int fdatasync(int);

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
  char dir[64], file[96], link[96], buf[1100], real[1100];
  struct stat st;
  snprintf(dir, sizeof dir, "/tmp/mrun-fs-fcntl-%d", (int)getpid());
  snprintf(file, sizeof file, "%s/file", dir);
  snprintf(link, sizeof link, "%s/link", dir);
  CHECK(mkdir(dir, 0755) == 0);

  // O_EXCL, O_APPEND, O_TRUNC, O_NOFOLLOW (ELOOP is 62 on Darwin), O_DIRECTORY
  int fd = open(file, O_RDWR | O_CREAT | O_EXCL, 0644);
  CHECK(fd >= 0 && write(fd, "abc", 3) == 3);
  CHECK(open(file, O_RDWR | O_CREAT | O_EXCL, 0644) == -1 && errno == EEXIST && errno == 17);
  close(fd);
  fd = open(file, O_WRONLY | O_APPEND);
  CHECK(fd >= 0 && lseek(fd, 0, SEEK_SET) == 0 && write(fd, "def", 3) == 3);
  CHECK(fstat(fd, &st) == 0 && st.st_size == 6);
  CHECK((fcntl(fd, F_GETFL) & (O_ACCMODE | O_APPEND)) == (O_WRONLY | O_APPEND));
  CHECK(fcntl(fd, F_SETFL, 0) == 0 && (fcntl(fd, F_GETFL) & O_APPEND) == 0 && (fcntl(fd, F_GETFL) & O_ACCMODE) == O_WRONLY);
  close(fd);
  fd = open(file, O_RDONLY | O_TRUNC);
  CHECK(fd >= 0 && stat(file, &st) == 0 && st.st_size == 0);
  close(fd);
  CHECK(symlink("file", link) == 0);
  CHECK(open(link, O_RDONLY | O_NOFOLLOW) == -1 && errno == ELOOP && errno == 62);
  CHECK((fd = open(link, O_RDONLY)) >= 0);
  close(fd);
  CHECK(open(file, O_RDONLY | O_DIRECTORY) == -1 && errno == ENOTDIR);
  CHECK((fd = open(dir, O_RDONLY | O_DIRECTORY)) >= 0);
  CHECK(read(fd, buf, 10) == -1 && errno == EISDIR);
  close(fd);
  CHECK(open(dir, O_WRONLY) == -1 && errno == EISDIR);
  CHECK(open("/no/such/file", O_RDONLY) == -1 && errno == ENOENT);
  CHECK(fopen("/no/such/file", "r") == 0 && errno == ENOENT);
  CHECK(fopen(dir, "w") == 0 && errno == EISDIR);

  // close-on-exec: O_CLOEXEC, F_GETFD, F_SETFD
  fd = open(file, O_RDWR);
  CHECK(fd >= 0 && fcntl(fd, F_GETFD) == 0);
  CHECK(fcntl(fd, F_SETFD, FD_CLOEXEC) == 0 && fcntl(fd, F_GETFD) == FD_CLOEXEC);
  CHECK(fcntl(fd, F_SETFD, 0) == 0 && fcntl(fd, F_GETFD) == 0);
  close(fd);
  fd = open(file, O_RDWR | O_CLOEXEC);
  CHECK(fd >= 0 && fcntl(fd, F_GETFD) == FD_CLOEXEC);

  // dup and F_DUPFD share the file offset; the copy has no close-on-exec flag, F_DUPFD_CLOEXEC has
  CHECK(write(fd, "0123456789", 10) == 10);
  int d = dup(fd);
  CHECK(d >= 0 && d != fd && fcntl(d, F_GETFD) == 0);
  CHECK(lseek(d, 0, SEEK_CUR) == 10 && lseek(d, 2, SEEK_SET) == 2 && lseek(fd, 0, SEEK_CUR) == 2);
  CHECK(read(fd, buf, 3) == 3 && !memcmp(buf, "234", 3));
  int d2 = fcntl(fd, F_DUPFD, 100);
  CHECK(d2 >= 100 && fcntl(d2, F_GETFD) == 0);
  int d3 = fcntl(fd, F_DUPFD_CLOEXEC, 200);
  CHECK(d3 >= 200 && fcntl(d3, F_GETFD) == FD_CLOEXEC);
  CHECK(read(d3, buf, 2) == 2 && !memcmp(buf, "56", 2));
  close(d3);
  close(d2);
  close(d);

  // F_GETPATH and F_FULLFSYNC, fsync, fdatasync
  CHECK(realpath(file, real) != 0);
  CHECK(fcntl(fd, F_GETPATH, buf) == 0 && !strcmp(buf, real));
  CHECK(fcntl(fd, F_FULLFSYNC) == 0 && fsync(fd) == 0 && fdatasync(fd) == 0);
  CHECK(fsync(12345) == -1 && errno == EBADF);

  // a pipe: non-blocking reads fail with EAGAIN (35 on Darwin), lseek fails with ESPIPE
  int p[2];
  CHECK(pipe(p) == 0);
  CHECK(fcntl(p[0], F_SETFL, O_NONBLOCK) == 0 && (fcntl(p[0], F_GETFL) & O_NONBLOCK) && (fcntl(p[0], F_GETFL) & O_ACCMODE) == O_RDONLY);
  CHECK(read(p[0], buf, 1) == -1 && errno == EAGAIN && errno == 35);
  CHECK(write(p[1], "x", 1) == 1 && read(p[0], buf, 1) == 1);
  CHECK(fcntl(p[0], F_SETFL, 0) == 0 && !(fcntl(p[0], F_GETFL) & O_NONBLOCK));
  CHECK(lseek(p[0], 0, SEEK_SET) == -1 && errno == ESPIPE);
  close(p[0]);
  close(p[1]);

  // flock: a second description of the same file conflicts (EWOULDBLOCK is EAGAIN, 35)
  int a = open(file, O_RDWR), b = open(file, O_RDWR);
  CHECK(a >= 0 && b >= 0);
  CHECK(flock(a, LOCK_EX) == 0);
  CHECK(flock(b, LOCK_EX | LOCK_NB) == -1 && errno == EWOULDBLOCK && errno == 35);
  CHECK(flock(b, LOCK_SH | LOCK_NB) == -1 && errno == EAGAIN);
  CHECK(flock(a, LOCK_UN) == 0 && flock(b, LOCK_SH | LOCK_NB) == 0 && flock(a, LOCK_SH | LOCK_NB) == 0);
  CHECK(flock(a, LOCK_EX | LOCK_NB) == -1 && errno == EAGAIN);
  CHECK(flock(12345, LOCK_SH) == -1 && errno == EBADF);
  // Darwin tests LOCK_UN, LOCK_EX and LOCK_SH in this order; none of them is EBADF.
  CHECK(flock(a, 0x40) == -1 && errno == EBADF && flock(a, 0) == -1 && errno == EBADF && flock(a, LOCK_NB) == -1 && errno == EBADF);
  CHECK(flock(b, LOCK_UN) == 0 && flock(a, LOCK_SH | LOCK_EX | LOCK_NB) == 0 && flock(b, LOCK_SH | LOCK_NB) == -1 && errno == EWOULDBLOCK); // EX wins
  CHECK(flock(a, LOCK_EX | LOCK_UN) == 0 && flock(b, LOCK_EX | LOCK_NB) == 0); // UN wins
  close(a);
  close(b);

  // record locks with Darwin's struct flock: a lock of the same process does not conflict with itself; the
  // locks of an open file description (F_OFD_*) conflict with another description
  fd = open(file, O_RDWR);
  struct flock fl = {.l_start = 2, .l_len = 5, .l_pid = 0, .l_type = F_WRLCK, .l_whence = SEEK_SET};
  CHECK(fd >= 0 && fcntl(fd, F_SETLK, &fl) == 0);
  struct flock q = {.l_start = 0, .l_len = 0, .l_type = F_WRLCK, .l_whence = SEEK_SET};
  CHECK(fcntl(fd, F_GETLK, &q) == 0 && q.l_type == F_UNLCK);
  fl.l_type = F_UNLCK;
  CHECK(fcntl(fd, F_SETLK, &fl) == 0);
  int o1 = open(file, O_RDWR), o2 = open(file, O_RDWR);
  fl = (struct flock){.l_start = 2, .l_len = 5, .l_type = F_WRLCK, .l_whence = SEEK_SET};
  CHECK(o1 >= 0 && o2 >= 0 && fcntl(o1, F_OFD_SETLK, &fl) == 0);
  q = (struct flock){.l_start = 0, .l_len = 0, .l_type = F_RDLCK, .l_whence = SEEK_SET};
  CHECK(fcntl(o2, F_OFD_GETLK, &q) == 0 && q.l_type == F_WRLCK && q.l_start == 2 && q.l_len == 5);
  CHECK(fcntl(o2, F_OFD_SETLK, &fl) == -1 && (errno == EAGAIN || errno == EACCES));
  close(o1);
  close(o2);
  close(fd);
  fl.l_type = 7;
  fd = open(file, O_RDWR);
  CHECK(fd >= 0 && fcntl(fd, F_SETLK, &fl) == -1 && errno == EINVAL);
  close(fd);

  // errors
  CHECK(fcntl(12345, F_GETFD) == -1 && errno == EBADF);
  // An unknown command: Darwin hands it to the file system (ENOTTY); pipes and sockets are no vnodes (EBADF).
  int uf = open(file, O_RDONLY), up[2];
  CHECK(uf >= 0 && fcntl(uf, 9999) == -1 && errno == ENOTTY && fcntl(uf, -5) == -1 && errno == EINVAL);
  CHECK(pipe(up) == 0 && fcntl(up[0], 9999) == -1 && errno == EBADF);
  close(uf);
  close(up[0]);
  close(up[1]);
  CHECK(fcntl(fd, F_GETFD) == -1 && errno == EBADF); // fd was closed above
  CHECK(close(12345) == -1 && errno == EBADF && close(-1) == -1 && errno == EBADF);
  CHECK(read(12345, buf, 1) == -1 && errno == EBADF && write(12345, buf, 1) == -1 && errno == EBADF);
  CHECK(lseek(12345, 0, SEEK_SET) == -1 && errno == EBADF);
  CHECK(dup(12345) == -1 && errno == EBADF);
  CHECK(unlink("/no/such/file") == -1 && errno == ENOENT);
  CHECK(unlink(dir) == -1 && errno == EPERM);
  CHECK(rmdir(dir) == -1 && errno == ENOTEMPTY && errno == 66);
  CHECK(rmdir(file) == -1 && errno == ENOTDIR);

  CHECK(close(fd = open(file, O_RDONLY)) == 0 && close(fd) == -1 && errno == EBADF);
  close(3);
  CHECK(unlink(link) == 0 && unlink(file) == 0 && rmdir(dir) == 0);
  puts("fs-fcntl: ok");
  return 0;
}
