// Directories (opendir, readdir, telldir, seekdir, scandir, nftw, ftw), readv, writev, pread, pwrite, truncate,
// umask, fchdir, utimes, futimes, realpath and mkdtemp. The exit code is the number of the first failed check.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <unistd.h>

#ifndef O_DIRECTORY
#define O_DIRECTORY 0x100000
#endif
extern DIR* fdopendir(int);
extern int scandir(const char*, struct dirent***, int (*)(const struct dirent*), int (*)(const struct dirent**, const struct dirent**));
extern int alphasort(const struct dirent**, const struct dirent**);

static int n;
#define CHECK(c)                                                                   \
  do {                                                                             \
    n++;                                                                           \
    if (!(c)) {                                                                    \
      fprintf(stderr, "check %d failed, line %d, errno %d\n", n, __LINE__, errno); \
      return n;                                                                    \
    }                                                                              \
  } while (0)

static int keep_txt(const struct dirent* e) {
  size_t l = strlen(e->d_name);
  return l > 4 && !strcmp(e->d_name + l - 4, ".txt");
}

static int walked, files, dirs, links, post, maxlevel, stopat;
static char order[512];

static int visit(const char* path, const struct stat* st, int type, struct FTW* f) {
  walked++;
  if (type == FTW_F)
    files++;
  if (type == FTW_D)
    dirs++;
  if (type == FTW_DP)
    post++;
  if (type == FTW_SL)
    links++;
  if (f->level > maxlevel)
    maxlevel = f->level;
  if (strlen(order) < sizeof order - 64) {
    strcat(order, path + f->base);
    strcat(order, type == FTW_DP ? "/;" : ";");
  }
  (void)st;
  return stopat && walked == stopat ? 42 : 0;
}

static int visit1(const char* path, const struct stat* st, int type) {
  (void)path;
  (void)st;
  walked++;
  return type == FTW_NS ? -1 : 0;
}

