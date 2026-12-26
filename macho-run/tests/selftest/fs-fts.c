// fts (libc/file/fts.c): pre- and postorder, sorting with a function and a block, fts_set, fts_children, the options.
// The exit code is the number of the first failed check.
#include <errno.h>
#include <fcntl.h>
#include <fts.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int n;
#define CHECK(c)                                                                   \
  do {                                                                             \
    n++;                                                                           \
    if (!(c)) {                                                                    \
      fprintf(stderr, "check %d failed, line %d, errno %d: %s\n", n, __LINE__, errno, got); \
      return n;                                                                    \
    }                                                                              \
  } while (0)

static char got[2048];

static int by_name(const FTSENT** a, const FTSENT** b) {
  return strcmp((*a)->fts_name, (*b)->fts_name);
}

// "name:info " for every entry that fts_read returns.
static const char* walk(FTS* f, const char* skip, const char* follow) {
  static const char* info[] = {"?", "D", "DC", "DEF", "DNR", "DOT", "DP", "ERR", "F", "INIT", "NS", "NSOK", "SL", "SLNONE", "W"};
  FTSENT* e;
  size_t at = 0;

  got[0] = 0;
  if (!f)
    return "no stream";
  while ((e = fts_read(f))) {
    at += snprintf(got + at, sizeof got - at, "%s:%s ", e->fts_name, info[e->fts_info]);
    if (skip && e->fts_info == FTS_D && !strcmp(e->fts_name, skip))
      fts_set(f, e, FTS_SKIP);
    if (follow && e->fts_info == FTS_SL && !strcmp(e->fts_name, follow) && !e->fts_number) {
      e->fts_number = 1;
      fts_set(f, e, FTS_FOLLOW);
    }
  }
  if (errno)
    snprintf(got + at, sizeof got - at, "errno %d", errno);
  fts_close(f);
  return got;
}

