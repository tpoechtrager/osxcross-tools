/* setmode, getmode, strtofflags, fflagstostr, getbsize, devname, devname_r, getwd, sranddev, user_from_uid and
   group_from_gid. The results of devname and the flag names are compared with macOS 26 (libc-bsd-helpers.expected).
   The exit code is the line of the first failed check. */
#include <grp.h>
#include <limits.h>
#include <errno.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/param.h>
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

static void device(int ma, int mi, mode_t t) {
  const char* r = devname(makedev(ma, mi), t);
  printf("devname %d,%d %o: %s\n", ma, mi, (unsigned)t, r ? r : "(null)");
}

static void devices(dev_t null) {
  device(201, 77, S_IFCHR);
  device(201, 77, S_IFBLK);
  device(0, 99999, S_IFCHR);
  device(255, 0xffffff, S_IFCHR);
  device(201, 77, S_IFREG);
  device(201, 77, 0);
  device(201, 77, S_IFCHR | 0666);
  const char* r = devname(NODEV, S_IFCHR);
  printf("nodev: %s\n", r ? r : "(null)");
  r = devname(null, S_IFBLK);
  printf("null as block: %s\n", r ? r : "(null)");

  int lens[] = {1, 2, 4, 5, 6, 8, 32};

  for (int i = 0; i < 7; i++) {
    char b[64];
    memset(b, 'x', sizeof b);
    b[63] = 0;
    char* q = devname_r(null, S_IFCHR, b, lens[i]);
    printf("devname_r null len %d: %s [%.8s]\n", lens[i], q == b ? "buf" : q ? "other" : "(null)", b);
    memset(b, 'x', sizeof b);
    b[63] = 0;
    q = devname_r(makedev(201, 77), S_IFCHR, b, lens[i]);
    printf("devname_r unknown len %d: %s [%.12s]\n", lens[i], q == b ? "buf" : q ? "other" : "(null)", b);
  }
}

static void flags(void) {
  for (int i = 0; i < 32; i++) {
    char* s = fflagstostr(1ul << i);
    printf("bit %d: [%s]\n", i, s);
    free(s);
  }

  char* all = fflagstostr(0xffffffffu);
  printf("all: [%s]\n", all);
  free(all);

  const char* names[] = {"arch", "archived", "sappnd", "sappend", "schg", "schange", "simmutable", "sunlnk", "sunlink",
    "snapshot", "uappnd", "uappend", "uarch", "uarchive", "hidden", "uhidden", "uchg", "uchange", "uimmutable", "dump",
    "uunlnk", "uunlink", "offline", "uoffline", "opaque", "rdonly", "urdonly", "readonly", "ureadonly", "reparse",
    "ureparse", "sparse", "usparse", "system", "usystem", "restricted", "compressed", "datavault", "tracked",
    "firmlink", "dataless", "nounlnk", "nounlink", "unlnk", "append", "immutable", "sarch", "sarchived",
    "srestricted", "ucompressed", "Uchg", "no", ""};

  for (unsigned i = 0; i < sizeof names / sizeof *names; i++)
    for (int no = 0; no < 2; no++) {
      char buf[64];
      snprintf(buf, sizeof buf, "%s%s", no ? "no" : "", names[i]);
      char* p = buf;
      unsigned long set = 111, clr = 222;
      int r = strtofflags(&p, &set, &clr);
      printf("%s%s: %d %#lx %#lx [%s]\n", no ? "no" : "", names[i], r, set, clr, r ? p : "-");
    }

  const char* lists[] = {",", " uchg , hidden\t", "uchg,,hidden", "uchg,bogus,hidden", "nouchg,uchg", "bogus",
                         "uchg hidden\tnodump"};

  for (int i = 0; i < 7; i++) {
    char buf[64];
    strcpy(buf, lists[i]);
    char* p = buf;
    unsigned long set = 111, clr = 222;
    int r = strtofflags(&p, &set, &clr);
    printf("list %d: %d %#lx %#lx [%s]\n", i, r, set, clr, r ? p : "-");
    strcpy(buf, lists[i]);
    p = buf;
    printf("list %d null out: %d\n", i, strtofflags(&p, NULL, NULL));
  }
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
  CHECK(f && !strcmp(f, "schg,nodump,hidden"));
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
  CHECK(!devname(makedev(201, 77), S_IFCHR));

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
  devices(st.st_rdev);
  flags();
  return 0;
}
