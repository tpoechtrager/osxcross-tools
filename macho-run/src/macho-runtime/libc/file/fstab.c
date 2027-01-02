/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The file systems: getmntinfo and getfsstat list the mounts of the host (/proc/self/mounts of a Linux host, else only
   /), each as statfs reports it, with the names and the type of the list. There is no /etc/fstab on macOS: the getfsent calls find nothing. */
#include <errno.h>
#include <fcntl.h>
#include <fstab.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <unistd.h>
#include <mrun-old-sdk.h>

static struct statfs* mnt_list;

/* Decodes the octal escapes of /proc/self/mounts (\040 is a space) in place. */
static void unescape(char* s) {
  char* d = s;

  for (; *s; s++)
    if (s[0] == '\\' && s[1] >= '0' && s[1] <= '3' && s[2] >= '0' && s[2] <= '7' && s[3] >= '0' && s[3] <= '7') {
      *d++ = (char)((s[1] - '0') * 64 + (s[2] - '0') * 8 + (s[3] - '0'));
      s += 3;
    } else
      *d++ = *s;
  *d = 0;
}

/* The mounts of the host, one per line: device, directory, type, options (NULL if the host has no such file). */
static char* mount_lines(void) {
  int fd = open("/proc/self/mounts", O_RDONLY | O_CLOEXEC);
  size_t n = 0, cap = 16384;
  char* buf;
  ssize_t r;

  if (fd < 0)
    return NULL;
  buf = malloc(cap + 1);
  while (buf && (r = read(fd, buf + n, cap - n)) > 0)
    if ((n += (size_t)r) == cap) {
      char* b = realloc(buf, 2 * cap + 1);

      if (!b)
        break;
      buf = b;
      cap *= 2;
    }
  close(fd);
  if (buf)
    buf[n] = 0;
  return buf;
}

/* The mounts, in memory of malloc. Returns their number, 0 when there is no memory. */
static int mounts(struct statfs** out) {
  char *list = mount_lines(), *line, *next;
  struct statfs* v = NULL;
  int n = 0, cap = 0;

  for (line = list; line && *line; line = next) {
    char *e = strchr(line, '\n'), *dir, *type, *sp;

    next = e ? e + 1 : line + strlen(line);
    if (e)
      *e = 0;
    if (!(dir = strchr(line, ' ')))
      continue;
    *dir++ = 0;
    if (!(type = strchr(dir, ' ')))
      continue;
    *type++ = 0;
    if ((sp = strchr(type, ' ')))
      *sp = 0;
    unescape(line);
    unescape(dir);
    if (n == cap) {
      struct statfs* w = realloc(v, (cap = cap ? 2 * cap : 32) * sizeof *v);

      if (!w)
        break;
      v = w;
    }
    if (statfs(dir, &v[n]) == 0) {
      strlcpy(v[n].f_fstypename, type, sizeof v[n].f_fstypename);
      strlcpy(v[n].f_mntonname, dir, sizeof v[n].f_mntonname);
      strlcpy(v[n].f_mntfromname, line, sizeof v[n].f_mntfromname);
      n++;
    }
  }
  free(list);
  if (!n) {
    if (!v && !(v = malloc(sizeof *v)))
      return 0;
    if (statfs("/", v) == 0)
      n = 1;
  }
  *out = v;
  return n;
}

/* flags (MNT_WAIT, MNT_NOWAIT) change nothing: the values are always fresh. */
int getmntinfo(struct statfs** out, int flags) {
  struct statfs* v = NULL;
  int n = mounts(&v);

  (void)flags;
  if (!v)
    return 0;
  free(mnt_list);
  mnt_list = v;
  *out = v;
  return n;
}

int getfsstat(struct statfs* buf, int bufsize, int flags) {
  struct statfs* v = NULL;
  int n, room;

  (void)flags;
  if (bufsize < 0) {
    errno = EINVAL;
    return -1;
  }
  n = mounts(&v);
  if (!v)
    return -1;
  if (buf) {
    room = bufsize / (int)sizeof *buf;
    if (n > room)
      n = room;
    memcpy(buf, v, sizeof *buf * (size_t)n);
  }
  free(v);
  return n;
}

int setfsent(void) {
  return 0;
}

void endfsent(void) {
}

struct fstab* getfsent(void) {
  return NULL;
}

struct fstab* getfsspec(const char* spec) {
  (void)spec;
  return NULL;
}

struct fstab* getfsfile(const char* file) {
  (void)file;
  return NULL;
}
