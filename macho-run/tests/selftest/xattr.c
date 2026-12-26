/* Extended attributes: getxattr, setxattr, listxattr, removexattr and the f variants, with the errno values of macOS 26.
   The expected output is what macOS 26 prints. The files are made in XDIR (default /tmp). Where that file system has
   no extended attributes (the tmpfs of Linux before 6.6), the program checks that the calls fail with ENOTSUP and
   starts its output with "limit:". */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

static void show(const char* what, long r) {
  if (r < 0)
    printf("%s: -1 errno %d\n", what, errno);
  else
    printf("%s: %ld\n", what, r);
}

static int cmp(const void* a, const void* b) {
  return strcmp(*(char* const*)a, *(char* const*)b);
}

/* The names that listxattr returns, sorted. */
static void list(const char* what, const char* path, int fd, int options) {
  char buf[1024];
  ssize_t n = fd >= 0 ? flistxattr(fd, buf, sizeof buf, options) : listxattr(path, buf, sizeof buf, options);

  if (n < 0) {
    printf("%s: -1 errno %d\n", what, errno);
    return;
  }

  char* names[16];
  int count = 0;

  for (ssize_t i = 0; i < n && count < 16; i += (ssize_t)strlen(buf + i) + 1)
    names[count++] = buf + i;
  qsort(names, (size_t)count, sizeof names[0], cmp);
  printf("%s: %zd bytes, %d names:", what, n, count);
  for (int i = 0; i < count; i++)
    printf(" %s", names[i]);
  printf("\n");
}

static int refused(long r) {
  return r == -1 && errno == ENOTSUP;
}

/* The checks without extended attributes. */
static int without(const char* file, int fd) {
  char value[8];
  int ok = refused(getxattr(file, "com.example.a", value, sizeof value, 0, 0)) &&
           refused(fgetxattr(fd, "com.example.a", value, sizeof value, 0, 0)) &&
           refused(setxattr(file, "com.example.a", "v", 1, 0, 0)) &&
           refused(fsetxattr(fd, "com.example.a", "v", 1, 0, 0)) &&
           refused(removexattr(file, "com.example.a", 0)) && refused(fremovexattr(fd, "com.example.a", 0)) &&
           listxattr(file, NULL, 0, 0) == 0 && flistxattr(fd, NULL, 0, 0) == 0;

  ok = ok && getxattr("/tmp/mrun-xattr-no-such-file", "com.example.a", value, sizeof value, 0, 0) == -1 &&
       errno == ENOENT && fgetxattr(999, "com.example.a", value, sizeof value, 0, 0) == -1 && errno == EBADF;
  puts(ok ? "every call failed as it should" : "a call did NOT fail as it should");
  return ok ? 0 : 1;
}