int main(void) {
  char top[64], p[160], buf[256], cwd[1024], real[1024];
  struct stat st;
  snprintf(top, sizeof top, "/tmp/mrun-fs-dir-%d", (int)getpid());
  CHECK(mkdir(top, 0755) == 0);
  snprintf(p, sizeof p, "%s/a.txt", top);
  int fd = open(p, O_RDWR | O_CREAT, 0644);
  CHECK(fd >= 0);
  snprintf(p, sizeof p, "%s/b.txt", top);
  close(open(p, O_RDWR | O_CREAT, 0644));
  snprintf(p, sizeof p, "%s/c.dat", top);
  close(open(p, O_RDWR | O_CREAT, 0644));
  snprintf(p, sizeof p, "%s/sub", top);
  CHECK(mkdir(p, 0755) == 0);
  snprintf(p, sizeof p, "%s/sub/deep.txt", top);
  close(open(p, O_RDWR | O_CREAT, 0644));
  snprintf(p, sizeof p, "%s/lnk", top);
  CHECK(symlink("a.txt", p) == 0);

  // readdir, telldir and seekdir, rewinddir
  DIR* d = opendir(top);
  CHECK(d != 0 && dirfd(d) >= 0);
  int count = 0, seen_dot = 0, seen_dotdot = 0;
  long pos = -1;
  char third[64] = "";
  struct dirent* e;
  while ((e = readdir(d))) {
    if (count == 2) {
      pos = telldir(d);
    }
    if (count == 3)
      snprintf(third, sizeof third, "%s", e->d_name);
    seen_dot += !strcmp(e->d_name, ".");
    seen_dotdot += !strcmp(e->d_name, "..");
    count++;
  }
  CHECK(count == 7 && seen_dot == 1 && seen_dotdot == 1 && pos >= 0);
  seekdir(d, pos);
  e = readdir(d);
  CHECK(e && !strcmp(e->d_name, third));
  rewinddir(d);
  int again = 0;
  while (readdir(d))
    again++;
  CHECK(again == 7);
  CHECK(closedir(d) == 0);
  CHECK(opendir("/no/such/dir") == 0 && errno == ENOENT);
  snprintf(p, sizeof p, "%s/a.txt", top);
  CHECK(opendir(p) == 0 && errno == ENOTDIR);
  CHECK(fdopendir(fd) == 0 && errno == ENOTDIR);
  int dfd = open(top, O_RDONLY | O_DIRECTORY);
  d = fdopendir(dfd);
  CHECK(d && dirfd(d) == dfd);
  closedir(d);

  // scandir: a filter and a sort
  struct dirent** list = 0;
  int k = scandir(top, &list, keep_txt, alphasort);
  CHECK(k == 2 && !strcmp(list[0]->d_name, "a.txt") && !strcmp(list[1]->d_name, "b.txt"));
  while (k--)
    free(list[k]);
  free(list);
  k = scandir(top, &list, 0, alphasort);
  CHECK(k == 7 && !strcmp(list[0]->d_name, ".") && !strcmp(list[1]->d_name, ".."));
  while (k--)
    free(list[k]);
  free(list);
  CHECK(scandir("/no/such/dir", &list, 0, 0) == -1 && errno == ENOENT);

  // nftw: types, levels, the order with FTW_DEPTH, FTW_PHYS and a callback that stops the walk
  walked = files = dirs = links = post = maxlevel = 0;
  order[0] = 0;
  CHECK(nftw(top, visit, 8, FTW_PHYS) == 0);
  CHECK(walked == 7 && dirs == 2 && files == 4 && links == 1 && post == 0 && maxlevel == 2);
  walked = files = dirs = links = post = maxlevel = 0;
  CHECK(nftw(top, visit, 8, FTW_PHYS | FTW_DEPTH) == 0);
  CHECK(walked == 7 && dirs == 0 && post == 2 && files == 4 && links == 1);
  CHECK(strstr(order, "deep.txt;sub/;") != 0);
  walked = files = dirs = links = post = maxlevel = 0;
  CHECK(nftw(top, visit, 8, 0) == 0 && links == 0 && files == 5); // without FTW_PHYS the link is a file
  walked = 0;
  stopat = 3;
  CHECK(nftw(top, visit, 8, FTW_PHYS) == 42 && walked == 3);
  stopat = 0;
  walked = 0;
  CHECK(ftw(top, visit1, 8) == 0 && walked == 7);
  walked = 0;
  CHECK(nftw("/no/such/dir", visit, 8, 0) == -1 && errno == ENOENT && walked == 0); // Darwin: an error, no callback

  // readv, writev, pread, pwrite, ftruncate, truncate
  struct iovec w[3] = {{"hel", 3}, {"lo ", 3}, {"world", 5}};
  CHECK(writev(fd, w, 3) == 11);
  CHECK(lseek(fd, 0, SEEK_CUR) == 11);
  char r1[4], r2[8];
  struct iovec rv[2] = {{r1, 4}, {r2, 8}};
  CHECK(pread(fd, buf, 11, 0) == 11 && !memcmp(buf, "hello world", 11));
  CHECK(lseek(fd, 0, SEEK_SET) == 0 && readv(fd, rv, 2) == 11);
  CHECK(!memcmp(r1, "hell", 4) && !memcmp(r2, "o world", 7));
  CHECK(lseek(fd, 0, SEEK_CUR) == 11 && readv(fd, rv, 2) == 0);
  CHECK(pwrite(fd, "XY", 2, 3) == 2 && pread(fd, buf, 11, 0) == 11 && !memcmp(buf, "helXYworld", 5));
  CHECK(lseek(fd, 0, SEEK_CUR) == 11); // pread and pwrite leave the offset alone
  CHECK(ftruncate(fd, 4) == 0 && fstat(fd, &st) == 0 && st.st_size == 4);
  snprintf(p, sizeof p, "%s/a.txt", top);
  CHECK(truncate(p, 100) == 0 && stat(p, &st) == 0 && st.st_size == 100);
  CHECK(truncate("/no/such/file", 1) == -1 && errno == ENOENT);
  CHECK(ftruncate(fd, -1) == -1 && errno == EINVAL);
  CHECK(writev(fd, w, -1) == -1 && errno == EINVAL && writev(12345, w, 1) == -1 && errno == EBADF);
  CHECK(pread(12345, buf, 1, 0) == -1 && errno == EBADF);
  close(fd);

  // fchdir, chdir, getcwd, realpath
  CHECK(getcwd(cwd, sizeof cwd) != 0);
  dfd = open(top, O_RDONLY | O_DIRECTORY);
  CHECK(fchdir(dfd) == 0 && getcwd(buf, sizeof buf) && realpath(top, real) && !strcmp(buf, real));
  CHECK(chdir("sub") == 0 && fchdir(dfd) == 0 && stat("a.txt", &st) == 0);
  CHECK(fchdir(12345) == -1 && errno == EBADF);
  CHECK(chdir(cwd) == 0);
  CHECK(fchdir(open(p, O_RDONLY)) == -1 && errno == ENOTDIR);
  close(dfd);
  snprintf(p, sizeof p, "%s/lnk", top);
  CHECK(realpath(p, real) && strlen(real) > 5 && !strcmp(real + strlen(real) - 5, "a.txt"));
  CHECK(realpath("/no/such/file", real) == 0 && errno == ENOENT);
  snprintf(p, sizeof p, "%s/loop1", top);
  CHECK(symlink("loop2", p) == 0);
  snprintf(buf, sizeof buf, "%s/loop2", top);
  CHECK(symlink("loop1", buf) == 0);
  CHECK(realpath(p, real) == 0 && errno == ELOOP && errno == 62);
  CHECK(stat(p, &st) == -1 && errno == ELOOP);
  unlink(p);
  unlink(buf);

  // umask applies to new files and directories
  mode_t old = umask(077);
  CHECK(umask(old) == 077);
  umask(027);
  snprintf(p, sizeof p, "%s/masked", top);
  fd = open(p, O_RDWR | O_CREAT, 0666);
  CHECK(fd >= 0 && fstat(fd, &st) == 0 && (st.st_mode & 0777) == 0640);
  close(fd);
  snprintf(buf, sizeof buf, "%s/maskdir", top);
  CHECK(mkdir(buf, 0777) == 0 && stat(buf, &st) == 0 && (st.st_mode & 0777) == 0750);
  rmdir(buf);
  umask(old);

  // utimes and futimes (microseconds)
  struct timeval tv[2] = {{1000000000, 250000}, {1100000000, 750000}};
  CHECK(utimes(p, tv) == 0 && stat(p, &st) == 0);
  CHECK(st.st_atimespec.tv_sec == 1000000000 && st.st_atimespec.tv_nsec == 250000000 && st.st_mtimespec.tv_nsec == 750000000);
  fd = open(p, O_RDWR);
  tv[0].tv_sec = 1300000000;
  CHECK(futimes(fd, tv) == 0 && fstat(fd, &st) == 0 && st.st_atimespec.tv_sec == 1300000000);
  CHECK(utimes("/no/such/file", tv) == -1 && errno == ENOENT);
  close(fd);

  // mkdtemp
  snprintf(buf, sizeof buf, "%s/tmpXXXXXX", top);
  CHECK(mkdtemp(buf) != 0 && stat(buf, &st) == 0 && S_ISDIR(st.st_mode) && (st.st_mode & 0777) == 0700);
  CHECK(rmdir(buf) == 0);
  strcpy(buf, "/no/such/dir/tmpXXXXXX");
  CHECK(mkdtemp(buf) == 0 && errno == ENOENT);

  // remove the tree with nftw
  walked = 0;
  CHECK(nftw(top, visit, 8, FTW_PHYS | FTW_DEPTH) == 0);
  snprintf(p, sizeof p, "%s/sub/deep.txt", top);
  CHECK(unlink(p) == 0);
  snprintf(p, sizeof p, "%s/sub", top);
  CHECK(rmdir(p) == 0);
  const char* names[] = {"a.txt", "b.txt", "c.dat", "lnk", "masked"};
  for (int i = 0; i < 5; i++) {
    snprintf(p, sizeof p, "%s/%s", top, names[i]);
    CHECK(unlink(p) == 0);
  }
  CHECK(rmdir(top) == 0);
  puts("fs-dir: ok");
  return 0;
}
