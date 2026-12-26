//--- copyfile-fsstat.c
/* copyfile, fcopyfile with the flags of copyfile(3), getfsstat and getmntinfo. The expected output is what macOS 26
   prints. The files are made in XDIR (default /tmp). Where that file system has no extended attributes, the copies
   have none, and the program prints what it prints otherwise if getxattr fails with ENOTSUP. */
#include <copyfile.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

static void result(const char* what, int r) {
  if (r < 0)
    printf("%s: -1 errno %d\n", what, errno);
  else
    printf("%s: %d\n", what, r);
}

static void slurp(const char* path, char* out, size_t n) {
  int fd = open(path, O_RDONLY);
  ssize_t got = fd < 0 ? -1 : read(fd, out, n - 1);

  out[got < 0 ? 0 : got] = 0;
  if (fd >= 0)
    close(fd);
}

static int supported;

/* The length of the attribute that a copy with COPYFILE_XATTR got. */
static ssize_t copied(const char* path) {
  char text[64];
  ssize_t n = getxattr(path, "com.example.copy", text, sizeof text, 0, 0);

  if (supported)
    return n;
  return n == -1 && errno == ENOTSUP ? 2 : -2;
}

int main(void) {
  const char* base = getenv("XDIR") ? getenv("XDIR") : "/tmp";
  char dir[512], src[544], dst[544];
  char text[64];
  struct stat s1, s2;
  int fd;

  snprintf(dir, sizeof dir, "%s/mrun-copyfile-test", base);
  snprintf(src, sizeof src, "%s/src", dir);
  snprintf(dst, sizeof dst, "%s/dst", dir);
  unlink(src);
  unlink(dst);
  rmdir(dir);
  mkdir(dir, 0700);
  fd = open(src, O_RDWR | O_CREAT, 0640);
  write(fd, "some data\n", 10);
  close(fd);
  supported = !(setxattr(src, "com.example.copy", "xv", 2, 0, 0) == -1 && errno == ENOTSUP);
  chmod(src, 0640);

  umask(022);
  result("copyfile data", copyfile(src, dst, NULL, COPYFILE_DATA));
  slurp(dst, text, sizeof text);
  stat(dst, &s2);
  printf("data %s, mode %o, xattr %zd\n", strcmp(text, "some data\n") == 0 ? "same" : "DIFFERENT", s2.st_mode & 0777,
         getxattr(dst, "com.example.copy", text, sizeof text, 0, 0));
  result("copyfile onto an existing file with COPYFILE_EXCL", copyfile(src, dst, NULL, COPYFILE_DATA | COPYFILE_EXCL));
  unlink(dst);

  result("copyfile stat", copyfile(src, dst, NULL, COPYFILE_STAT));
  result("stat of the copy", stat(dst, &s2));
  unlink(dst);

  result("copyfile all", copyfile(src, dst, NULL, COPYFILE_ALL));
  stat(src, &s1);
  stat(dst, &s2);
  printf("all: mode %o, mtime %s, xattr %zd\n", s2.st_mode & 0777, s1.st_mtimespec.tv_sec == s2.st_mtimespec.tv_sec ? "same" : "DIFFERENT",
         copied(dst));
  unlink(dst);

  result("copyfile xattr", copyfile(src, dst, NULL, COPYFILE_DATA | COPYFILE_XATTR));
  printf("xattr %zd\n", copied(dst));
  unlink(dst);

  result("copyfile missing source", copyfile("/tmp/mrun-copyfile-none", dst, NULL, COPYFILE_DATA));

  {
    int in = open(src, O_RDONLY), out = open(dst, O_RDWR | O_CREAT, 0600);

    result("fcopyfile data", fcopyfile(in, out, NULL, COPYFILE_DATA));
    slurp(dst, text, sizeof text);
    printf("fcopyfile data %s\n", strcmp(text, "some data\n") == 0 ? "same" : "DIFFERENT");
    close(in);
    close(out);
  }

  unlink(dst);
  unlink(src);
  rmdir(dir);

  /* the mounted file systems */
  int n = getfsstat(NULL, 0, MNT_NOWAIT);

  printf("getfsstat count: %d\n", n >= 1);

  struct statfs* list = malloc(sizeof *list * (size_t)(n + 8));
  int got = getfsstat(list, (int)sizeof *list * (n + 8), MNT_NOWAIT), root = 0, named = 1;

  for (int i = 0; i < got; i++) {
    if (strcmp(list[i].f_mntonname, "/") == 0)
      root = 1;
    if (!list[i].f_fstypename[0] || !list[i].f_mntfromname[0] || list[i].f_bsize == 0)
      named = 0;
  }

  printf("getfsstat: %d entries ok, root %d, every entry named %d\n", got >= 1, root, named);
  got = getfsstat(list, (int)sizeof *list, MNT_NOWAIT);
  printf("getfsstat room for one: %d\n", got == 1);

  struct statfs* mounts = NULL;
  int count = getmntinfo(&mounts, MNT_NOWAIT);

  printf("getmntinfo: %d\n", count >= 1 && mounts != NULL);
  return 0;
}
//--- copyfile-fsstat.expected
copyfile data: 0
data same, mode 640, xattr -1
copyfile onto an existing file with COPYFILE_EXCL: -1 errno 17
copyfile stat: 0
stat of the copy: 0
copyfile all: 0
all: mode 640, mtime same, xattr 2
copyfile xattr: 0
xattr 2
copyfile missing source: -1 errno 2
fcopyfile data: 0
fcopyfile data same
getfsstat count: 1
getfsstat: 1 entries ok, root 1, every entry named 1
getfsstat room for one: 1
getmntinfo: 1
