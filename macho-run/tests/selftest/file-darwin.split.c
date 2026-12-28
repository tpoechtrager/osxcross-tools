//--- file-darwin.c
/* File calls that behave differently on Darwin and Linux: a bad path pointer, lseek with SEEK_HOLE and SEEK_DATA, link
   and lchmod on a symbolic link, realpath, pathconf, ftruncate and fsync. The .expected file is the output on macOS 27. */
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void result(const char* what, long r) {
  printf("%s: %d %s\n", what, r < 0 ? -1 : 0, r < 0 ? strerror(errno) : "");
}

static void resolve(const char* root, const char* path) {
  char buf[PATH_MAX] = "";
  char* r = realpath(path, buf);
  size_t n = strlen(root);

  printf("realpath %s: %s %s\n", path, r ? "found" : strerror(errno), strncmp(buf, root, n) ? buf : buf + n);
}

int main(void) {
  char dir[] = "/tmp/file-darwin.XXXXXX", root[PATH_MAX];
  struct stat a, b;
  int fd;
  off_t hole, data;

  if (!mkdtemp(dir) || chdir(dir) || !realpath(".", root))
    return 1;

  result("open", open((char*)8, O_RDONLY));
  result("unlink", unlink((char*)8));
  result("mkdir", mkdir((char*)8, 0755));
  result("rename", rename((char*)8, "x"));
  result("access", access((char*)8, F_OK));
  result("chmod", chmod((char*)8, 0600));
  result("unlinkat", unlinkat(AT_FDCWD, (char*)8, 0));
  result("mkdirat", mkdirat(AT_FDCWD, (char*)8, 0755));
  result("readlink", readlink((char*)8, root, sizeof root));
  result("chdir", chdir((char*)8));
  result("truncate", truncate((char*)8, 0));
  result("stat", stat((char*)8, &a));
  result("lstat", lstat((char*)8, &a));
  result("fstatat", fstatat(AT_FDCWD, (char*)8, &a, 0));

  fd = open("sparse", O_RDWR | O_CREAT, 0600);
  pwrite(fd, "x", 1, 0);
  pwrite(fd, "x", 1, 8 << 20);
  hole = lseek(fd, 0, SEEK_HOLE);
  data = lseek(fd, 4 << 20, SEEK_DATA);
  printf("hole %d data %d\n", hole > 0 && hole < 4 << 20, data > 4 << 20 && data <= 8 << 20);
  printf("data at 0: %d\n", (int)lseek(fd, 0, SEEK_DATA));
  result("SEEK_DATA after the end", lseek(fd, 9 << 20, SEEK_DATA));
  close(fd);

  symlink("sparse", "symlink");
  result("link", link("symlink", "hardlink"));
  lstat("hardlink", &a);
  stat("sparse", &b);
  printf("same file %d, links %d\n", a.st_ino == b.st_ino, (int)b.st_nlink);
  result("lchmod", lchmod("symlink", 0400));
  result("fchmodat", fchmodat(AT_FDCWD, "symlink", 0400, AT_SYMLINK_NOFOLLOW));
  stat("sparse", &b);
  printf("mode %o\n", b.st_mode & 0777);

  mkdir("d", 0755);
  resolve(root, "d/../sparse");
  resolve(root, "symlink");
  resolve(root, "missing");
  resolve(root, "d/missing/x");
  resolve(root, "d/");
  resolve(root, "sparse/");
  errno = 0;
  printf("realpath NULL: %d %d\n", realpath(NULL, NULL) != NULL, errno == EINVAL);
  printf("pathconf %ld %ld\n", pathconf(".", _PC_CASE_PRESERVING), pathconf(".", _PC_NAME_CHARS_MAX));

  /* Devices, a pipe and a new size or a flush. */
  int null = open("/dev/null", O_RDWR), reading = open("/dev/null", O_RDONLY), ends[2];

  pipe(ends);
  result("ftruncate /dev/null", ftruncate(null, 100));
  result("ftruncate /dev/null, negative", ftruncate(null, -1));
  result("ftruncate /dev/null, read-only", ftruncate(reading, 100));
  result("ftruncate pipe", ftruncate(ends[1], 100));
  result("fsync /dev/null", fsync(null));
  result("fsync pipe", fsync(ends[1]));
  result("F_FULLFSYNC /dev/null", fcntl(null, F_FULLFSYNC));
  result("F_FULLFSYNC pipe", fcntl(ends[1], F_FULLFSYNC));

  unlink("hardlink");
  unlink("symlink");
  unlink("sparse");
  rmdir("d");
  chdir("/");
  rmdir(dir);
  return 0;
}
//--- file-darwin.expected
open: -1 Bad address
unlink: -1 Bad address
mkdir: -1 Bad address
rename: -1 Bad address
access: -1 Bad address
chmod: -1 Bad address
unlinkat: -1 Bad address
mkdirat: -1 Bad address
readlink: -1 Bad address
chdir: -1 Bad address
truncate: -1 Bad address
stat: -1 Bad address
lstat: -1 Bad address
fstatat: -1 Bad address
hole 1 data 1
data at 0: 0
SEEK_DATA after the end: -1 Device not configured
link: 0 
same file 1, links 2
lchmod: 0 
fchmodat: 0 
mode 600
realpath d/../sparse: found /sparse
realpath symlink: found /sparse
realpath missing: No such file or directory /missing
realpath d/missing/x: No such file or directory /d/missing
realpath d/: found /d
realpath sparse/: found /sparse
realpath NULL: 0 1
pathconf 1 255
ftruncate /dev/null: 0 
ftruncate /dev/null, negative: -1 Invalid argument
ftruncate /dev/null, read-only: -1 Invalid argument
ftruncate pipe: -1 Invalid argument
fsync /dev/null: 0 
fsync pipe: -1 Invalid argument
F_FULLFSYNC /dev/null: -1 Operation not supported by device
F_FULLFSYNC pipe: -1 Bad file descriptor
