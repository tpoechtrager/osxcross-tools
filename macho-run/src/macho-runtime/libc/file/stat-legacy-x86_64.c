/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* macOS x86_64: the calls with the struct stat and struct statfs of 32-bit inode numbers, which the plain names
   (without $INODE64) have there. Programs built with _DARWIN_NO_64_BIT_INODE and AddressSanitizer call them. They
   convert the result of the calls with $INODE64. Built with -D_DARWIN_NO_64_BIT_INODE, so that the headers declare
   the old structs and the plain names. stat64 and the others are second names of the calls with $INODE64; Go programs
   import them. */
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>

int stat64_(const char*, struct stat64*) __asm("_stat$INODE64");
int lstat64_(const char*, struct stat64*) __asm("_lstat$INODE64");
int fstat64_(int, struct stat64*) __asm("_fstat$INODE64");
int statfs64_(const char*, struct statfs64*) __asm("_statfs$INODE64");
int fstatfs64_(int, struct statfs64*) __asm("_fstatfs$INODE64");
int getmntinfo64_(struct statfs64**, int) __asm("_getmntinfo$INODE64");

static int from64(int r, const struct stat64* a, struct stat* s) {
  if (r)
    return r;
  memset(s, 0, sizeof *s);
  s->st_dev = a->st_dev;
  s->st_ino = (ino_t)a->st_ino;
  s->st_mode = a->st_mode;
  s->st_nlink = a->st_nlink;
  s->st_uid = a->st_uid;
  s->st_gid = a->st_gid;
  s->st_rdev = a->st_rdev;
  s->st_atimespec = a->st_atimespec;
  s->st_mtimespec = a->st_mtimespec;
  s->st_ctimespec = a->st_ctimespec;
  s->st_size = a->st_size;
  s->st_blocks = a->st_blocks;
  s->st_blksize = a->st_blksize;
  s->st_flags = a->st_flags;
  s->st_gen = a->st_gen;
  return 0;
}

int stat(const char* path, struct stat* s) {
  struct stat64 a;

  return from64(stat64_(path, &a), &a, s);
}

int lstat(const char* path, struct stat* s) {
  struct stat64 a;

  return from64(lstat64_(path, &a), &a, s);
}

int fstat(int fd, struct stat* s) {
  struct stat64 a;

  return from64(fstat64_(fd, &a), &a, s);
}

/* The old struct has longs for the counts and shorter names (MNAMELEN 90). */
static void fs_from64(const struct statfs64* a, struct statfs* s) {
  memset(s, 0, sizeof *s);
  s->f_bsize = a->f_bsize;
  s->f_iosize = a->f_iosize;
  s->f_blocks = (long)a->f_blocks;
  s->f_bfree = (long)a->f_bfree;
  s->f_bavail = (long)a->f_bavail;
  s->f_files = (long)a->f_files;
  s->f_ffree = (long)a->f_ffree;
  s->f_fsid = a->f_fsid;
  s->f_owner = a->f_owner;
  s->f_type = (short)a->f_type; /* f_otype and f_oflags stay 0, as on macOS 26 */
  s->f_flags = a->f_flags;
  strlcpy(s->f_fstypename, a->f_fstypename, sizeof s->f_fstypename);
  strlcpy(s->f_mntonname, a->f_mntonname, sizeof s->f_mntonname);
  strlcpy(s->f_mntfromname, a->f_mntfromname, sizeof s->f_mntfromname);
}

int statfs(const char* path, struct statfs* s) {
  struct statfs64 a;

  if (statfs64_(path, &a))
    return -1;
  fs_from64(&a, s);
  return 0;
}

int fstatfs(int fd, struct statfs* s) {
  struct statfs64 a;

  if (fstatfs64_(fd, &a))
    return -1;
  fs_from64(&a, s);
  return 0;
}

int getmntinfo(struct statfs** out, int flags) {
  static struct statfs* list;
  struct statfs64* a;
  int n = getmntinfo64_(&a, flags), i;
  struct statfs* v;

  if (n <= 0 || !(v = realloc(list, (size_t)n * sizeof *v)))
    return 0;
  for (i = 0; i < n; i++)
    fs_from64(&a[i], &v[i]);
  list = v;
  *out = v;
  return n;
}

int stat64(const char* path, struct stat64* s) {
  return stat64_(path, s);
}

int lstat64(const char* path, struct stat64* s) {
  return lstat64_(path, s);
}

int fstat64(int fd, struct stat64* s) {
  return fstat64_(fd, s);
}

int fstatat64_(int, const char*, struct stat64*, int) __asm("_fstatat$INODE64");
int fstatat64(int fd, const char* path, struct stat64* s, int flags) {
  return fstatat64_(fd, path, s, flags);
}

int statfs64(const char* path, struct statfs64* s) {
  return statfs64_(path, s);
}

int fstatfs64(int fd, struct statfs64* s) {
  return fstatfs64_(fd, s);
}

/* select without the suffix $1050, which the headers add for macOS 10.5 and later. */
int select1050(int, void*, void*, void*, void*) __asm("_select$1050");
int select_plain(int n, void* r, void* w, void* e, void* tv) __asm("_select");
int select_plain(int n, void* r, void* w, void* e, void* tv) {
  return select1050(n, r, w, e, tv);
}
