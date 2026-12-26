// stat, lstat, fstat, fstatat, access, faccessat, statfs, fstatfs and statvfs with the structs of the SDK: all
// fields of struct stat, the Darwin encoding of dev_t, and the errors. The exit code is the number of the first
// failed check.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#ifndef AT_FDCWD
#define AT_FDCWD -2
#define AT_SYMLINK_NOFOLLOW 0x20
#endif
#ifndef O_DIRECTORY
#define O_DIRECTORY 0x100000
#endif
extern int fstatat(int, const char*, struct stat*, int);
extern int faccessat(int, const char*, int, int);
extern int utimensat(int, const char*, const struct timespec[2], int);

static int n;
#define CHECK(c)                                                             \
  do {                                                                       \
    n++;                                                                     \
    if (!(c)) {                                                              \
      fprintf(stderr, "check %d failed, line %d, errno %d\n", n, __LINE__, errno); \
      return n;                                                              \
    }                                                                        \
  } while (0)

int main(void) {
  char dir[64], file[96], link[96], dangling[96];
  struct stat st, ls, fs, at;
  struct timespec ts[2] = {{1000000000, 123456789}, {1100000000, 987654321}};
  snprintf(dir, sizeof dir, "/tmp/mrun-fs-stat-%d", (int)getpid());
  snprintf(file, sizeof file, "%s/file", dir);
  snprintf(link, sizeof link, "%s/link", dir);
  snprintf(dangling, sizeof dangling, "%s/dangling", dir);
  CHECK(mkdir(dir, 0755) == 0);
  int fd = open(file, O_RDWR | O_CREAT | O_TRUNC, 0640);
  CHECK(fd >= 0 && write(fd, "hello", 5) == 5);
  CHECK(symlink("file", link) == 0 && symlink("no-such-target", dangling) == 0);

  // every field of a regular file
  CHECK(utimensat(AT_FDCWD, file, ts, 0) == 0);
  CHECK(stat(file, &st) == 0 && fstat(fd, &fs) == 0);
  CHECK(S_ISREG(st.st_mode) && (st.st_mode & 07777) == 0640);
  CHECK(st.st_size == 5 && st.st_nlink == 1 && st.st_blksize > 0 && st.st_blocks >= 0);
  CHECK(st.st_uid != (uid_t)-1 && st.st_gid != (gid_t)-1);
  CHECK(st.st_atimespec.tv_sec == 1000000000 && st.st_atimespec.tv_nsec == 123456789);
  CHECK(st.st_mtimespec.tv_sec == 1100000000 && st.st_mtimespec.tv_nsec == 987654321);
  CHECK(st.st_ctimespec.tv_sec > 1600000000 && st.st_ctimespec.tv_nsec >= 0 && st.st_ctimespec.tv_nsec < 1000000000);
#if __DARWIN_64_BIT_INO_T
  CHECK(st.st_birthtimespec.tv_sec > 0 && st.st_birthtimespec.tv_nsec >= 0 && st.st_birthtimespec.tv_nsec < 1000000000);
#endif
  CHECK(st.st_dev == fs.st_dev && st.st_ino == fs.st_ino && st.st_mode == fs.st_mode && st.st_size == fs.st_size);
  CHECK(st.st_mtimespec.tv_nsec == fs.st_mtimespec.tv_nsec && st.st_ctimespec.tv_nsec == fs.st_ctimespec.tv_nsec);
  CHECK(st.st_ino != 0 && st.st_rdev == 0);

  // symbolic links: lstat sees the link, stat the target
  CHECK(lstat(link, &ls) == 0 && S_ISLNK(ls.st_mode) && ls.st_size == 4);
  CHECK(stat(link, &st) == 0 && S_ISREG(st.st_mode) && st.st_size == 5);
  CHECK(stat(dangling, &st) == -1 && errno == ENOENT);
  CHECK(lstat(dangling, &ls) == 0 && S_ISLNK(ls.st_mode) && ls.st_size == 14);

  // fstatat: the working directory, a directory descriptor, the flag, and the errors
  CHECK(fstatat(AT_FDCWD, link, &at, AT_SYMLINK_NOFOLLOW) == 0 && S_ISLNK(at.st_mode));
  CHECK(fstatat(AT_FDCWD, link, &at, 0) == 0 && S_ISREG(at.st_mode) && at.st_ino == fs.st_ino);
  int dfd = open(dir, O_RDONLY | O_DIRECTORY);
  CHECK(dfd >= 0);
  CHECK(fstatat(dfd, "file", &at, 0) == 0 && at.st_ino == fs.st_ino && at.st_size == 5);
  CHECK(fstatat(dfd, "link", &at, AT_SYMLINK_NOFOLLOW) == 0 && S_ISLNK(at.st_mode));
  CHECK(fstatat(dfd, file, &at, 0) == 0 && at.st_ino == fs.st_ino); // absolute: the descriptor does not matter
  CHECK(fstatat(12345, "file", &at, 0) == -1 && errno == EBADF);
  CHECK(fstatat(fd, "file", &at, 0) == -1 && errno == ENOTDIR);
  CHECK(fstatat(dfd, "file", &at, 0x1234) == -1 && errno == EINVAL);
  CHECK(fstatat(dfd, "no-such-file", &at, 0) == -1 && errno == ENOENT);
  CHECK(fstatat(dfd, "", &at, 0) == -1 && errno == ENOENT);

  // the encoding of dev_t: 8 bits major, 24 bits minor (/dev/null is 1,3 on a Linux host, 3,2 on macOS)
  CHECK(stat("/dev/null", &st) == 0 && S_ISCHR(st.st_mode) && (st.st_rdev == 0x01000003 || st.st_rdev == 0x03000002));
  CHECK(stat("/", &st) == 0 && S_ISDIR(st.st_mode) && st.st_nlink >= 2);

  // errors with Darwin values
  CHECK(stat("/no/such/file", &st) == -1 && errno == ENOENT && errno == 2);
  char deep[96];
  snprintf(deep, sizeof deep, "%s/file/x", dir);
  CHECK(stat(deep, &st) == -1 && errno == ENOTDIR && errno == 20);
  char longname[600];
  memset(longname, 'a', sizeof longname - 1);
  longname[sizeof longname - 1] = 0;
  CHECK(stat(longname, &st) == -1 && errno == ENAMETOOLONG && errno == 63);
  CHECK(fstat(12345, &st) == -1 && errno == EBADF);
  CHECK(fstat(-1, &st) == -1 && errno == EBADF);

  // access and faccessat
  CHECK(access(file, F_OK) == 0 && access(file, R_OK | W_OK) == 0);
  CHECK(access(file, X_OK) == -1 && errno == EACCES && errno == 13);
  CHECK(access("/no/such/file", F_OK) == -1 && errno == ENOENT);
  CHECK(access(file, 8) == 0 && access(file, -1) == -1 && errno == EACCES); // Darwin ignores unknown mode bits
  CHECK(faccessat(dfd, "file", R_OK, 0) == 0 && faccessat(dfd, "nofile", F_OK, 0) == -1 && errno == ENOENT);
  CHECK(faccessat(dfd, "link", F_OK, AT_SYMLINK_NOFOLLOW) == 0);
  CHECK(faccessat(12345, "file", F_OK, 0) == -1 && errno == EBADF);
  CHECK(faccessat(AT_FDCWD, file, F_OK, 0x8000) == -1 && errno == EINVAL);

  // file system information
  struct statfs sf, fsf;
  struct statvfs sv;
  CHECK(statfs(dir, &sf) == 0 && fstatfs(fd, &fsf) == 0);
  CHECK(sf.f_bsize > 0 && sf.f_blocks > 0 && sf.f_bfree <= sf.f_blocks && sf.f_bavail <= sf.f_bfree);
  CHECK(sf.f_mntonname[0] == '/' && sf.f_fstypename[0] != 0 && sf.f_mntfromname[0] != 0);
  CHECK(fsf.f_blocks == sf.f_blocks && !strcmp(fsf.f_mntonname, sf.f_mntonname) && !strcmp(fsf.f_fstypename, sf.f_fstypename));
  struct stat mnt;
  CHECK(stat(sf.f_mntonname, &mnt) == 0 && S_ISDIR(mnt.st_mode) && stat(dir, &st) == 0 && mnt.st_dev == st.st_dev); // the mount point is on the same device
  CHECK(statvfs(dir, &sv) == 0 && sv.f_frsize > 0 && sv.f_bsize > 0 && sv.f_namemax == 255);
  CHECK(sv.f_blocks > 0 && sv.f_bavail <= sv.f_bfree);
  CHECK(fstatvfs(fd, &sv) == 0 && sv.f_frsize > 0);
  CHECK(statfs("/no/such/dir", &sf) == -1 && errno == ENOENT);
  CHECK(fstatfs(12345, &sf) == -1 && errno == EBADF);
  CHECK(statvfs("/no/such/dir", &sv) == -1 && errno == ENOENT);

  close(dfd);
  close(fd);
  CHECK(unlink(link) == 0 && unlink(dangling) == 0 && unlink(file) == 0 && rmdir(dir) == 0);
  puts("fs-stat: ok");
  return 0;
}
