/* regcomp, regexec, regerror and their Darwin extensions (libc/regex). The output is that of macOS 26; what
   differs from it is checked here and only sets the exit code. */
#include <locale.h>
#include <regex.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <xlocale.h>

/* <regex.h> defines these for newer minimum versions only. */
#ifndef REG_LITERAL
#define REG_LITERAL REG_NOSPEC
#define REG_MINIMAL 0100
#define REG_ENHANCED 0400
#endif

_Static_assert(sizeof(regoff_t) == 8, "regoff_t");
_Static_assert(offsetof(regex_t, re_nsub) == sizeof(void*), "re_nsub");
_Static_assert(offsetof(regex_t, re_endp) == 2 * sizeof(void*), "re_endp");
_Static_assert(sizeof(regex_t) == 4 * sizeof(void*), "regex_t");

/* Not declared for iOS. */
int comp_l(regex_t*, const char*, int, locale_t) __asm__("_regcomp_l");

static int failed;

#define CHECK(x)                                                                                                       \
  do {                                                                                                                 \
    if (!(x)) {                                                                                                        \
      fprintf(stderr, "line %d: %s\n", __LINE__, #x);                                                                  \
      failed = 1;                                                                                                      \
    }                                                                                                                  \
  } while (0)

static void show(const char* s) {
  for (; *s; s++) {
    unsigned char c = *s;
    if (c < 32 || c > 126)
      printf("\\x%02x", c);
    else
      putchar(c);
  }
}

static void matches(int e, const regex_t* r, const regmatch_t* m) {
  if (e) {
    printf("exec %d\n", e);
    return;
  }
  printf("match");
  for (size_t i = 0; i <= r->re_nsub && i < 5; i++)
    printf(" %lld,%lld", (long long)m[i].rm_so, (long long)m[i].rm_eo);
  printf("\n");
}

static void run(const char* pattern, int cflags, const char* s, int eflags) {
  regex_t r;
  regmatch_t m[5];
  int e = regcomp(&r, pattern, cflags);

  printf("/");
  show(pattern);
  printf("/%o '", cflags);
  show(s);
  printf("' %o: ", eflags);
  if (e) {
    printf("comp %d\n", e);
    return;
  }
  e = regexec(&r, s, 5, m, eflags);
  matches(e, &r, m);
  regfree(&r);
}

#define E REG_EXTENDED
#define I REG_ICASE
#define N REG_NEWLINE

static const struct {
  const char* pattern;
  int cflags;
  const char* text;
} cases[] = {
    {"abc", 0, "xabcabc"},
    {"a.c", 0, "abbabc"},
    {"a*", 0, "bbaaa"},
    {"*a", 0, "x*a"},
    {"^*a", 0, "*a"},
    {"a+?|()", 0, "a+?|()"},
    {"a\\+", 0, "aaa+"},
    {"a\\|b", 0, "a a|b"},
    {"\\d\\w\\n", 0, "1 dwn"},
    {"\\(a\\{2,3\\}\\)*b", 0, "aaaab"},
    {"\\(a*\\)b\\1", 0, "xaabaay"},
    {"\\(.*\\)\\1", 0, "abcabc"},
    {"^\\(.\\{1,\\}\\)\\1\\{1,\\}$", 0, "ababab"},
    {"\\(a\\)*b\\1", 0, "b"},
    {"x\\(a\\|b\\)*\\1", 0, "x"},
    {"\\(a\\)\\(b\\)\\(c\\)\\(d\\)\\4\\3\\2\\1", 0, "abcddcba"},
    {"\\(^a$\\)", 0, "a"},
    {"a^b$c", 0, "a^b$c"},
    {"\\(\\)x", 0, "x"},
    {"abc|x(y|z)+", E, "wxzyzq"},
    {"(a|b|ab|abc)(c|cd|d)?(e*)", E, "abcde"},
    {"(wee|week)(knights|night)", E, "weeknights"},
    {"(a*)*(x)", E, "ax"},
    {"((a)|b)*", E, "ab"},
    {"x*(x*)x*", E, "xxx"},
    {"(a){0}b", E, "ab"},
    {"a{2,4}", E, "aaaaaa"},
    {"a{,3}|{}|b{x", E, "a{,3}"},
    {"a)|\\1|\\d|\\.", E, "a)1d."},
    {"(a)\\1", E, "aaa1a1"},
    {"()|x", E, ""},
    {"(^)*$", E, "ab"},
    {"abc", I, "xABCx"},
    {"[a-c]+", E | I, "xAbCd"},
    {"[^a]", E | I, "Ab"},
    {"[[:lower:]]+", E | I, "ABc"},
    {"\\(a\\)\\1", I, "aA"},
    {"\\a", I, "Aa"},
    {"a.b", E | N, "a\nb"},
    {"a[^x]b", E | N, "a\nb"},
    {"^b$", E | N, "a\nb\nc"},
    {"^b$", E, "a\nb\nc"},
    {"a.b", E, "a\nb"},
    {"[][:digit:]-]+", E, "x]1-2y"},
    {"[^][:space:]a]+", E, " ]abc d"},
    {"[[:alpha:][:digit:]_]+", E, "  a_1B "},
    {"[[:upper:]][[:punct:]][[:xdigit:]]+", E, "aA!fF0g"},
    {"[[.space.][.hyphen.]]+", E, "a - b"},
    {"[[.a.]-c][[=d=]]", E, "xbdx"},
    {"[%--]+", E, "a%+-,b"},
    {"[[:<:]]ab[[:>:]]", E, "cab abc ab."},
    {"[[:<:]]*b", 0, "*b"},
    /* error codes */
    {"", E, ""},
    {"a|", E, ""},
    {"(|a)", E, ""},
    {"a**", E, ""},
    {"a+?", E, ""},
    {"*a", E, ""},
    {"^*", E, ""},
    {"a|{1}", E, ""},
    {"[[:foo:]]", E, ""},
    {"[[.ab.]]", E, ""},
    {"a\\", E, ""},
    {"\\(a\\)\\2", 0, ""},
    {"\\(a\\1\\)", 0, ""},
    {"\\(x\\(\\1", 0, ""},
    {"[a", E, ""},
    {"[a-", E, ""},
    {"(a", E, ""},
    {"(", E, ""},
    {"a\\)", 0, ""},
    {"{1,2", E, ""},
    {"a\\{1", 0, ""},
    {"a\\{1}", 0, ""},
    {"a{2,1}", E, ""},
    {"a{256}", E, ""},
    {"a{1x}", E, ""},
    {"^\\{1,2\\}", 0, ""},
    {"a*\\{1\\}", 0, ""},
    {"c\\{1,1\\}\\{", 0, ""},
    {"[z-a]", E, ""},
    {"[a-c-e]", E, ""},
    {"[[=a=]-z]", E, ""},
};

static const char* const utf8_cases[][2] = {
    {"a.b", "a\xc3\xa9" "b"},
    {"a..b", "a\xc3\xa9" "b"},
    {"[\xc3\xa9\xe2\x82\xac]+", "x\xc3\xa9\xe2\x82\xac\xc3\xa9y"},
    {"[^a]", "a\xf0\x9f\x98\x80"},
    {"[[:alpha:]]+", "1 \xc3\xa9t\xc3\xa9 "},
    {"[[:upper:]]+", "\xc3\xa9\xc3\x89"},
    {"[\xc3\xa0-\xc3\xb6]+", "x\xc3\xa9"},
    {".", "\xff"},
    {"a", "a\xc3"},
    {"\xff", "a"},
};

static void utf8(void) {
  for (size_t i = 0; i < sizeof utf8_cases / sizeof *utf8_cases; i++)
    run(utf8_cases[i][0], E, utf8_cases[i][1], 0);
  run("\xc3\x89t\xc3\x89", E | I, "\xc3\xa9T\xc3\xa9", 0);
  run("\\(a\\)\xc3\xa9\\1", 0, "a\xc3\xa9" "a", 0);
}

static void extensions(void) {
  regex_t r;
  regmatch_t m[5];
  char buf[64];
  int e;

  run("a.c|(", REG_NOSPEC, "abc a.c|(", 0);
  run("a+", E | REG_LITERAL, "aa a+", 0);
  run("", REG_NOSPEC, "a", 0);
  run("aB", REG_NOSPEC | I, "xAb", 0);
  run("a", E | REG_NOSUB, "ba", 0);
  run("a*", E | REG_MINIMAL, "aaa", 0);
  run("^a", E, "a", REG_NOTBOL);
  run("a$", E, "a", REG_NOTEOL);
  run("^b", E | N, "a\nb", REG_NOTBOL);
  run("a$", E | N, "a\nb", REG_NOTEOL);

  const char* p = "a.cXYZ";
  r.re_endp = p + 3;
  e = regcomp(&r, p, E | REG_PEND);
  printf("pend: comp %d ", e);
  matches(regexec(&r, "abc", 1, m, 0), &r, m);
  regfree(&r);
  r.re_endp = p;
  printf("pend backwards: comp %d\n", regcomp(&r, p + 1, REG_PEND));

  e = regncomp(&r, "a\0b", 3, E);
  printf("regncomp with a NUL: comp %d\n", e);
  m[0].rm_so = 0, m[0].rm_eo = 5;
  matches(regexec(&r, "xa\0by", 1, m, REG_STARTEND), &r, m);
  matches(regnexec(&r, "xa\0by", 5, 1, m, 0), &r, m);
  matches(regnexec(&r, "xa\0by", 3, 1, m, 0), &r, m);
  regfree(&r);
  printf("regncomp of nothing: comp %d\n", regncomp(&r, "abc", 0, E));

  regcomp(&r, "^(a+)[[:>:]]", E);
  m[0].rm_so = 2, m[0].rm_eo = 4;
  printf("startend: ");
  matches(regexec(&r, "xxaaaa", 2, m, REG_STARTEND), &r, m);
  m[0].rm_so = 2, m[0].rm_eo = 4;
  printf("startend notbol: ");
  matches(regexec(&r, "xxaaaa", 2, m, REG_STARTEND | REG_NOTBOL), &r, m);
  m[0].rm_so = 3, m[0].rm_eo = 1;
  printf("startend reversed: %d\n", regexec(&r, "xxaaaa", 2, m, REG_STARTEND));
  m[0].rm_so = -1, m[0].rm_eo = 1;
  printf("startend negative: %d\n", regexec(&r, "xxaaaa", 2, m, REG_STARTEND));
  m[0].rm_so = 1, m[0].rm_eo = 2;
  printf("startend nmatch 0: %d\n", regexec(&r, "ba", 0, m, REG_STARTEND));
  regfree(&r);
  regfree(&r);
  printf("freed: %d\n", regexec(&r, "a", 1, m, 0));
  memset(&r, 0, sizeof r);
  printf("zeroed: %d\n", regexec(&r, "a", 1, m, 0));

  /* The offsets of regwexec on macOS 26 are one too high for a match behind the first character. */
  e = regwcomp(&r, L"(b+\x100)", E);
  printf("regwcomp: comp %d nsub %zu\n", e, r.re_nsub);
  CHECK(!regwexec(&r, L"bb\x100z", 2, m, 0));
  matches(0, &r, m);
  CHECK(!regwexec(&r, L"\x100" L"abb\x100z", 2, m, 0) && m[0].rm_so == 2 && m[0].rm_eo == 5);
  CHECK(regwnexec(&r, L"abb\x100z", 3, 2, m, 0) == REG_NOMATCH);
  CHECK(!regexec(&r, "xb\xc4\x80", 2, m, 0) == (MB_CUR_MAX > 1));
  regfree(&r);
  CHECK(!regcomp(&r, "a(.)\\.", E) && !regwexec(&r, L"a\x1234.", 2, m, 0) && m[1].rm_so == 1);
  regfree(&r);
  CHECK(!regwncomp(&r, L"abc", 2, E) && !regwexec(&r, L"ab", 0, 0, 0));
  regfree(&r);
  CHECK(!regwcomp(&r, L"\\(.x\\)\\1", 0) && !regwexec(&r, L"\x100x\x100x", 2, m, 0) && m[0].rm_eo == 4);
  CHECK(regwexec(&r, L"\x100x\x101x", 2, m, 0) == REG_NOMATCH);
  regfree(&r);

  for (int i = -1; i <= 19; i++) {
    size_t n = regerror(i, 0, buf, sizeof buf);
    printf("error %d: %zu '%s'", i, n, buf);
    if (i >= 0) {
      regerror(i | REG_ITOA, 0, buf, sizeof buf);
      printf(" %s", buf);
      r.re_endp = buf;
      char number[16];
      regerror(REG_ATOI, &r, number, sizeof number);
      printf(" %s", number);
    }
    printf("\n");
  }
  size_t n = regerror(REG_NOMATCH, 0, buf, 4);
  printf("truncated: %zu '%s' %zu\n", n, buf, regerror(REG_NOMATCH, 0, 0, 0));

  /* REG_ENHANCED: \|, \+ and \? in a BRE and the shorthands. */
  static const struct {
    const char* pattern;
    int flags;
    const char* text;
    int start, end;
  } enhanced[] = {
      {"foo", 0, "a foo", 2, 5},           {"x\\|y", 0, "aay", 2, 3},
      {"ab\\+c", 0, "abbbc", 0, 5},        {"ab\\?c", 0, "ac", 0, 2},
      {"a+c", 0, "a+c", 0, 3},             {"a$\\|b", 0, "a$", 0, 2},
      {"\\(a\\|b\\)\\+x", 0, "cabx", 1, 4}, {"a\\d\\w\\s", 0, "a1b c", 0, 4},
      {"\\D\\W\\S", E, "1a-b", 1, 4},     {"a|b+", E, "cbbb", 1, 4},
  };
  for (size_t i = 0; i < sizeof enhanced / sizeof *enhanced; i++) {
    regmatch_t at[1];
    CHECK(regcomp(&r, enhanced[i].pattern, enhanced[i].flags | REG_ENHANCED) == 0);
    CHECK(regexec(&r, enhanced[i].text, 1, at, 0) == 0);
    CHECK(at[0].rm_so == enhanced[i].start && at[0].rm_eo == enhanced[i].end);
    regfree(&r);
  }

  /* macOS has non-greedy repetitions, the runtime refuses them. */
  CHECK(regcomp(&r, "a\\d+?", E | REG_ENHANCED) == REG_INVARG);
  regfree(&r);
}

/* Submatches, long inputs and many back references on the heap. */
static void large(void) {
  enum { N_ = 4000 };
  static char s[2 * N_ + 2];
  regex_t r;
  regmatch_t m[3];

  memset(s, 'a', 2 * N_);
  CHECK(!regcomp(&r, "^\\(a*\\)\\1$", 0));
  CHECK(!regexec(&r, s, 3, m, 0) && m[1].rm_eo == N_);
  regfree(&r);
  CHECK(!regcomp(&r, "((a|b){3,7}a)*$", E));
  CHECK(!regexec(&r, s, 3, m, 0) && m[0].rm_eo == 2 * N_);
  regfree(&r);
  for (int i = 0; i < 200; i++) {
    CHECK(!regcomp(&r, "(([[:alpha:]]+)([[:digit:]]*))+x?", E | I));
    CHECK(!regexec(&r, "ab12cd345x", 3, m, 0) && m[0].rm_eo == 10);
    regfree(&r);
  }
}

int main(void) {
  for (size_t i = 0; i < sizeof cases / sizeof *cases; i++)
    run(cases[i].pattern, cases[i].cflags, cases[i].text, 0);
  extensions();
  large();

  printf("-- UTF-8 bytes in the C locale\n");
  utf8();

  /* The locale of the call counts for regexec, that of regcomp_l for both. */
  regex_t r;
  CHECK(setlocale(LC_CTYPE, "en_US.UTF-8"));
  printf("-- en_US.UTF-8\n");
  utf8();
  CHECK(!regcomp(&r, "a.b", E));
  setlocale(LC_CTYPE, "C");
  printf("compiled in UTF-8, matched in C: %d\n", regexec(&r, "a\xc3\xa9" "b", 0, 0, 0));
  regfree(&r);
  CHECK(!regcomp(&r, "a.b", E));
  setlocale(LC_CTYPE, "en_US.UTF-8");
  printf("compiled in C, matched in UTF-8: %d\n", regexec(&r, "a\xc3\xa9" "b", 0, 0, 0));
  regfree(&r);
  /* A back reference to a multibyte character fails on macOS 26. */
  regmatch_t m[2];
  CHECK(!regcomp(&r, "\\(.\\)\\1", 0));
  CHECK(!regexec(&r, "x\xc3\xa9\xc3\xa9y", 2, m, 0) && m[0].rm_so == 1 && m[0].rm_eo == 5 && m[1].rm_eo == 3);
  CHECK(!regexec(&r, "\xc3\xa9\xc3\xa8\xe2\x82\xac\xe2\x82\xac", 2, m, 0) && m[0].rm_so == 4);
  regfree(&r);
  setlocale(LC_CTYPE, "C");

  locale_t utf = newlocale(LC_ALL_MASK, "en_US.UTF-8", 0);
  CHECK(utf && !comp_l(&r, "a.b", E, utf));
  freelocale(utf);
  printf("regcomp_l: %d\n", regexec(&r, "a\xc3\xa9" "b", 0, 0, 0));
  regfree(&r);
  CHECK(MB_CUR_MAX == 1);
  return failed;
}
