// glob, glob_b and globfree (libc/file/glob.c): flags, brace and tilde expansion, error callback and alternate
// directory functions. The exit code is the number of the first failed check.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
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
      fprintf(stderr, "check %d failed, line %d, errno %d\n", n, __LINE__, errno); \
      return n;                                                                    \
    }                                                                              \
  } while (0)

// The matches below the directory TOP, joined with a space.
static const char* joined(const glob_t* g, const char* top) {
  static char buf[1024];
  size_t skip = strlen(top) + 1, at = 0;

  buf[0] = 0;
  for (size_t i = 0; i < g->gl_pathc; i++) {
    const char* p = g->gl_pathv[(g->gl_flags & GLOB_DOOFFS ? g->gl_offs : 0) + i];
    at += snprintf(buf + at, sizeof buf - at, "%s%s", i ? " " : "", strncmp(p, top, skip - 1) ? p : p + skip);
  }
  return buf;
}

static int errors;
static int on_error(const char* path, int e) {
  errors += e == EACCES && strstr(path, "locked") != NULL;
  return 0;
}

static int opened, closed;
static void* my_opendir(const char* p) { opened++; return opendir(p); }
static void my_closedir(void* d) { closed++; closedir(d); }
static struct dirent* my_readdir(void* d) { return readdir(d); }

int main(void) {
  char top[64], p[200], cwd[1024];
  glob_t g;

  snprintf(top, sizeof top, "/tmp/mrun-fs-glob-%d", (int)getpid());
  CHECK(mkdir(top, 0755) == 0 && getcwd(cwd, sizeof cwd) && chdir(top) == 0);
  const char* files[] = {"b.c", "a.c", "a.h", ".hidden.c", "x[1]", "sub/c.c"};
  CHECK(mkdir("sub", 0755) == 0 && mkdir("locked", 0755) == 0);
  for (int i = 0; i < 6; i++) {
    int fd = open(files[i], O_CREAT | O_WRONLY, 0644);
    CHECK(fd >= 0 && close(fd) == 0);
  }

  CHECK(glob("*.c", 0, NULL, &g) == 0 && g.gl_pathc == 2 && g.gl_matchc == 2 && (g.gl_flags & GLOB_MAGCHAR));
  CHECK(!strcmp(joined(&g, top), "a.c b.c") && g.gl_pathv[2] == NULL);
  CHECK(glob("*/*.c", GLOB_APPEND, NULL, &g) == 0 && !strcmp(joined(&g, top), "a.c b.c sub/c.c"));
  globfree(&g);
  CHECK(glob(".*.c", 0, NULL, &g) == 0 && !strcmp(joined(&g, top), ".hidden.c"));
  globfree(&g);
  CHECK(glob("[!b].?", 0, NULL, &g) == 0 && !strcmp(joined(&g, top), "a.c a.h"));
  globfree(&g);
  CHECK(glob("x\\[1]", 0, NULL, &g) == 0 && !strcmp(joined(&g, top), "x[1]"));
  globfree(&g);
  CHECK(glob("x\\[1]", GLOB_NOESCAPE, NULL, &g) == GLOB_NOMATCH);
  globfree(&g);
  CHECK(glob("nothing*", 0, NULL, &g) == GLOB_NOMATCH && g.gl_pathc == 0);
  globfree(&g);
  CHECK(glob("nothing*", GLOB_NOCHECK, NULL, &g) == 0 && !strcmp(joined(&g, top), "nothing*") && g.gl_matchc == 0);
  globfree(&g);
  CHECK(glob("plain", GLOB_NOMAGIC, NULL, &g) == 0 && !strcmp(joined(&g, top), "plain"));
  globfree(&g);
  CHECK(glob("su*", GLOB_MARK, NULL, &g) == 0 && !strcmp(joined(&g, top), "sub/"));
  globfree(&g);
  CHECK(glob("{b,a}.{h,c}", GLOB_BRACE, NULL, &g) == 0 && !strcmp(joined(&g, top), "a.c a.h b.c"));
  globfree(&g);
  g.gl_offs = 2;
  CHECK(glob("*.h", GLOB_DOOFFS, NULL, &g) == 0 && !g.gl_pathv[0] && !g.gl_pathv[1] && !strcmp(g.gl_pathv[2], "a.h"));
  globfree(&g);
  setenv("HOME", top, 1);
  CHECK(glob("~/a.*", GLOB_TILDE, NULL, &g) == 0 && !strcmp(joined(&g, top), "a.c a.h"));
  globfree(&g);
  snprintf(p, sizeof p, "%s/sub/*", top);
  CHECK(glob(p, 0, NULL, &g) == 0 && !strcmp(joined(&g, top), "sub/c.c"));
  globfree(&g);

  // A directory that cannot be read: the callbacks, GLOB_ERR.
  if (geteuid() != 0) {
    CHECK(chmod("locked", 0) == 0);
    CHECK(glob("locked/*", 0, on_error, &g) == GLOB_NOMATCH && errors == 1);
    globfree(&g);
    CHECK(glob("locked/*", GLOB_ERR, NULL, &g) == GLOB_ABORTED);
    globfree(&g);
    __block int called = 0;
    CHECK(glob_b("locked/*", 0, ^int(const char* path, int e) { called++; return 1; }, &g) == GLOB_ABORTED && called == 1);
    globfree(&g);
    CHECK(chmod("locked", 0755) == 0);
  }

  memset(&g, 0, sizeof g);
  g.gl_opendir = my_opendir;
  g.gl_closedir = my_closedir;
  g.gl_readdir = my_readdir;
  g.gl_lstat = lstat;
  g.gl_stat = stat;
  CHECK(glob("*.c", GLOB_ALTDIRFUNC, NULL, &g) == 0 && g.gl_pathc == 2 && opened == 1 && closed == 1);
  globfree(&g);

  for (int i = 0; i < 6; i++)
    CHECK(unlink(files[i]) == 0);
  CHECK(rmdir("sub") == 0 && rmdir("locked") == 0 && chdir(cwd) == 0 && rmdir(top) == 0);
  return 0;
}