int main(void) {
  const char* base = getenv("XDIR") ? getenv("XDIR") : "/tmp";
  char dir[512], file[544], link[544];
  char value[64];
  int fd;

  snprintf(dir, sizeof dir, "%s/mrun-xattr-%d", base, (int)getpid());
  snprintf(file, sizeof file, "%s/f", dir);
  snprintf(link, sizeof link, "%s/l", dir);
  mkdir(dir, 0700);
  fd = open(file, O_RDWR | O_CREAT, 0600);
  symlink("f", link);

  if (refused(setxattr(file, "com.example.probe", "p", 1, 0, 0))) {
    printf("limit: no extended attributes in %s\n", base);
    int r = without(file, fd);

    close(fd);
    unlink(link);
    unlink(file);
    rmdir(dir);
    return r;
  }

  removexattr(file, "com.example.probe", 0);

  list("empty list", file, -1, 0);
  show("size of the list", listxattr(file, NULL, 0, 0));
  show("get missing", getxattr(file, "com.example.a", value, sizeof value, 0, 0));
  show("remove missing", removexattr(file, "com.example.a", 0));
  show("set a", setxattr(file, "com.example.a", "alpha", 5, 0, 0));
  show("set b through the descriptor", fsetxattr(fd, "com.example.b", "beta!", 5, 0, 0));
  show("set empty value", setxattr(file, "com.example.empty", "", 0, 0, 0));
  show("set binary value", setxattr(file, "com.example.bin", "\x01\x00\xff", 3, 0, 0));
  show("create existing", setxattr(file, "com.example.a", "x", 1, 0, XATTR_CREATE));
  show("replace missing", setxattr(file, "com.example.none", "x", 1, 0, XATTR_REPLACE));
  show("create and replace", setxattr(file, "com.example.a", "x", 1, 0, XATTR_CREATE | XATTR_REPLACE));
  show("replace existing", setxattr(file, "com.example.a", "ALPHA2", 6, 0, XATTR_REPLACE));
  show("position 1", setxattr(file, "com.example.a", "x", 1, 1, 0));
  show("bad option", setxattr(file, "com.example.a", "x", 1, 0, 0x1000));
  show("bad get option", getxattr(file, "com.example.a", value, sizeof value, 0, 0x1000));
  show("get position 1", getxattr(file, "com.example.a", value, sizeof value, 1, 0));

  memset(value, 0, sizeof value);
  show("get a", getxattr(file, "com.example.a", value, sizeof value, 0, 0));
  printf("value [%s]\n", value);
  show("size of a", getxattr(file, "com.example.a", NULL, 0, 0, 0));
  show("get a into 3 bytes", getxattr(file, "com.example.a", value, 3, 0, 0));
  memset(value, 0, sizeof value);
  show("fget b", fgetxattr(fd, "com.example.b", value, sizeof value, 0, 0));
  printf("value [%s]\n", value);
  show("get empty", getxattr(file, "com.example.empty", value, sizeof value, 0, 0));
  show("get binary", getxattr(file, "com.example.bin", value, sizeof value, 0, 0));
  printf("binary %02x %02x %02x\n", (unsigned char)value[0], (unsigned char)value[1], (unsigned char)value[2]);

  list("list", file, -1, 0);
  list("flist", NULL, fd, 0);
  show("list into 5 bytes", listxattr(file, value, 5, 0));
  show("remove b", fremovexattr(fd, "com.example.b", 0));
  show("remove b again", removexattr(file, "com.example.b", 0));
  list("list after remove", file, -1, 0);

  /* names */
  char longname[200];

  memset(longname, 'n', sizeof longname);
  longname[127] = 0;
  show("name of 127", setxattr(file, longname, "v", 1, 0, 0));
  longname[128] = 0;
  longname[127] = 'n';
  show("name of 128", setxattr(file, longname, "v", 1, 0, 0));
  show("empty name", setxattr(file, "", "v", 1, 0, 0));
  show("name of the host's kind", setxattr(file, "user.x", "v", 1, 0, 0));
  show("get that name", getxattr(file, "user.x", value, sizeof value, 0, 0));
  show("com.apple name", setxattr(file, "com.apple.metadata:kMDItemWhereFroms", "w", 1, 0, 0));
  list("list at the end", file, -1, 0);

  /* symbolic links */
  show("set on the link target", setxattr(link, "com.example.l", "t", 1, 0, 0));
  show("get through the link", getxattr(link, "com.example.l", value, sizeof value, 0, 0));
  show("get on the link itself", getxattr(link, "com.example.l", value, sizeof value, 0, XATTR_NOFOLLOW));

  /* errors of the file */
  show("missing file", getxattr("/tmp/mrun-xattr-no-such-file", "com.example.a", value, sizeof value, 0, 0));
  show("bad descriptor", fgetxattr(999, "com.example.a", value, sizeof value, 0, 0));
  show("list of a missing file", listxattr("/tmp/mrun-xattr-no-such-file", NULL, 0, 0));

  close(fd);
  unlink(link);
  unlink(file);
  rmdir(dir);
  return 0;
}
