// Prints what glob (libc/file/glob.c) returns: the order of the matches, the flags and the errors. The output is compared
// with that of macOS 26 (fs-glob-print.expected).
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void show(const glob_t* g, int rc, int e) {
  printf("rc %d, pathc %d, matchc %d, magic %d", rc, (int)g->gl_pathc, (int)g->gl_matchc, !!(g->gl_flags & GLOB_MAGCHAR));
  if (rc == GLOB_ABORTED || rc == GLOB_NOSPACE)
    printf(", errno %d", e);
  printf(":");
  size_t offs = g->gl_flags & GLOB_DOOFFS ? g->gl_offs : 0;
  /* which matches come before the limit depends on the order of the directory */
  for (size_t i = 0; rc != GLOB_NOSPACE && g->gl_pathv && i < g->gl_pathc; i++)
    printf(" [%s]", g->gl_pathv[offs + i]);
  printf("\n");
}

static int report;
static int on_error(const char* path, int e) {
  printf("  error callback: %s %d\n", path, e);
  return report;
}

static void run(const char* pattern, int flags) {
  glob_t g;
  memset(&g, 0, sizeof g);
  g.gl_offs = 1;
  errno = 0;
  printf("%-22s %#06x: ", pattern, flags);
  fflush(stdout);
  int rc = glob(pattern, flags, on_error, &g);
  show(&g, rc, errno);
  globfree(&g);
}

int main(void) {
  char top[64], cwd[1024];
  snprintf(top, sizeof top, "/tmp/mrun-fs-glob-print-%d", (int)getpid());
  if (mkdir(top, 0755) || !getcwd(cwd, sizeof cwd) || chdir(top))
    return 1;
  const char* dirs[] = {"sub", "Sdir", "locked", "sub/deep"};
  const char* files[] = {"b.c", "a.c", "a.h", "B1.c", "_x", "1.c", "10.c", "2.c", ".hidden.c", "x[1]", "a b", "{q}", "-",
                         "sub/c.c", "sub/d.c", "Sdir/e.c", "sub/deep/f.c", "locked/g.c"};
  for (size_t i = 0; i < sizeof dirs / sizeof *dirs; i++)
    if (mkdir(dirs[i], 0755))
      return 2;
  for (size_t i = 0; i < sizeof files / sizeof *files; i++) {
    int fd = open(files[i], O_CREAT | O_WRONLY, 0644);
    if (fd < 0 || close(fd))
      return 3;
  }
  if (symlink("gone", "dangling") || symlink("sub", "ls") || symlink("loop", "loop"))
    return 4;

  const char* plain[] = {"*", "*.c", "?.c", "??.c", "[a-b].?", "[!a]*.c", "[^a]*.c", "[A-Z]*", "[a-z]*", "[_]*", "[0-9]*",
                         "[z-a]*", "[a-", "[", "x[", "x\\[1]", "x[1]", "[-]", "[]]*", "[[:digit:]]*", "[[:upper:]]*",
                         "[![:alpha:]]*", "a?b", "*/*.c", "*/*/*.c", "s*/", "*/", "ls/*", "dangling", "dang*", "loop",
                         "loop/*", "none/*", "a.c/*", "a.c/", "sub", ".*", "sub//c.c", "./*.h", "", "~", "{q}"};
  for (size_t i = 0; i < sizeof plain / sizeof *plain; i++)
    run(plain[i], 0);

  const char* brace[] = {"{b,a}.{h,c}", "{a,{b,c}}.c", "sub/{d,c}.c", "{sub,Sdir}/*.c", "{*.h,*.c}", "a{}", "{}", "{a",
                         "a}", "a{b", "{x}", "{,a}.c", "{none,a}.c", "{none,nothing}", "a.{c,c}", "\\{q\\}", "{q}",
                         "x{[,]}1]", "{2,10,1}.c"};
  for (size_t i = 0; i < sizeof brace / sizeof *brace; i++)
    run(brace[i], GLOB_BRACE);
  for (size_t i = 0; i < 6; i++)
    run(brace[11 + i], GLOB_BRACE | GLOB_NOCHECK);
  run("{none,nothing}", GLOB_BRACE | GLOB_NOMAGIC);
  run("{b,a}.c", GLOB_BRACE | GLOB_NOSORT | GLOB_NOCHECK);
  run("{a,b}.c", 0);

  int flags[] = {GLOB_MARK, GLOB_NOCHECK, GLOB_NOMAGIC, GLOB_NOESCAPE, GLOB_DOOFFS, GLOB_TILDE, GLOB_LIMIT,
                 GLOB_MARK | GLOB_NOCHECK};
  const char* with[] = {"s*", "nothing*", "nothing", "n\\*", "x\\[1]", "l*", "dangling", "none/plain"};
  setenv("HOME", top, 1);
  for (size_t i = 0; i < sizeof flags / sizeof *flags; i++)
    for (size_t k = 0; k < sizeof with / sizeof *with; k++)
      run(with[k], flags[i]);
  run("~/a.c", 0);
  run("~nosuchuser/x", GLOB_TILDE);
  run("~nosuchuser/x", GLOB_TILDE | GLOB_NOCHECK);

  glob_t g;
  memset(&g, 0, sizeof g);
  g.gl_offs = 2;
  int rc = glob("*.h", GLOB_DOOFFS, NULL, &g);
  rc |= glob("nothing*", GLOB_DOOFFS | GLOB_APPEND, NULL, &g) << 8;
  rc |= glob("[12].c", GLOB_DOOFFS | GLOB_APPEND, NULL, &g) << 16;
  printf("append: ");
  show(&g, rc, 0);
  globfree(&g);
  memset(&g, 0, sizeof g);
  rc = glob("nothing*", GLOB_NOCHECK, NULL, &g);
  rc |= glob("?.h", GLOB_APPEND | GLOB_NOCHECK, NULL, &g) << 8;
  printf("append nocheck: ");
  show(&g, rc, 0);
  globfree(&g);

  // GLOB_LIMIT: gl_matchc is the largest number of matches that the caller allows.
  int limits[] = {0, 2, 3, 100};
  const char* limited[] = {"*.c", "{a,b,1}.c", "nothing*"};
  for (int i = 0; i < 4; i++)
    for (int k = 0; k < 3; k++) {
      memset(&g, 0, sizeof g);
      g.gl_matchc = limits[i];
      errno = 0;
      rc = glob(limited[k], GLOB_LIMIT | GLOB_BRACE, NULL, &g);
      printf("limit %d %s: ", limits[i], limited[k]);
      show(&g, rc, errno);
      globfree(&g);
    }

  if (chmod("locked", 0))
    return 5;
  for (report = 0; report < 2; report++) {
    run("locked/*", 0);
    run("locked/*", GLOB_ERR);
    // Where glob aborts, only one directory can match: the order of the others depends on the file system. Without
    // the loop for the same reason.
    run(report ? "lock*/*.c" : "*[!p]/*.c", 0);
    run("lock*/*.c", GLOB_ERR);
    run("locked/g.c", 0);
    run("locked/g.c", GLOB_ERR);
    run("loop/*", GLOB_ERR);
    run("a.c/*", GLOB_ERR);
    run("none/*", GLOB_ERR);
  }
  chmod("locked", 0755);

  for (size_t i = 0; i < sizeof files / sizeof *files; i++)
    unlink(files[i]);
  unlink("dangling");
  unlink("ls");
  unlink("loop");
  if (rmdir("sub/deep") || rmdir("sub") || rmdir("Sdir") || rmdir("locked") || chdir(cwd) || rmdir(top))
    return 6;
  return 0;
}
