// Prints what fts (libc/file/fts.c) returns: FTS_NOSTAT_TYPE, the order without a comparison function, the errors and the
// invalid arguments. The output is compared with that of macOS 26 (fs-fts-print.expected). The order of the entries
// of one directory depends on the file system, so the program prints them sorted or compares them with readdir's.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fts.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef FTS_COMFOLLOWDIR
#define FTS_COMFOLLOWDIR 0x400
#endif
#ifndef FTS_NOSTAT_TYPE
#define FTS_NOSTAT_TYPE 0x800
#endif

static const char* names[] = {"?", "D", "DC", "DEF", "DNR", "DOT", "DP", "ERR", "F", "INIT", "NS", "NSOK", "SL", "SLNONE", "W"};

static int by_name(const FTSENT** a, const FTSENT** b) {
  return strcmp((*a)->fts_name, (*b)->fts_name);
}

static void entry(const FTSENT* e, int options) {
  printf("  %d %-24s %-6s", e->fts_level, e->fts_path, names[e->fts_info]);
  if (e->fts_info == FTS_DNR || e->fts_info == FTS_ERR || e->fts_info == FTS_NS)
    printf(" errno %d", e->fts_errno);
  if (e->fts_info == FTS_DC)
    printf(" cycle %s", e->fts_cycle->fts_name);
  /* fts_statp is not set with FTS_NOSTAT and FTS_NOSTAT_TYPE */
  if (e->fts_info != FTS_NS && e->fts_info != FTS_NSOK && !(options & (FTS_NOSTAT | FTS_NOSTAT_TYPE)))
    printf(" type %o", e->fts_statp->st_mode & S_IFMT);
  printf("\n");
}

static void walk(const char* label, char* const* roots, int options, int sorted) {
  printf("%s %#x:\n", label, options);
  errno = 0;
  FTS* f = fts_open(roots, options, sorted ? by_name : NULL);
  if (!f) {
    printf("  fts_open: errno %d\n", errno);
    return;
  }
  FTSENT* e;
  int count = 0;
  while ((errno = 0, e = fts_read(f)) && ++count < 100)
    entry(e, options);
  printf("  end: errno %d\n", errno);
  int rc = fts_close(f);
  if (rc)
    printf("  close: %d errno %d\n", rc, errno);
}

// 1 when fts without a comparison function returns the entries of DIR in the order of readdir.
static int readdir_order(const char* dir) {
  char list[20][64];
  int n = 0, at = 0, same = 1;
  DIR* d = opendir(dir);
  struct dirent* de;
  while (d && (de = readdir(d)) && n < 20)
    if (strcmp(de->d_name, ".") && strcmp(de->d_name, ".."))
      snprintf(list[n++], 64, "%s", de->d_name);
  closedir(d);
  char* roots[] = {(char*)dir, NULL};
  FTS* f = fts_open(roots, FTS_PHYSICAL, NULL);
  FTSENT* e;
  while ((e = fts_read(f)))
    if (e->fts_level == 1 && e->fts_info != FTS_DP)
      same &= at < n && !strcmp(e->fts_name, list[at++]);
  fts_close(f);
  return same && at == n;
}

