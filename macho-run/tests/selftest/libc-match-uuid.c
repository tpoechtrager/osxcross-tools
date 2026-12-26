/* fnmatch with Darwin's flags, the uuid functions, mkfifo and mkfifoat, and some *_l variants with a null locale (the
   C locale), compared with macOS 26 (libc-match-uuid.expected). */
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <uuid/uuid.h>
#include <ctype.h>
#include <xlocale.h>

/* Not declared by older SDKs (iPhoneOS 11.4). */
int mkfifoat(int, const char*, mode_t);

int main(void)
{
  uuid_t a, b;
  char s[37];

  uuid_generate_time(a);
  printf("uuid_generate_time: version %d variant %d\n", a[6] >> 4, a[8] >> 6);
  uuid_generate(a);
  printf("uuid_generate: version %d variant %d\n", a[6] >> 4, a[8] >> 6);
  static const char* in[] = {"6ba7b810-9dad-11d1-80b4-00c04fd430c8", "6BA7B810-9DAD-11D1-80B4-00C04FD430C8",
                             "6ba7b8109dad11d180b400c04fd430c8", "6ba7b810-9dad-11d1-80b4-00c04fd430c",
                             "6ba7b810-9dad-11d1-80b4-00c04fd430c8x", "6ba7b810-9dad-11d1-80b4-00c04fd430cg", "",
                             "6ba7b810_9dad-11d1-80b4-00c04fd430c8"};
  for (int i = 0; i < 8; i++)
    {
      uuid_clear(b);
      int r = uuid_parse(in[i], b);
      uuid_unparse_lower(b, s);
      printf("uuid_parse \"%s\": %d %s\n", in[i], r, s);
    }
  uuid_parse(in[0], a);
  uuid_parse("6ba7b811-9dad-11d1-80b4-00c04fd430c8", b);
  printf("uuid_compare: %d %d %d\n", uuid_compare(a, b) < 0, uuid_compare(b, a) > 0, uuid_compare(a, a));
  uuid_copy(b, a);
  uuid_unparse(b, s);
  printf("uuid_copy: %s\n", s);

  static const char* pat[][2] = {{"*.c", "a.c"}, {"*.c", ".a.c"}, {"a/*", "a/b"}, {"*", "a/b"}, {"a?c", "abc"},
                                 {"a[b-d]e", "ace"}, {"a[!b]e", "abe"}, {"\\*", "*"}, {"[]]", "]"},
                                 {"a*b*c", "axxbyyc"}, {"*/b", "a/b"}, {".*", "."}, {"A*", "abc"}, {"a/*/c", "a/b/c"},
                                 {"a*", "a/b"}, {"*b", ".b"}, {"a/.*", "a/.x"}, {"a/?x", "a/.x"}};
  static const int flags[] = {0, FNM_PATHNAME, FNM_PERIOD, FNM_PATHNAME | FNM_PERIOD, FNM_NOESCAPE, FNM_CASEFOLD,
                              FNM_LEADING_DIR};
  for (size_t i = 0; i < sizeof pat / sizeof pat[0]; i++)
    {
      printf("fnmatch \"%s\" \"%s\":", pat[i][0], pat[i][1]);
      for (size_t j = 0; j < sizeof flags / sizeof flags[0]; j++)
        printf(" %d", fnmatch(pat[i][0], pat[i][1], flags[j]));
      printf("\n");
    }
  printf("fnmatch FNM_LEADING_DIR: %d %d\n", fnmatch("a", "a/b/c", FNM_LEADING_DIR), fnmatch("a/b", "a/b/c", FNM_LEADING_DIR | FNM_PATHNAME));

  char path[64];
  struct stat st;
  snprintf(path, sizeof path, "/tmp/mrun-fifo-%d", (int)getpid());
  unlink(path);
  umask(022);
  printf("mkfifo: %d", mkfifo(path, 0666));
  printf(", fifo %d mode %o\n", stat(path, &st) == 0 && S_ISFIFO(st.st_mode), st.st_mode & 0777);
  errno = 0;
  printf("mkfifo again: %d errno %d\n", mkfifo(path, 0600), errno);
  unlink(path);
  errno = 0;
  printf("mkfifo in a missing directory: %d errno %d\n", mkfifo("/nonexistent-dir/x", 0600), errno);
  printf("mkfifoat: %d", mkfifoat(AT_FDCWD, path, 0640));
  printf(", fifo %d mode %o\n", stat(path, &st) == 0 && S_ISFIFO(st.st_mode), st.st_mode & 0777);
  unlink(path);

  char buf[64], *end;
  sprintf_l(buf, NULL, "%.2f %d", 3.25, 42);
  printf("sprintf_l: %s\n", buf);
  printf("strtol_l: %ld, strtoull_l: %llu, atoi_l: %d, atof_l: %g\n", strtol_l("-17x", &end, 10, NULL),
         strtoull_l("ff", NULL, 16, NULL), atoi_l("12", NULL), atof_l("2.5", NULL));
  printf("  end \"%s\"\n", end);
  int x = 0;
  float f = 0;
  printf("sscanf_l: %d", sscanf_l("7 1.5", NULL, "%d %f", &x, &f));
  printf(" %d %g\n", x, f);
  printf("toupper_l: %c, tolower_l: %c\n", toupper_l('q', NULL), tolower_l('Q', NULL));
  return 0;
}
