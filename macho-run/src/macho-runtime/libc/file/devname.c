/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* devname and devname_r of <stdlib.h>: the name in /dev of a character or block device. As macOS 26 does, they
   return NULL for a device without an entry there and for a name that does not fit. */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/param.h>
#include <sys/stat.h>
#include <sys/types.h>

char* devname_r(dev_t dev, mode_t type, char* buf, int len) {
  if (dev == NODEV || ((type & S_IFMT) != S_IFBLK && (type & S_IFMT) != S_IFCHR))
    return NULL;

  DIR* dir = opendir("/dev");
  char* found = NULL;
  struct dirent* e;

  while (dir && !found && (e = readdir(dir))) {
    char path[5 + sizeof e->d_name];
    struct stat st;

    snprintf(path, sizeof path, "/dev/%s", e->d_name);

    if (!lstat(path, &st) && (st.st_mode & S_IFMT) == (type & S_IFMT) && st.st_rdev == dev &&
        (int)strlen(e->d_name) < len)
      found = strcpy(buf, e->d_name);
  }

  if (dir)
    closedir(dir);
  return found;
}

char* devname(dev_t dev, mode_t type) {
  static char buf[256];
  return devname_r(dev, type, buf, sizeof buf);
}
