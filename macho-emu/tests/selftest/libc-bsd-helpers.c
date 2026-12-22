/* setmode, getmode, strtofflags, fflagstostr, getbsize, devname, devname_r, getwd, sranddev, user_from_uid and
   group_from_gid. The exit code is the line of the first failed check. */
#include <grp.h>
#include <limits.h>
#include <pwd.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#define CHECK(c)           \
  do {                     \
    if (!(c))              \
      exit(__LINE__ % 100 + 1); \
  } while (0)

static int mode_of(const char* spec, mode_t old) {
  void* set = setmode(spec);

  if (!set)
    return -1;
  int m = getmode(set, old);
  free(set);
  return m;
}

int main(void) {
  umask(022);
  CHECK(mode_of("755", 0100600) == 0100755);
  CHECK(mode_of("u+x,go-r", 0100644) == 0100700);
  CHECK(mode_of("u=rwx,go+rX-w", 0100644) == 0100744);
  CHECK(mode_of("go+rX", 040700) == 040755);
  CHECK(mode_of("+w", 0100444) == 0100644);
  CHECK(mode_of("g=u", 0100700) == 0100770);
  CHECK(mode_of("u+q", 0) == -1);

  unsigned long set, clear;
  char good[] = "uchg,hidden,nodump", undo[] = "nouchg,dump", bad[] = "uchg,bogus";
  char* s = good;
  CHECK(!strtofflags(&s, &set, &clear) && set == (UF_IMMUTABLE | UF_HIDDEN | UF_NODUMP) && !clear);
  s = undo;
  CHECK(!strtofflags(&s, &set, &clear) && !set && clear == (UF_IMMUTABLE | UF_NODUMP));
  s = bad;
  CHECK(strtofflags(&s, &set, &clear) && !strcmp(s, "bogus"));
  char* f = fflagstostr(UF_NODUMP | UF_HIDDEN | SF_IMMUTABLE);
  CHECK(f && !strcmp(f, "schg,hidden,nodump"));
  free(f);
  f = fflagstostr(0);
  CHECK(f && !*f);
  free(f);

  int header;
  long size;
  unsetenv("BLOCKSIZE");
  CHECK(!strcmp(getbsize(&header, &size), "512-blocks") && header == 10 && size == 512);
  setenv("BLOCKSIZE", "1m", 1);
  CHECK(!strcmp(getbsize(&header, &size), "1M-blocks") && header == 9 && size == 1048576);
  setenv("BLOCKSIZE", "4096", 1);
  CHECK(!strcmp(getbsize(&header, &size), "4096-blocks") && size == 4096);

  struct stat st;
  CHECK(!stat("/dev/null", &st));
  CHECK(!strcmp(devname(st.st_rdev, S_IFCHR), "null"));
  char name[32];
  CHECK(devname_r(st.st_rdev, S_IFCHR, name, sizeof name) == name && !strcmp(name, "null"));
  CHECK(!strcmp(devname(makedev(201, 77), S_IFCHR), "#C:201:77"));

  char dir[PATH_MAX], cwd[PATH_MAX];
  CHECK(getwd(dir) == dir && getcwd(cwd, sizeof cwd) && !strcmp(dir, cwd));

  sranddev();
  int a = rand(), b = rand();
  sranddev();
  CHECK(a != rand() || b != rand());

  const char* root = user_from_uid(0, 0);
  CHECK(root && !strcmp(root, "root"));
  CHECK(!strcmp(user_from_uid(3999999, 0), "3999999") && !user_from_uid(3999999, 1));
  CHECK(!strcmp(user_from_uid(3999999, 0), "3999999") && user_from_uid(0, 1) == root);
  CHECK(group_from_gid(0, 0) && !strcmp(group_from_gid(3999998, 0), "3999998") && !group_from_gid(3999998, 1));
  return 0;
}
