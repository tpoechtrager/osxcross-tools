/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* copyfile(3): copyfile and fcopyfile for regular files, with COPYFILE_DATA, COPYFILE_STAT (mode, owner, times) and
   COPYFILE_XATTR, and the state of a copy. COPYFILE_ACL is accepted and does nothing. No host file system clones through
   this runtime: COPYFILE_CLONE copies, COPYFILE_CLONE_FORCE fails with ENOTSUP. Directories (COPYFILE_RECURSIVE) are not
   copied. */
#include <errno.h>
#include <fcntl.h>
#include <sys/syslimits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>
#include <mrun-old-sdk.h>

#define CF_ACL 1u
#define CF_STAT 2u
#define CF_XATTR 4u
#define CF_DATA 8u
#define CF_RECURSIVE (1u << 15)
#define CF_CHECK (1u << 16)
#define CF_EXCL (1u << 17)
#define CF_NOFOLLOW_SRC (1u << 18)
#define CF_NOFOLLOW_DST (1u << 19)
#define CF_MOVE (1u << 20)
#define CF_UNLINK (1u << 21)
#define CF_CLONE (1u << 24)
#define CF_CLONE_FORCE (1u << 25)

/* The items of copyfile_state_get and copyfile_state_set. */
enum {
  STATE_SRC_FD = 1,
  STATE_SRC_FILENAME,
  STATE_DST_FD,
  STATE_DST_FILENAME,
  STATE_QUARANTINE,
  STATE_STATUS_CB,
  STATE_STATUS_CTX,
  STATE_COPIED,
  STATE_XATTRNAME,
  STATE_WAS_CLONED
};

enum { COPY_DATA = 4, STAGE_PROGRESS = 4, ANSWER_QUIT = 2 }; /* what and stage of the callback, and its answer */

struct copyfile_state;
typedef int status_fn(int what, int stage, struct copyfile_state* state, const char* src, const char* dst, void* ctx);

struct copyfile_state {
  char *src, *dst;
  int in, out; /* -2: none. Those of a copy by name stay open until copyfile_state_free, as on macOS */
  int opened_in, opened_out;
  status_fn* status;
  void* ctx;
  off_t copied;
};

struct copyfile_state* copyfile_state_alloc(void) {
  struct copyfile_state* s = calloc(1, sizeof *s);

  if (s)
    s->in = s->out = -2;
  return s;
}

static void close_files(struct copyfile_state* s) {
  int saved = errno;

  if (s->opened_in)
    close(s->in);
  if (s->opened_out)
    close(s->out);
  if (s->opened_in)
    s->in = -2;
  if (s->opened_out)
    s->out = -2;
  s->opened_in = s->opened_out = 0;
  errno = saved;
}

int copyfile_state_free(struct copyfile_state* s) {
  if (s) {
    /* On macOS a state that has the name of a file also closes a descriptor that the caller set for it. */
    s->opened_in |= s->src && s->in >= 0;
    s->opened_out |= s->dst && s->out >= 0;
    close_files(s);
    free(s->src);
    free(s->dst);
    free(s);
  }

  return 0;
}

int copyfile_state_get(struct copyfile_state* s, uint32_t item, void* out) {
  if (!s || !out) {
    errno = EFAULT;
    return -1;
  }

  switch (item) {
  case STATE_SRC_FD:
    *(int*)out = s->in;
    return 0;
  case STATE_DST_FD:
    *(int*)out = s->out;
    return 0;
  case STATE_SRC_FILENAME:
    *(char**)out = s->src;
    return 0;
  case STATE_DST_FILENAME:
    *(char**)out = s->dst;
    return 0;
  case STATE_STATUS_CB:
    *(status_fn**)out = s->status;
    return 0;
  case STATE_STATUS_CTX:
    *(void**)out = s->ctx;
    return 0;
  case STATE_COPIED:
    *(off_t*)out = s->copied;
    return 0;
  case STATE_QUARANTINE:
  case STATE_XATTRNAME: /* the callback is called for the data only */
    *(void**)out = NULL;
    return 0;
  case STATE_WAS_CLONED:
    *(_Bool*)out = 0;
    return 0;
  default:
    errno = EINVAL;
    return -1;
  }
}

