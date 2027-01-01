// getxattr, setxattr, getgroups and mincore with sizes that no buffer can have, and mincore where it fails.
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/xattr.h>
#include <unistd.h>

#define CHECK(c)                                                                                                       \
  do {                                                                                                                 \
    errno = 0;                                                                                                         \
    if (!(c)) {                                                                                                        \
      printf("huge-sizes: line %d: %s (errno %d)\n", __LINE__, #c, errno);                                             \
      return 1;                                                                                                        \
    }                                                                                                                  \
  } while (0)

int main(void) {
  alarm(20);
  const char *f = "huge-sizes.file";
  close(open(f, O_WRONLY | O_CREAT | O_TRUNC, 0644));
  CHECK(setxattr(f, "n", "hello", 5, 0, 0) == 0);

  // a buffer that is larger than any value is no error
  char buf[128] = {0};
  CHECK(getxattr(f, "n", buf, 1u << 30, 0, 0) == 5 && !memcmp(buf, "hello", 5));
  CHECK(getxattr(f, "n", buf, SIZE_MAX, 0, 0) == 5);
  CHECK(getxattr(f, "n", buf, SIZE_MAX / 2, 0, 0) == 5);
  CHECK(getxattr(f, "none", buf, SIZE_MAX, 0, 0) == -1 && errno == ENOATTR);
  CHECK(getxattr(f, "n", 0, 0, 0, 0) == 5);
  memset(buf, 0, sizeof buf);
  CHECK(getxattr(f, "n", buf, 0, 0, 0) == -1 && errno == ERANGE && !buf[0]);
  CHECK(getxattr(f, "n", buf, 4, 0, 0) == -1 && errno == ERANGE);
  CHECK(setxattr(f, "m", buf, SIZE_MAX, 0, 0) == -1 && errno == E2BIG);
  CHECK(setxattr(f, "m", buf, SIZE_MAX / 2, 0, 0) == -1 && errno == E2BIG);
  CHECK(setxattr(f, "z", 0, 0, 0, 0) == 0 && getxattr(f, "z", buf, 0, 0, 0) == 0);

  // A capacity of INT_MAX groups where there is room for such a buffer, else of what fits; none of them may be
  // written.
  static gid_t few[1 << 16];
  gid_t *groups = few;
  int room = 1 << 16;
  if (sizeof(void *) == 8) {
    void *many = mmap(0, (size_t)INT_MAX * sizeof(gid_t), PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
    if (many != MAP_FAILED) {
      groups = many;
      room = INT_MAX;
    }
  }
  int n = getgroups(0, 0);
  CHECK(n >= 0 && getgroups(room, groups) == n);

  // The end of the pages is not mapped, so a long list ends with a fault.
  size_t page = sysconf(_SC_PAGESIZE);
  char *p = mmap(0, 2 * page, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
  char *out = mmap(0, 2 * page, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
  CHECK(p != MAP_FAILED && out != MAP_FAILED && mprotect(out + page, page, PROT_NONE) == 0);
  p[0] = 1;
  char *vec = out + page - 64;
  CHECK(mincore(p, 2 * page, vec) == 0 && (vec[0] & 1));
  CHECK(mincore(p, SIZE_MAX, vec) == -1 && errno == EINVAL);
  CHECK(mincore(p, SIZE_MAX - (uintptr_t)p, vec) == -1 && errno == EINVAL);
  CHECK(mincore(p, SIZE_MAX / 2, vec) == -1 && errno == EFAULT);
  CHECK(mincore(p, 1u << 30, vec) == -1 && errno == EFAULT);
  CHECK(mincore(p, page, out + page) == -1 && errno == EFAULT);

  unlink(f);
  printf("huge-sizes: ok\n");
  return 0;
}
