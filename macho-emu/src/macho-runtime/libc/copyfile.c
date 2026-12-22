/* copyfile(3): copyfile and fcopyfile for regular files, with COPYFILE_DATA, COPYFILE_STAT (mode, owner, times) and
   COPYFILE_XATTR. COPYFILE_ACL is accepted and does nothing. Directories (COPYFILE_RECURSIVE) are not copied. */
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>
#include <emu-old-sdk.h>

#define CF_ACL 1u
#define CF_STAT 2u
#define CF_XATTR 4u
#define CF_DATA 8u
#define CF_RECURSIVE (1u << 15)
#define CF_CHECK (1u << 16)
#define CF_EXCL (1u << 17)
#define CF_NOFOLLOW_SRC (1u << 18)
#define CF_NOFOLLOW_DST (1u << 19)
#define CF_UNLINK (1u << 21)

static int copy_data(int from, int to) {
  char buf[8192];

  for (;;) {
    ssize_t n = read(from, buf, sizeof buf), off = 0;

    if (n < 0)
      return -1;
    if (n == 0)
      return 0;

    while (off < n) {
      ssize_t w = write(to, buf + off, (size_t)(n - off));

      if (w <= 0)
        return -1;
      off += w;
    }
  }
}

static int copy_xattrs(int from, int to) {
  ssize_t size = flistxattr(from, NULL, 0, 0);
  char* names;
  int rc = 0;

  if (size <= 0)
    return size < 0 && errno != ENOTSUP ? -1 : 0;

  names = malloc((size_t)size);

  if (!names)
    return -1;

  size = flistxattr(from, names, (size_t)size, 0);

  for (ssize_t i = 0; i < size && rc == 0; i += (ssize_t)strlen(names + i) + 1) {
    ssize_t n = fgetxattr(from, names + i, NULL, 0, 0, 0);
    char* value = n >= 0 ? malloc(n ? (size_t)n : 1) : NULL;

    if (!value || fgetxattr(from, names + i, value, (size_t)n, 0, 0) < 0 || fsetxattr(to, names + i, value, (size_t)n, 0, 0) < 0)
      rc = -1;
    free(value);
  }

  free(names);
  return rc;
}

static int copy_stat(int from, int to) {
  struct stat st;
  struct timespec times[2];

  if (fstat(from, &st) < 0)
    return -1;

  times[0] = st.st_atimespec;
  times[1] = st.st_mtimespec;
  (void)fchown(to, st.st_uid, st.st_gid); /* only the owner may; the copy keeps its own owner otherwise */

  if (fchmod(to, st.st_mode & 07777) < 0 || futimens(to, times) < 0)
    return -1;
  return 0;
}

int fcopyfile(int from, int to, void* state, unsigned flags) {
  (void)state;

  if (flags & CF_CHECK)
    return 0;
  if ((flags & CF_DATA) && copy_data(from, to) < 0)
    return -1;
  if ((flags & CF_XATTR) && copy_xattrs(from, to) < 0)
    return -1;
  if ((flags & CF_STAT) && copy_stat(from, to) < 0)
    return -1;
  return 0;
}

int copyfile(const char* from, const char* to, void* state, unsigned flags) {
  struct stat st;
  int in, out, rc, oflags;

  (void)state;

  if (!from || !to) {
    errno = EINVAL;
    return -1;
  }

  if ((flags & CF_NOFOLLOW_SRC ? lstat(from, &st) : stat(from, &st)) < 0)
    return -1;

  if (S_ISDIR(st.st_mode) || (flags & CF_RECURSIVE)) {
    errno = ENOTSUP;
    return -1;
  }

  if (flags & CF_CHECK)
    return 0;

  in = open(from, O_RDONLY | ((flags & CF_NOFOLLOW_SRC) ? O_NOFOLLOW : 0));

  if (in < 0)
    return -1;

  oflags = O_WRONLY | O_CREAT | ((flags & CF_EXCL) ? O_EXCL : 0) | ((flags & CF_DATA) ? O_TRUNC : 0) |
           ((flags & CF_NOFOLLOW_DST) ? O_NOFOLLOW : 0);
  out = open(to, oflags, st.st_mode & 0777);

  if (out < 0 && errno == EACCES && (flags & CF_UNLINK)) {
    unlink(to);
    out = open(to, oflags, st.st_mode & 0777);
  }

  if (out < 0) {
    int saved = errno;

    close(in);
    errno = saved;
    return -1;
  }

  rc = fcopyfile(in, out, NULL, flags);

  {
    int saved = errno;

    close(in);
    close(out);
    errno = saved;
  }

  return rc;
}
