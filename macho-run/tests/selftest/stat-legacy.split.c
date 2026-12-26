//--- stat-legacy.c
// macOS x86_64 only, built with -D_DARWIN_NO_64_BIT_INODE: stat, lstat, fstat, statfs, fstatfs and getmntinfo with
// the structs of 32-bit inode numbers (the plain names, which AddressSanitizer also calls) against the calls with
// $INODE64, and the plain realpath. The expected output, stat-legacy.expected, is from macOS 26.
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>

int stat64_(const char*, struct stat64*) __asm("_stat$INODE64");
int statfs64_(const char*, struct statfs64*) __asm("_statfs$INODE64");
int getmntinfo64_(struct statfs64**, int) __asm("_getmntinfo$INODE64");
char* realpath_plain(const char*, char*) __asm("_realpath");

static int same(const struct stat* s, const struct stat64* a) {
  return s->st_dev == a->st_dev && s->st_ino == (ino_t)a->st_ino && s->st_mode == a->st_mode &&
         s->st_nlink == a->st_nlink && s->st_uid == a->st_uid && s->st_size == a->st_size &&
         s->st_mtimespec.tv_sec == a->st_mtimespec.tv_sec && s->st_mtimespec.tv_nsec == a->st_mtimespec.tv_nsec &&
         s->st_blocks == a->st_blocks && s->st_blksize == a->st_blksize;
}

int main(void) {
  struct stat s;
  struct stat64 a;
  struct statfs f;
  struct statfs64 g;
  char buf[PATH_MAX];

  printf("sizes: stat %zu statfs %zu\n", sizeof s, sizeof f);
  int fd = open("/", O_RDONLY);
  printf("stat %d same %d\n", stat("/", &s), stat64_("/", &a) == 0 && same(&s, &a));
  printf("lstat %d same %d\n", lstat("/", &s), same(&s, &a));
  printf("fstat %d same %d\n", fstat(fd, &s), same(&s, &a));
  printf("stat missing %d\n", stat("/no/such/file", &s));
  int r = statfs("/", &f);
  statfs64_("/", &g);
  printf("statfs %d: bsize %d blocks %d type %d name %d on %s otype %d oflags %d\n", r, (uint32_t)f.f_bsize == g.f_bsize,
         (uint64_t)f.f_blocks == g.f_blocks, (uint16_t)f.f_type == (uint16_t)g.f_type, !strcmp(f.f_fstypename, g.f_fstypename),
         f.f_mntonname, f.f_otype, f.f_oflags);
  r = fstatfs(fd, &f);
  printf("fstatfs %d: on %s\n", r, f.f_mntonname);
  struct statfs* m;
  struct statfs64* m64;
  int n = getmntinfo(&m, MNT_NOWAIT), n64 = getmntinfo64_(&m64, MNT_NOWAIT);
  int root = 0;

  for (int i = 0; i < n; i++)
    root |= !strcmp(m[i].f_mntonname, "/");
  printf("getmntinfo: some %d, as many as with $INODE64 %d, / among them %d\n", n > 0, n == n64, root);
  printf("realpath %s\n", realpath_plain("/usr/../usr/bin", buf));
  char* p = realpath_plain("/usr/bin/..", NULL);
  printf("realpath NULL %s\n", p);
  free(p);
  close(fd);
  return 0;
}
//--- stat-legacy.expected
sizes: stat 120 statfs 336
stat 0 same 1
lstat 0 same 1
fstat 0 same 1
stat missing -1
statfs 0: bsize 1 blocks 1 type 1 name 1 on / otype 0 oflags 0
fstatfs 0: on /
getmntinfo: some 1, as many as with $INODE64 1, / among them 1
realpath /usr/bin
realpath NULL /usr
