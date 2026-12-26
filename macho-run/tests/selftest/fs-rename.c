// creat, renamex_np, renameatx_np and clonefileat (libc/file/rename-clone.c). The exit code is the number of the first
// failed check.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef AT_FDCWD
#define AT_FDCWD -2
#endif
#ifndef RENAME_SWAP
#define RENAME_SWAP 2
#define RENAME_EXCL 4
#endif
extern int renamex_np(const char*, const char*, unsigned);
extern int renameatx_np(int, const char*, int, const char*, unsigned);
extern int clonefileat(int, const char*, int, const char*, unsigned);
extern int fclonefileat(int, int, const char*, unsigned);

static int n;
#define CHECK(c)                                                                   \
  do {                                                                             \
    n++;                                                                           \
    if (!(c)) {                                                                    \
      fprintf(stderr, "check %d failed, line %d, errno %d\n", n, __LINE__, errno); \
      return n;                                                                    \
    }                                                                              \
  } while (0)

static int size(const char* p) {
  struct stat st;
  return stat(p, &st) ? -1 : (int)st.st_size;
}

int main(void) {
  char top[64], cwd[1024], p[128], q[128];

  snprintf(top, sizeof top, "/tmp/mrun-fs-rename-%d", (int)getpid());
  CHECK(mkdir(top, 0755) == 0 && getcwd(cwd, sizeof cwd) && chdir(top) == 0);
  umask(022);
  int fd = creat("a", 0600);
  CHECK(fd >= 0 && write(fd, "1", 1) == 1 && read(fd, p, 1) == -1 && errno == EBADF && close(fd) == 0);
  struct stat st;
  CHECK(stat("a", &st) == 0 && (st.st_mode & 07777) == 0600);
  fd = creat("b", 0644);
  CHECK(fd >= 0 && write(fd, "22", 2) == 2 && close(fd) == 0);
  CHECK((fd = creat("b", 0644)) >= 0 && size("b") == 0 && write(fd, "22", 2) == 2 && close(fd) == 0);

  CHECK(renamex_np("a", "b", RENAME_EXCL) == -1 && errno == EEXIST && size("a") == 1);
  CHECK(renamex_np("a", "b", RENAME_SWAP) == 0 && size("a") == 2 && size("b") == 1);
  CHECK(renamex_np("a", "gone", RENAME_SWAP) == -1 && errno == ENOENT);
  CHECK(renamex_np("a", "c", RENAME_EXCL) == 0 && size("a") == -1 && size("c") == 2);
  CHECK(renamex_np("c", "b", 0) == 0 && size("b") == 2);
  CHECK(renamex_np("b", "c", RENAME_SWAP | RENAME_EXCL) == -1 && errno == EINVAL);
  CHECK(renamex_np("b", "c", 0x80) == -1 && errno == EINVAL);
  CHECK(renamex_np("b", "c", 1 /* RENAME_SECLUDE */) == -1 && errno == ENOTSUP);
  CHECK(mkdir("d", 0755) == 0 && (fd = open("d", O_RDONLY)) >= 0);
  CHECK(renamex_np("d", "d/x", RENAME_EXCL) == -1 && errno == EINVAL); // into itself
  CHECK(renamex_np("d", "d/x/", 0) == -1 && errno == EINVAL);
  CHECK(renameatx_np(AT_FDCWD, "b", fd, "e", RENAME_EXCL) == 0 && size("d/e") == 2);
  snprintf(p, sizeof p, "%s/d/e", top);
  snprintf(q, sizeof q, "%s/e", top);
  CHECK(renameatx_np(1000, p, 1000, q, 0) == 0 && size("e") == 2);
  CHECK(renameatx_np(1000, "e", AT_FDCWD, "f", 0) == -1 && errno == EBADF && close(fd) == 0);

  CHECK(clonefileat(AT_FDCWD, "e", AT_FDCWD, "f", 0) == -1 && errno == ENOTSUP);
  CHECK(fclonefileat(0, AT_FDCWD, "f", 0) == -1 && errno == ENOTSUP);
  CHECK(unlink("e") == 0 && rmdir("d") == 0 && chdir(cwd) == 0 && rmdir(top) == 0);
  return 0;
}
