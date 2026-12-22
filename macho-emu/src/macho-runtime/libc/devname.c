/* devname and devname_r of <stdlib.h>: the name in /dev of a device, else "#C:major:minor" (or "#B:"). */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/param.h>
#include <sys/stat.h>
#include <sys/types.h>

char* devname_r(dev_t dev, mode_t type, char* buf, int len) {
  int block = (type & S_IFMT) == S_IFBLK;

  if (dev == NODEV || (!block && (type & S_IFMT) != S_IFCHR)) {
    snprintf(buf, len, "#%c:??", block ? 'B' : 'C');
    return buf;
  }

  DIR* dir = opendir("/dev");

  if (dir) {
    struct dirent* e;

    while ((e = readdir(dir))) {
      char path[5 + sizeof e->d_name];
      struct stat st;

      snprintf(path, sizeof path, "/dev/%s", e->d_name);

      if (!lstat(path, &st) && (st.st_mode & S_IFMT) == (type & S_IFMT) && st.st_rdev == dev) {
        strlcpy(buf, e->d_name, len);
        closedir(dir);
        return buf;
      }
    }

    closedir(dir);
  }

  snprintf(buf, len, "#%c:%d:%d", block ? 'B' : 'C', (int)major(dev), (int)minor(dev));
  return buf;
}

char* devname(dev_t dev, mode_t type) {
  static char buf[256];
  return devname_r(dev, type, buf, sizeof buf);
}
