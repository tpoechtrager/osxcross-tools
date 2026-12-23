/* fnmatch with character classes, equivalence classes, collating symbols, ranges, invalid patterns and multibyte
   characters. The .expected file is the output on macOS 27. */
#include <fnmatch.h>
#include <locale.h>
#include <stdio.h>

int main(void) {
  static const char* const cases[][2] = {
    {"*", "abc"}, {"*", ".abc"}, {"*", "a/b"}, {"a?c", "a/c"}, {"[a-c]", "b"}, {"[!a]", "b"}, {"[^a]", "b"},
    {"[]a]", "]"}, {"[a", "[a"}, {"\\*", "*"}, {"\\*", "a"}, {"a\\", "a\\"}, {"a\\", "a"}, {"*/b", "a/.b"},
    {"[.]a", ".a"}, {"[[:digit:]]", "5"}, {"[[:digit:]]", "a"}, {"[[:foo:]]", "f"}, {"[![:alpha:]]", "5"},
    {"ABC", "abc"}, {"[A-C]", "b"}, {"[[:upper:]]", "b"}, {"abc", "abc/def"}, {"[a-]", "-"}, {"[z-a]", "b"},
    {"a[/]b", "a/b"}, {"", ""}, {"", "a"}, {"[[=a=]]", "a"}, {"[[.a.]]", "a"}, {"[[.hyphen.]]", "-"},
    {"[b-[.d.]]", "c"}, {"[a\\-z]", "b"}, {"[a\\-z]", "-"}, {"\xc3\xa4", "\xc3\xa4"}, {"?", "\xc3\xa4"},
    {"??", "\xc3\xa4"}, {"[\xc3\xa4]", "\xc3\xa4"}, {"\xc3\x84", "\xc3\xa4"}, {"*b", "\xc3\xa4" "b"},
    {"[[:alpha:]]", "\xc3\xa4"}, {"[!a]", "\xc3\xa4"}, {"?", "\xff"}};
  static const int flags[] = {0, FNM_PATHNAME, FNM_PERIOD, FNM_NOESCAPE, FNM_CASEFOLD, FNM_LEADING_DIR};

  for (int utf8 = 0; utf8 < 2; utf8++) {
    printf("%s\n", setlocale(LC_ALL, utf8 ? "en_US.UTF-8" : "C"));

    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
      printf("%s %s:", cases[i][0], cases[i][1]);
      for (size_t f = 0; f < sizeof flags / sizeof *flags; f++)
        printf(" %d", fnmatch(cases[i][0], cases[i][1], flags[f]));
      printf("\n");
    }
  }

  return 0;
}