int main(void) {
  char top[64], p[160], cwd[1024], now[1024];
  struct stat st;

  snprintf(top, sizeof top, "/tmp/mrun-fs-fts-%d", (int)getpid());
  CHECK(mkdir(top, 0755) == 0 && getcwd(cwd, sizeof cwd) && chdir(top) == 0);
  CHECK(mkdir("t", 0755) == 0 && mkdir("t/d", 0755) == 0 && mkdir("t/d/e", 0755) == 0);
  CHECK(close(open("t/b", O_CREAT | O_WRONLY, 0644)) == 0 && close(open("t/d/e/f", O_CREAT | O_WRONLY, 0644)) == 0);
  CHECK(symlink("d", "t/l") == 0 && symlink("gone", "t/m") == 0 && symlink("t", "tl") == 0);

  char* roots[] = {"t", NULL};
  const char* all = "t:D b:F d:D e:D f:F e:DP d:DP l:SL m:SL t:DP ";
  CHECK(!strcmp(walk(fts_open(roots, FTS_PHYSICAL, by_name), NULL, NULL), all));
  CHECK(getcwd(now, sizeof now) && strlen(now) >= strlen(top) && !strcmp(now + strlen(now) - strlen(top) + 4, top + 4));
  CHECK(!strcmp(walk(fts_open(roots, FTS_PHYSICAL | FTS_NOCHDIR, by_name), NULL, NULL), all));
  CHECK(!strcmp(walk(fts_open_b(roots, FTS_PHYSICAL, ^int(const FTSENT** a, const FTSENT** b) { return by_name(b, a); }), NULL, NULL),
                "t:D m:SL l:SL d:D e:D f:F e:DP d:DP b:F t:DP "));
  CHECK(!strcmp(walk(fts_open(roots, FTS_PHYSICAL, by_name), "d", NULL), "t:D b:F d:D d:DP l:SL m:SL t:DP "));
  CHECK(!strcmp(walk(fts_open(roots, FTS_PHYSICAL, by_name), "d", "l"),
                "t:D b:F d:D d:DP l:SL l:D e:D f:F e:DP l:DP m:SL t:DP "));
  CHECK(!strcmp(walk(fts_open(roots, FTS_LOGICAL, by_name), "d", NULL),
                "t:D b:F d:D d:DP l:D e:D f:F e:DP l:DP m:SLNONE t:DP "));
  CHECK(!strcmp(walk(fts_open(roots, FTS_PHYSICAL | FTS_NOSTAT, by_name), NULL, NULL),
                "t:D b:NSOK d:D e:D f:NSOK e:DP d:DP l:NSOK m:NSOK t:DP "));
  CHECK(!strcmp(walk(fts_open(roots, FTS_PHYSICAL | 0x800 /* FTS_NOSTAT_TYPE */, by_name), NULL, NULL), all));
  char* link_root[] = {"tl", NULL};
  CHECK(!strcmp(walk(fts_open(link_root, FTS_PHYSICAL, by_name), "d", NULL), "tl:SL "));
  CHECK(!strcmp(walk(fts_open(link_root, FTS_PHYSICAL | FTS_COMFOLLOW, by_name), "d", NULL),
                "tl:D b:F d:D d:DP l:SL m:SL tl:DP "));
  CHECK(!strcmp(walk(fts_open(link_root, FTS_PHYSICAL | 0x400 /* FTS_COMFOLLOWDIR */, by_name), "d", NULL),
                "tl:D b:F d:D d:DP l:SL m:SL tl:DP "));
  char* two[] = {"t/d/e", "t/b", "none", NULL};
  CHECK(!strcmp(walk(fts_open(two, FTS_PHYSICAL, NULL), NULL, NULL), "e:D f:F e:DP b:F none:NS "));
  CHECK(!strcmp(walk(fts_open(roots, FTS_PHYSICAL | FTS_SEEDOT, by_name), "d", NULL),
                "t:D .:DOT ..:DOT b:F d:D d:DP l:SL m:SL t:DP "));

  // fts_children before and in a directory, names only; fts_path, fts_accpath, fts_statp
  FTS* f = fts_open(roots, FTS_PHYSICAL, by_name);
  CHECK(f);
  FTSENT* e = fts_children(f, 0);
  CHECK(e && !strcmp(e->fts_name, "t") && !e->fts_link);
  e = fts_read(f);
  CHECK(e && e->fts_level == 0 && !strcmp(e->fts_path, "t") && S_ISDIR(e->fts_statp->st_mode));
  e = fts_children(f, FTS_NAMEONLY);
  CHECK(e && !strcmp(e->fts_name, "b") && e->fts_namelen == 1);
  e = fts_read(f);
  CHECK(e && e->fts_level == 1 && !strcmp(e->fts_path, "t/b") && stat(e->fts_accpath, &st) == 0 && st.st_ino == e->fts_statp->st_ino);
  CHECK(fts_set(f, e, 99) != 0 && errno == EINVAL);
  CHECK(fts_close(f) == 0 && getcwd(now, sizeof now) && !strcmp(now + strlen(now) - strlen(top) + 4, top + 4));

  // An unreadable directory
  if (geteuid() != 0) {
    CHECK(chmod("t/d", 0) == 0);
    CHECK(!strcmp(walk(fts_open(roots, FTS_PHYSICAL, by_name), NULL, NULL), "t:D b:F d:D d:DNR l:SL m:SL t:DP "));
    CHECK(chmod("t/d", 0755) == 0);
  }

  CHECK(fts_open(roots, 0x10000, NULL) == NULL && errno == EINVAL);
  char* none[] = {NULL};
  CHECK(fts_open(none, FTS_PHYSICAL, NULL) == NULL && errno == EINVAL);

  // A tree deeper than PATH_MAX is walked with fts' chdir.
  char name[101];
  memset(name, 'n', 100);
  name[100] = 0;
  CHECK(chdir("t/d/e") == 0);
  for (int i = 0; i < 14; i++)
    CHECK(mkdir(name, 0755) == 0 && chdir(name) == 0);
  CHECK(chdir(top) == 0);
  f = fts_open(roots, FTS_PHYSICAL, by_name);
  int deep = 0;
  while ((e = fts_read(f))) {
    CHECK(e->fts_info != FTS_ERR && e->fts_info != FTS_NS && e->fts_info != FTS_DNR);
    deep = e->fts_level > deep ? e->fts_level : deep;
  }
  CHECK(errno == 0 && deep == 16 && fts_close(f) == 0);
  CHECK(chdir("t/d/e") == 0);
  for (int i = 0; i < 14; i++)
    CHECK(chdir(name) == 0);
  for (int i = 0; i < 14; i++)
    CHECK(chdir("..") == 0 && rmdir(name) == 0);
  CHECK(chdir(top) == 0);
  CHECK(unlink("t/d/e/f") == 0 && rmdir("t/d/e") == 0 && rmdir("t/d") == 0 && unlink("t/b") == 0);
  CHECK(unlink("t/l") == 0 && unlink("t/m") == 0 && rmdir("t") == 0 && unlink("tl") == 0);
  CHECK(chdir(cwd) == 0 && rmdir(top) == 0);
  (void)p;
  return 0;
}
