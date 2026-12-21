/* getfsstat and getmntinfo: the mounted file systems of the host, from /proc/mounts and statfs of each mount point. A host
   without /proc/mounts reports the file system of "/" only. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <unistd.h>

/* The mounts, with the octal escapes (\040 for a space) of /proc/mounts decoded. Returns the number of entries. */
static int mounts(struct statfs* out, int max) {
  FILE* f = fopen("/proc/mounts", "r");
  char line[2048];
  int n = 0;

  if (!f) {
    if (max > 0 && statfs("/", &out[0]) == 0)
      return 1;
    return 0;
  }

  while (fgets(line, sizeof line, f) && n < max) {
    char dev[1024], dir[1024], type[64];
    struct statfs s;

    if (sscanf(line, "%1023s %1023s %63s", dev, dir, type) != 3)
      continue;

    for (char* p = dir; *p; p++)
      if (p[0] == '\\' && p[1] >= '0' && p[1] <= '3' && p[2] >= '0' && p[2] <= '7' && p[3] >= '0' && p[3] <= '7') {
        *p = (char)((p[1] - '0') * 64 + (p[2] - '0') * 8 + (p[3] - '0'));
        memmove(p + 1, p + 4, strlen(p + 4) + 1);
      }

    if (statfs(dir, &s) < 0)
      continue;

    strlcpy(s.f_fstypename, type, sizeof s.f_fstypename);
    strlcpy(s.f_mntonname, dir, sizeof s.f_mntonname);
    strlcpy(s.f_mntfromname, dev, sizeof s.f_mntfromname);
    out[n++] = s;
  }

  fclose(f);
  return n;
}

#define MAX_MOUNTS 256

int getfsstat(struct statfs* buf, int bufsize, int flags) {
  struct statfs* all;
  int n, room;

  (void)flags;

  if (bufsize < 0) {
    errno = EINVAL;
    return -1;
  }

  all = malloc(sizeof *all * MAX_MOUNTS);

  if (!all)
    return -1;

  n = mounts(all, MAX_MOUNTS);

  if (!buf) {
    free(all);
    return n;
  }

  room = bufsize / (int)sizeof *buf;

  if (n > room)
    n = room;
  memcpy(buf, all, sizeof *buf * (size_t)n);
  free(all);
  return n;
}

int getmntinfo(struct statfs** mntbufp, int flags) {
  static struct statfs* cache;
  int n;

  (void)flags;
  free(cache);
  cache = malloc(sizeof *cache * MAX_MOUNTS);

  if (!cache)
    return 0;

  n = mounts(cache, MAX_MOUNTS);
  *mntbufp = cache;
  return n;
}