static int set_name(char** name, const char* value) {
  char* copy = value ? strdup(value) : NULL;

  if (value && !copy)
    return -1;
  free(*name);
  *name = copy;
  return 0;
}

int copyfile_state_set(struct copyfile_state* s, uint32_t item, const void* in) {
  if (!s || !in) {
    errno = EFAULT;
    return -1;
  }

  switch (item) { /* the descriptors, the number of bytes and the quarantine are pointed to, the others are the value */
  case STATE_SRC_FD:
    s->in = *(const int*)in;
    s->opened_in = 0;
    return 0;
  case STATE_DST_FD:
    s->out = *(const int*)in;
    s->opened_out = 0;
    return 0;
  case STATE_SRC_FILENAME:
    return set_name(&s->src, in);
  case STATE_DST_FILENAME:
    return set_name(&s->dst, in);
  case STATE_STATUS_CB:
    s->status = (status_fn*)(uintptr_t)in;
    return 0;
  case STATE_STATUS_CTX:
    s->ctx = (void*)(uintptr_t)in;
    return 0;
  default:
    errno = EINVAL;
    return -1;
  }
}

static int copy_data(int from, int to, struct copyfile_state* s) {
  char buf[65536];
  struct stat st;

  for (;;) {
    ssize_t n = read(from, buf, sizeof buf), off = 0;

    if (n < 0)
      return -1;
    if (n == 0) /* fcopyfile onto a longer file: its size becomes the number of bytes, wherever they were written */
      return fstat(to, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > s->copied ? ftruncate(to, s->copied) : 0;

    while (off < n) {
      ssize_t w = write(to, buf + off, (size_t)(n - off));

      if (w <= 0)
        return -1;
      off += w;
      s->copied += w;
    }

    if (s->status && s->status(COPY_DATA, STAGE_PROGRESS, s, s->src, s->dst, s->ctx) == ANSWER_QUIT) {
      errno = ECANCELED;
      return -1;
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

static int copy_open_files(int from, int to, struct copyfile_state* s, unsigned flags) {
  if (flags & CF_CHECK)
    return 0;
  if ((flags & CF_DATA) && copy_data(from, to, s) < 0) {
    int saved = errno;
    struct stat st;

    if (s->opened_out && fstat(to, &st) == 0 && S_ISREG(st.st_mode)) /* copyfile leaves no part of a file */
      unlink(s->dst);
    errno = saved;
    return -1;
  }

  if ((flags & CF_XATTR) && copy_xattrs(from, to) < 0)
    return -1;
  if ((flags & CF_STAT) && copy_stat(from, to) < 0)
    return -1;
  return 0;
}

int fcopyfile(int from, int to, struct copyfile_state* state, unsigned flags) {
  struct copyfile_state local = {.in = -2, .out = -2}, *s = state ? state : &local;

  close_files(s); /* of an earlier copy with this state */
  s->in = from;
  s->out = to;
  s->copied = 0;
  return copy_open_files(from, to, s, flags);
}

/* COPYFILE_NOFOLLOW_SRC of a symbolic link copies the link, with any flags. As on macOS, something else at the
   destination keeps its contents and gets the owner and times of the link. It also keeps its mode: a Linux link has none. */
static int copy_link(struct copyfile_state* s, const struct stat* st, unsigned flags) {
  char target[PATH_MAX];
  ssize_t n = readlink(s->src, target, sizeof target - 1);
  int saved = errno;

  if (n < 0)
    return -1;
  target[n] = 0;

  if (flags & CF_UNLINK)
    unlink(s->dst);

  if (symlink(target, s->dst) < 0 && (errno != EEXIST || (flags & CF_EXCL)))
    return -1;
  errno = saved;

  if (flags & CF_STAT) {
    struct timespec times[2] = {st->st_atimespec, st->st_mtimespec};

    (void)lchown(s->dst, st->st_uid, st->st_gid);
    errno = saved;

    if (utimensat(AT_FDCWD, s->dst, times, AT_SYMLINK_NOFOLLOW) < 0)
      return -1;
  }

  return flags & CF_MOVE ? unlink(s->src) : 0;
}

/* Opens the destination. macOS also writes to a file of the caller that its mode only lets it read: *mode gets that mode,
   which the caller restores, and stays -1 otherwise. */
static int open_destination(const char* name, int oflags, mode_t create, int* mode) {
  struct stat st;
  int fd = open(name, oflags, create);

  if (fd >= 0 || errno != EACCES)
    return fd;

  if (stat(name, &st) == 0 && S_ISREG(st.st_mode) && (st.st_mode & (S_IRUSR | S_IWUSR)) == S_IRUSR &&
      chmod(name, (st.st_mode & 07777) | S_IWUSR) == 0) {
    fd = open(name, oflags, create);

    if (fd >= 0) {
      *mode = st.st_mode & 07777;
      return fd;
    }

    (void)chmod(name, st.st_mode & 07777);
  }

  errno = EACCES;
  return -1;
}

static int copy_named(struct copyfile_state* s, unsigned flags) {
  struct stat st, old;
  int oflags, mode = -1, rc;

  if ((s->in >= 0 ? fstat(s->in, &st) : flags & CF_NOFOLLOW_SRC ? lstat(s->src, &st) : stat(s->src, &st)) < 0)
    return -1;

  if (S_ISDIR(st.st_mode) || (flags & (CF_RECURSIVE | CF_CLONE_FORCE))) {
    errno = ENOTSUP;
    return -1;
  }

  if (flags & CF_CHECK)
    return 0;

  /* A copy of a file onto itself succeeds and changes nothing. Opening it for writing would empty it. */
  if (s->out < 0 && !(flags & CF_EXCL)) {
    int saved = errno;

    if (((flags & CF_NOFOLLOW_DST) || S_ISLNK(st.st_mode) ? lstat(s->dst, &old) : stat(s->dst, &old)) == 0 && old.st_dev == st.st_dev &&
        old.st_ino == st.st_ino)
      return 0;
    errno = saved;
  }

  if (flags & CF_CLONE)
    flags |= CF_ACL | CF_STAT | CF_XATTR | CF_DATA | CF_EXCL;

  if (S_ISLNK(st.st_mode))
    return copy_link(s, &st, flags);

  if (s->in < 0) {
    s->in = open(s->src, O_RDONLY | O_CLOEXEC | ((flags & CF_NOFOLLOW_SRC) ? O_NOFOLLOW : 0));

    if (s->in < 0) {
      s->in = -2;
      return -1;
    }

    s->opened_in = 1;
  }

  if (s->out < 0) {
    oflags = O_WRONLY | O_CREAT | O_CLOEXEC | ((flags & CF_EXCL) ? O_EXCL : 0) | ((flags & CF_DATA) ? O_TRUNC : 0) |
             ((flags & CF_NOFOLLOW_DST) ? O_NOFOLLOW : 0);
    if (flags & CF_UNLINK) { /* other names of the old file keep its contents */
      int saved = errno;

      unlink(s->dst);
      errno = saved;
    }

    /* A new file can be written by its owner until COPYFILE_STAT sets the mode, as on macOS; Linux needs that for the
       extended attributes. */
    s->out = open_destination(s->dst, oflags, (st.st_mode & 0777) | S_IWUSR, &mode);

    if (s->out < 0) {
      s->out = -2;
      return -1;
    }

    s->opened_out = 1;
  }

  rc = copy_open_files(s->in, s->out, s, flags);

  if (mode >= 0 && (rc < 0 || !(flags & CF_STAT))) {
    int saved = errno;

    (void)fchmod(s->out, (mode_t)mode);
    errno = saved;
  }

  if (rc < 0)
    return -1;
  return flags & CF_MOVE ? unlink(s->src) : 0;
}

int copyfile(const char* from, const char* to, struct copyfile_state* state, unsigned flags) {
  struct copyfile_state local = {.in = -2, .out = -2}, *s = state ? state : &local;
  int rc = -1;

  close_files(s); /* of an earlier copy with this state */
  s->copied = 0;

  if ((!from && s->in < 0) || (!to && s->out < 0)) { /* a descriptor of the state replaces a name */
    errno = EINVAL;
    return -1;
  }

  if (set_name(&s->src, from) == 0 && set_name(&s->dst, to) == 0)
    rc = copy_named(s, flags);

  if (!state) {
    int saved = errno;

    close_files(&local);
    free(local.src);
    free(local.dst);
    errno = saved;
  }

  return rc;
}
