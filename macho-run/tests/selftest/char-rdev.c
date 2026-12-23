// st_rdev of the character devices that have a fixed number on Darwin. The expected output, char-rdev.expected, is from
// macOS 26.
#include <stdio.h>
#include <sys/stat.h>

int main(void)
{
  const char* names[] = {"/dev/null", "/dev/zero", "/dev/random", "/dev/urandom", "/dev/tty", 0};

  for (int i = 0; names[i]; i++) {
    struct stat st;

    if (stat(names[i], &st) != 0) {
      printf("%s: no\n", names[i]);
      continue;
    }

    printf("%s: %s major %d minor %d\n", names[i], S_ISCHR(st.st_mode) ? "char" : "not char", (int)(st.st_rdev >> 24) & 0xff,
           (int)(st.st_rdev & 0xffffff));
  }

  return 0;
}
