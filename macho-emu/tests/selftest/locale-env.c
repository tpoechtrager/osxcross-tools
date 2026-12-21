// setlocale(LC_ALL, "") reads LC_ALL, then LC_<category>, then LANG. MODE selects the case, the environment
// comes from --env. Exit code 0 when all checks pass, else 1.
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c)                                          \
  do {                                                    \
    if (!(c)) {                                           \
      fprintf(stderr, "locale-env: line %d: %s\n", __LINE__, #c); \
      exit(1);                                            \
    }                                                     \
  } while (0)

int main(void) {
  const char* mode = getenv("MODE");

  CHECK(mode);
  if (!strcmp(mode, "lang")) { // LANG=en_US.UTF-8, LC_CTYPE=C
    CHECK(!strcmp(setlocale(LC_ALL, ""), "en_US.UTF-8/C/en_US.UTF-8/en_US.UTF-8/en_US.UTF-8/en_US.UTF-8"));
    CHECK(MB_CUR_MAX == 1);
  } else if (!strcmp(mode, "all")) { // LC_ALL=C.UTF-8, LANG=de_DE.UTF-8, LC_CTYPE=C
    CHECK(!strcmp(setlocale(LC_ALL, ""), "C.UTF-8"));
    CHECK(MB_CUR_MAX == 6);
  } else if (!strcmp(mode, "bad")) { // LANG=xx_YY.ISO8859-1: unknown, nothing changes
    CHECK(!setlocale(LC_ALL, ""));
    CHECK(!strcmp(setlocale(LC_ALL, NULL), "C"));
    CHECK(!setlocale(LC_CTYPE, ""));
  } else if (!strcmp(mode, "empty")) { // LANG is set but empty
    CHECK(!strcmp(setlocale(LC_ALL, ""), "C"));
  } else if (!strcmp(mode, "category")) { // LANG=en_US.UTF-8: one category
    CHECK(!strcmp(setlocale(LC_CTYPE, ""), "en_US.UTF-8"));
    CHECK(!strcmp(setlocale(LC_ALL, NULL), "C/en_US.UTF-8/C/C/C/C"));
  } else {
    CHECK(0);
  }
  puts("locale-env ok");
  return 0;
}
