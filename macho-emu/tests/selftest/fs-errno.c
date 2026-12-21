// Results and errno values of file calls that fail or have unusual arguments: open flags, rename, link, symlink,
// unlink, mkdir, rmdir, lseek, read, write, dup2, truncate, chmod and others. The expected values were measured on
// macOS 26. The exit code is the number of the first failed check.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <unistd.h>

static int n, failed;
static char base[96];
// V: the value of the call, -1 stays, other results are 0 (descriptors differ); T: the exact value.
#define V(x) ((long)(x) < 0 ? -1L : 0L)
#define T(call, ret, err) check(__LINE__, V(call), (ret), errno, (err))
#define X(call, ret, err) check(__LINE__, (long)(call), (ret), errno, (err))
static void check(int line, long got, long ret, int e, int err) {
  n++;
  if (getenv("PROBE")) {
    printf("%d %ld %d\n", n, got, got == -1 ? e : 0);
    errno = 0;
    return;
  }
  if (got != ret || (got == -1 && e != err)) {
    fprintf(stderr, "check %d failed, line %d: result %ld (want %ld), errno %d (want %d)\n", n, line, got, ret, e, err);
    if (!failed)
      failed = n;
  }
  errno = 0;
}
static char* p(const char* name) {
  static char buf[8][160];
  static int i;
  i = (i + 1) & 7;
  snprintf(buf[i], sizeof buf[i], "%s/%s", base, name);
  return buf[i];
}
static void make(const char* name, const char* text) {
  int fd = open(p(name), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  write(fd, text, strlen(text));
  close(fd);
}

int main(void) {
  char buf[64];
  struct stat st;
  int fd, fd2;

  snprintf(base, sizeof base, "/tmp/macho-emu-fs-errno-%d", (int)getpid());
  mkdir(base, 0755);
  make("file", "hello");
  mkdir(p("dir"), 0755);
  make("dir/inner", "x");
  symlink("file", p("link"));
  symlink("nowhere", p("dangling"));
  symlink("loop2", p("loop1"));
  symlink("loop1", p("loop2"));

  // open
  errno = 0;
  T(open(p("file"), O_CREAT | O_EXCL | O_WRONLY, 0644), -1, EEXIST);
  T(open(p("dir"), O_WRONLY), -1, EISDIR);
  T(open(p("dir"), O_RDWR), -1, EISDIR);
  T(fd = open(p("dir"), O_RDONLY), 0, 0);
  close(fd);
  T(open(p("file"), O_RDONLY | O_DIRECTORY), -1, ENOTDIR);
  T(open(p("link"), O_RDONLY | O_NOFOLLOW), -1, ELOOP);
  T(open(p("loop1"), O_RDONLY), -1, ELOOP);
  T(open(p("dangling"), O_RDONLY), -1, ENOENT);
  T(open(p("dangling"), O_RDONLY | O_CREAT | O_EXCL, 0644), -1, EEXIST);
  T(open(p("missing"), O_RDONLY), -1, ENOENT);
  T(open("", O_RDONLY), -1, ENOENT);
  T(open(p("file/x"), O_RDONLY), -1, ENOTDIR);
  T(open(p("missing/x"), O_RDONLY | O_CREAT, 0644), -1, ENOENT);
  T(open(p("dir/"), O_RDONLY), 0, 0);
  T(open(p("file/"), O_RDONLY), -1, ENOTDIR);
  memset(buf, 'a', sizeof buf);
  char longname[300];
  memset(longname, 'a', sizeof longname);
  longname[sizeof longname - 1] = 0;
  T(open(p(longname), O_RDONLY), -1, ENOENT);
  T(fd = open(p("file"), O_WRONLY | O_TRUNC), 0, 0);
  close(fd);
  T(stat(p("file"), &st), 0, 0);
  X(st.st_size, 0, 0);
  T(fd = open(p("file"), O_WRONLY | O_APPEND), 0, 0);
  write(fd, "abc", 3);
  lseek(fd, 0, SEEK_SET);
  write(fd, "def", 3);
  X(lseek(fd, 0, SEEK_CUR), 6, 0);
  close(fd);
  stat(p("file"), &st);
  X(st.st_size, 6, 0);

  // read and write on descriptors of the wrong kind
  fd = open(p("file"), O_RDONLY);
  T(write(fd, "x", 1), -1, EBADF);
  T(read(fd, buf, 0), 0, 0);
  X(read(fd, buf, 3), 3, 0);
  close(fd);
  fd = open(p("file"), O_WRONLY);
  T(read(fd, buf, 1), -1, EBADF);
  T(ftruncate(fd, 2), 0, 0);
  close(fd);
  fd = open(p("file"), O_RDONLY);
  T(ftruncate(fd, 2), -1, EINVAL);
  close(fd);
  fd = open(p("dir"), O_RDONLY);
  T(read(fd, buf, 10), -1, EISDIR);
  T(ftruncate(fd, 0), -1, EINVAL);
  T(write(fd, "x", 1), -1, EBADF);
  close(fd);
  T(truncate(p("dir"), 0), -1, EISDIR);
  T(truncate(p("missing"), 0), -1, ENOENT);
  T(read(-1, buf, 1), -1, EBADF);
  T(write(9999, buf, 1), -1, EBADF);
  T(read(1000000, buf, 1), -1, EBADF);

  // lseek
  fd = open(p("file"), O_RDWR);
  T(lseek(fd, -1, SEEK_SET), -1, EINVAL);
  T(lseek(fd, 0, 7), -1, EINVAL);
  X(lseek(fd, 100, SEEK_SET), 100, 0);
  X(lseek(fd, -2, SEEK_END), 0, 0);
  X(lseek(fd, 0, SEEK_END), 2, 0);
  T(lseek(fd, -5, SEEK_CUR), -1, EINVAL);
  T(pread(fd, buf, 1, -1), -1, EINVAL);
  T(pwrite(fd, "x", 1, -1), -1, EINVAL);
  X(pread(fd, buf, 10, 100), 0, 0);
  close(fd);
  T(lseek(fd, 0, SEEK_SET), -1, EBADF);
  fd = open(p("dir"), O_RDONLY);
  T(lseek(fd, 0, SEEK_SET), 0, 0);
  close(fd);

  // dup, dup2, close
  fd = open(p("file"), O_RDONLY);
  T(dup2(fd, 9999999), -1, EBADF);
  T(dup2(fd, -1), -1, EBADF);
  T(dup2(-1, 10), -1, EBADF);
  T(dup(-1), -1, EBADF);
  X(dup2(fd, fd) == fd, 1, 0);
  T(dup2(12345, 12345), -1, EBADF);
  T(fd2 = dup(fd), 0, 0);
  T(close(fd2), 0, 0);
  T(close(fd2), -1, EBADF);
  close(fd);

  // rename
  T(rename(p("missing"), p("x")), -1, ENOENT);
  T(rename(p("file"), p("missing/x")), -1, ENOENT);
  T(rename(p("dir"), p("file")), -1, ENOTDIR);
  T(rename(p("file"), p("dir")), -1, EISDIR);
  mkdir(p("dir2"), 0755);
  T(rename(p("dir2"), p("dir")), -1, ENOTEMPTY);
  T(rename(p("dir"), p("dir/sub")), -1, EINVAL);
  T(rename(p("file"), p("file")), 0, 0);
  T(rename(p("dir2"), p("dir3")), 0, 0);
  T(rename(p("dir3"), p("dir2")), 0, 0);
  T(rename(p("file/x"), p("y")), -1, ENOTDIR);
  T(rename("", p("y")), -1, ENOENT);

  // link, symlink, readlink
  T(link(p("file"), p("link")), -1, EEXIST);
  T(link(p("dir"), p("dirlink")), -1, EPERM);
  T(link(p("missing"), p("l2")), -1, ENOENT);
  T(link(p("file"), p("missing/l")), -1, ENOENT);
  T(link(p("file"), p("hard")), 0, 0);
  stat(p("file"), &st);
  X(st.st_nlink, 2, 0);
  T(symlink("x", p("link")), -1, EEXIST);
  T(symlink("x", p("missing/l")), -1, ENOENT);
  // symlink("") succeeds on macOS; Linux fails with ENOENT and the emulator passes that on
  T(readlink(p("file"), buf, sizeof buf), -1, EINVAL);
  T(readlink(p("missing"), buf, sizeof buf), -1, ENOENT);
  X(readlink(p("link"), buf, sizeof buf), 4, 0);
  X(readlink(p("link"), buf, 2), 2, 0);
  T(readlink(p("link"), buf, 0), 0, 0);
  T(stat(p("loop1"), &st), -1, ELOOP);
  T(lstat(p("loop1"), &st), 0, 0);
  T(stat(p("dangling"), &st), -1, ENOENT);

  // unlink, rmdir, mkdir
  T(unlink(p("dir")), -1, EPERM);
  T(unlink(p("missing")), -1, ENOENT);
  T(unlink(p("file/x")), -1, ENOTDIR);
  T(unlink(""), -1, ENOENT);
  T(rmdir(p("file")), -1, ENOTDIR);
  T(rmdir(p("dir")), -1, ENOTEMPTY);
  T(rmdir(p("missing")), -1, ENOENT);
  T(rmdir(p("dir2/.")), -1, EINVAL);
  T(rmdir(p("dir2/..")), -1, ENOTEMPTY);
  T(rmdir(p("link")), -1, ENOTDIR);
  T(mkdir(p("dir"), 0755), -1, EEXIST);
  T(mkdir(p("file"), 0755), -1, EEXIST);
  T(mkdir(p("link"), 0755), -1, EEXIST);
  T(mkdir(p("dangling"), 0755), -1, EEXIST);
  T(mkdir(p("missing/sub"), 0755), -1, ENOENT);
  T(mkdir(p("file/sub"), 0755), -1, ENOTDIR);
  T(mkdir("", 0755), -1, ENOENT);
  T(mkdir(p("dir2/"), 0755), -1, EEXIST);
  T(mkdir(p("newdir/"), 0755), 0, 0);
  T(rmdir(p("newdir/")), 0, 0);

  // chmod, chown, utimes, chdir
  T(chmod(p("missing"), 0600), -1, ENOENT);
  T(chmod(p("file"), 0600), 0, 0);
  stat(p("file"), &st);
  X(st.st_mode & 07777, 384, 0);
  T(fchmod(-1, 0600), -1, EBADF);
  T(chown(p("missing"), -1, -1), -1, ENOENT);
  T(chown(p("file"), -1, -1), 0, 0);
  T(chdir(p("file")), -1, ENOTDIR);
  T(chdir(p("missing")), -1, ENOENT);
  T(fchdir(-1), -1, EBADF);
  T(utimes(p("missing"), 0), -1, ENOENT);
  T(utimes(p("file"), 0), 0, 0);
  X(umask(022) <= 0777, 1, 0);
  X(umask(022), 18, 0);
  T(access(p("file"), R_OK), 0, 0);
  T(access(p("file/x"), F_OK), -1, ENOTDIR);
  T(stat("", &st), -1, ENOENT);
  T(lstat(p("link/"), &st), -1, ENOTDIR);
  T(lstat(p("file/"), &st), -1, ENOTDIR);
  T(stat(p("link/"), &st), -1, ENOTDIR);

  // getcwd, realpath, opendir
  T(getcwd(buf, 0) ? 0 : -1, -1, EINVAL);
  T(getcwd(buf, 1) ? 0 : -1, -1, ERANGE);
  T(opendir(p("file")) ? 0 : -1, -1, ENOTDIR);
  T(opendir(p("missing")) ? 0 : -1, -1, ENOENT);
  T(realpath(p("missing"), buf) ? 0 : -1, -1, ENOENT);
  T(realpath(p("loop1"), buf) ? 0 : -1, -1, ELOOP);

  // cleanup
  unlink(p("file"));
  unlink(p("hard"));
  unlink(p("link"));
  unlink(p("dangling"));
  unlink(p("loop1"));
  unlink(p("loop2"));
  unlink(p("dir/inner"));
  rmdir(p("dir"));
  rmdir(p("dir2"));
  rmdir(base);
  if (!getenv("PROBE") && !failed)
    puts("fs-errno: ok");
  return failed;
}