int main(void) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  char top[64], cwd[1024];
  snprintf(top, sizeof top, "/tmp/mrun-fs-fts-print-%d", (int)getpid());
  if (mkdir(top, 0755) || !getcwd(cwd, sizeof cwd) || chdir(top))
    return 1;
  if (mkdir("t", 0755) || mkdir("t/d", 0755) || mkdir("t/d/e", 0755) || mkdir("many", 0755))
    return 2;
  if (close(open("t/d/e/f", O_CREAT | O_WRONLY, 0644)) || symlink("..", "t/d/up") || mkfifo("p", 0644))
    return 3;
  for (int i = 0; i < 9; i++) {
    char p[32];
    snprintf(p, sizeof p, "many/%c%d", "qazwsxedc"[i], i);
    if (close(open(p, O_CREAT | O_WRONLY, 0644)))
      return 4;
  }

  char* t[] = {"t", NULL};
  walk("physical", t, FTS_PHYSICAL, 1);
  walk("logical", t, FTS_LOGICAL, 1);
  walk("nostat", t, FTS_PHYSICAL | FTS_NOSTAT, 1);
  walk("nostat_type", t, FTS_PHYSICAL | FTS_NOSTAT_TYPE, 1);
  walk("nostat_type nostat", t, FTS_PHYSICAL | FTS_NOSTAT | FTS_NOSTAT_TYPE, 1);
  walk("nostat_type logical", t, FTS_LOGICAL | FTS_NOSTAT_TYPE, 1);
  walk("nostat logical", t, FTS_LOGICAL | FTS_NOSTAT, 1);
  walk("seedot nostat_type", t, FTS_PHYSICAL | FTS_SEEDOT | FTS_NOSTAT_TYPE, 1);
  walk("xdev nochdir", t, FTS_PHYSICAL | FTS_XDEV | FTS_NOCHDIR, 1);
  walk("neither", t, 0, 1);
  walk("both", t, FTS_PHYSICAL | FTS_LOGICAL, 1);
  walk("invalid", t, 0x1000 | FTS_PHYSICAL, 1);
  walk("stop option", t, 0x2000 | FTS_PHYSICAL, 1);

  /* directories with one entry: the order within a directory depends on the file system */
  char* roots[] = {"t/d/e/f", "p", "none", "t/d/e", "t/d/e/f", NULL};
  walk("roots in order", roots, FTS_PHYSICAL, 0);
  walk("roots sorted", roots, FTS_PHYSICAL | FTS_NOCHDIR, 1);
  walk("roots nostat_type", roots, FTS_PHYSICAL | FTS_NOSTAT_TYPE, 0);
  char* slash[] = {"t/d/e/", "t/d//e", "./t/d/e", NULL};
  walk("slashes", slash, FTS_PHYSICAL, 0);
  char* empty[] = {"t/d/e", "", NULL};
  walk("empty root", empty, FTS_PHYSICAL, 0);
  /* without roots fts_open of macOS 26 crashes; here it fails with EINVAL (fs-fts) */

  printf("readdir order: %d %d\n", readdir_order("many"), readdir_order("t"));

  // fts_children, fts_set and their errors
  FTS* f = fts_open(t, FTS_PHYSICAL, by_name);
  errno = 0;
  FTSENT* e = fts_children(f, 99);
  printf("children(99): %d errno %d\n", !!e, errno);
  e = fts_read(f);
  errno = 77;
  e = fts_children(f, 0);
  printf("children: %s errno %d\n", e ? e->fts_name : "-", errno);
  e = fts_read(f);
  printf("read: %s\n", e->fts_path);
  int r = fts_set(f, e, FTS_AGAIN);
  e = fts_read(f);
  printf("again: %d %s %s\n", r, e->fts_path, names[e->fts_info]);
  errno = 0;
  r = fts_set(f, e, -1);
  printf("set -1: %d errno %d\n", r, errno);
  errno = 77;
  while ((e = fts_read(f)) && e->fts_info != FTS_F) {
  }
  errno = 77;
  FTSENT* c = fts_children(f, 0);
  printf("children of a file: %d errno %d\n", !!c, errno);
  while (fts_read(f)) {
  }
  errno = 77;
  e = fts_read(f);
  printf("read after the end: %d errno %d\n", !!e, errno);
  fts_close(f);

  // Symbolic links to a file and a directory, a dangling one and a FIFO; with FTS_NOSTAT the logical walk
  // stats only what can be a directory.
  if (mkdir("ln", 0755) || mkdir("ln/dir", 0755) || close(open("ln/dir/x", O_CREAT | O_WRONLY, 0644)))
    return 6;
  if (symlink("dir/x", "ln/sfile") || symlink("dir", "ln/sdir") || symlink("gone", "ln/sgone") || mkfifo("ln/fifo", 0644))
    return 7;
  char* ln[] = {"ln", NULL};
  int ln_options[] = {FTS_PHYSICAL, FTS_LOGICAL, FTS_PHYSICAL | FTS_NOSTAT, FTS_LOGICAL | FTS_NOSTAT,
                      FTS_PHYSICAL | FTS_NOSTAT_TYPE, FTS_LOGICAL | FTS_NOSTAT_TYPE};
  for (int i = 0; i < 6; i++)
    walk("links", ln, ln_options[i], 1);
  unlink("ln/sfile");
  unlink("ln/sdir");
  unlink("ln/sgone");
  unlink("ln/fifo");
  unlink("ln/dir/x");
  rmdir("ln/dir");
  rmdir("ln");

  if (geteuid() != 0) {
    char* d[] = {"t/d", NULL};
    int modes[] = {0600, 0400, 0200, 0100, 0};
    for (int m = 0; m < 5; m++) {
      chmod("t/d", modes[m]);
      printf("mode %o\n", modes[m]);
      walk("dir", d, FTS_PHYSICAL, 1);
      walk("dir nochdir", d, FTS_PHYSICAL | FTS_NOCHDIR, 1);
      walk("dir logical", d, FTS_LOGICAL, 1);
      walk("dir nostat", d, FTS_PHYSICAL | FTS_NOSTAT, 1);
      FTS* f = fts_open(d, FTS_PHYSICAL, by_name);
      FTSENT* e = fts_read(f);
      errno = 0;
      FTSENT* c = fts_children(f, 0);
      printf("  children %d errno %d\n", !!c, errno);
      e = fts_read(f);
      printf("  then %s %s errno %d\n", e ? e->fts_path : "-", e ? names[e->fts_info] : "-", e ? e->fts_errno : 0);
      fts_close(f);
      chmod("t/d", 0755);
    }
    chmod("t/d", 0);
    walk("unreadable", t, FTS_PHYSICAL, 1);
    chmod("t/d", 0600);
    walk("not searchable", t, FTS_PHYSICAL, 1);
    walk("not searchable nostat_type", t, FTS_PHYSICAL | FTS_NOSTAT_TYPE, 1);
    chmod("t/d", 0755);
  }

  for (int i = 0; i < 9; i++) {
    char p[32];
    snprintf(p, sizeof p, "many/%c%d", "qazwsxedc"[i], i);
    unlink(p);
  }
  if (unlink("p") || unlink("t/d/up") || unlink("t/d/e/f") || rmdir("t/d/e") || rmdir("t/d") || rmdir("t") ||
      rmdir("many") || chdir(cwd) || rmdir(top))
    return 5;
  return 0;
}
