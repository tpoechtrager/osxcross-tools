/* Directories and temporary files. */
//--- chdir.c
// chdir: relative paths follow it, getcwd reports it, errors are those of the host in Darwin numbers.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
int main(void) {
  char old[256], now[256], dir[64], real[256];
  struct stat st;
  if (!getcwd(old, sizeof(old))) return 1;
  snprintf(dir, sizeof(dir), "/tmp/macho-run-chdir-%d", (int)getpid());
  rmdir(dir);
  if (mkdir(dir, 0700) || chdir(dir)) return 2;
  if (!realpath(dir, real)) return 2;   // getcwd resolves links: /tmp is /private/tmp on macOS
  if (!getcwd(now, sizeof(now)) || strcmp(now, real)) return 3;
  int fd = open("relative.txt", O_WRONLY | O_CREAT, 0600);   // lands in dir
  if (fd < 0) return 4;
  close(fd);
  if (chdir("/tmp/macho-run-no-such-dir") != -1 || errno != ENOENT) return 5;
  if (chdir("relative.txt") != -1 || errno != ENOTDIR) return 6;
  if (!getcwd(now, sizeof(now)) || strcmp(now, real)) return 7;   // a failed chdir keeps the directory
  if (stat("relative.txt", &st)) return 8;
  if (unlink("relative.txt") || chdir(old) || rmdir(dir)) return 9;
  if (!getcwd(now, sizeof(now)) || strcmp(now, old)) return 10;
  puts("chdir: ok");
  return 0;
}
//--- mkstemp.c
// rmdir, mkstemp and atof. The test makes a directory in /tmp.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
int main(void) {
  char a[96], b[96], bad[96], dir[64], prefix[96];
  struct stat st;
  snprintf(dir, sizeof(dir), "/tmp/macho-run-mkstemp-%d", (int)getpid());
  rmdir(dir);   // from an earlier run
  if (mkdir(dir, 0700)) return 1;
  snprintf(a, sizeof(a), "%s/fileXXXXXX", dir);
  snprintf(b, sizeof(b), "%s/fileXXXXXX", dir);
  snprintf(prefix, sizeof(prefix), "%s/file", dir);
  int fa = mkstemp(a), fb = mkstemp(b);
  if (fa < 0 || fb < 0 || fa == fb) return 2;
  if (!strcmp(a, b) || strncmp(a, prefix, strlen(prefix)) || strlen(a) != strlen(prefix) + 6 || !strcmp(a + strlen(prefix), "XXXXXX")) return 3;
  if (stat(a, &st) || (st.st_mode & 0777) != 0600 || !S_ISREG(st.st_mode)) return 4;
  if (write(fa, "x", 1) != 1) return 5;   // opened for writing
  close(fa);
  close(fb);
  // Darwin replaces every trailing X, however many there are, and opens a template without one as it is.
  snprintf(bad, sizeof(bad), "%s/fileXXXXX", dir);
  int fx = mkstemp(bad);
  if (fx < 0 || strlen(bad) != strlen(prefix) + 5 || strncmp(bad, prefix, strlen(prefix)) || !strcmp(bad + strlen(prefix), "XXXXX")) return 6;
  close(fx);
  unlink(bad);
  snprintf(bad, sizeof(bad), "%s/aXbXXXXXXXXXX", dir);
  fx = mkstemp(bad);
  if (fx < 0 || strlen(bad) != strlen(dir) + 14 || strncmp(bad + strlen(dir), "/aXb", 4) || !strcmp(bad + strlen(dir) + 4, "XXXXXXXXXX")) return 7;
  close(fx);
  unlink(bad);
  snprintf(bad, sizeof(bad), "%s/noxs", dir);
  fx = mkstemp(bad);
  if (fx < 0 || strcmp(bad + strlen(dir), "/noxs")) return 15;
  close(fx);
  if (mkstemp(bad) != -1 || errno != EEXIST) return 16;
  unlink(bad);
  // a directory that does not exist gives the error of open
  strcpy(bad, "/tmp/macho-run-no-such-dir/fileXXXXXX");
  if (mkstemp(bad) != -1 || errno != ENOENT) return 8;
  // rmdir of a directory that is not empty, then empty
  if (rmdir(dir) != -1 || errno != ENOTEMPTY) return 9;
  if (unlink(a) || unlink(b)) return 10;
  if (rmdir(dir)) return 11;
  if (stat(dir, &st) != -1) return 12;
  if (rmdir(dir) != -1 || errno != ENOENT) return 13;
  if (atof("2.5") != 2.5 || atof("-1e2xyz") != -100.0 || atof("junk") != 0.0 || atof("  .25") != 0.25) return 14;
  puts("mkstemp: ok");
  return 0;
}
