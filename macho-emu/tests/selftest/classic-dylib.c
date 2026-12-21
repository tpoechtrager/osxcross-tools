/* A dylib in the format of macOS before 10.6 (no LC_DYLD_INFO), which the loader slides: local relocations, a
   lazy pointer, and a non-lazy pointer to a variable of the dylib itself (INDIRECT_SYMBOL_LOCAL, which no local
   relocation covers). Built three times: -DDATA and -DCODE are the two units of the dylib (the variable must be
   in another unit, else Clang addresses it directly), -DMAIN the program. Exit status 0 when all values are right. */
#if defined(DATA)
int classic_value = 5;
#elif defined(CODE)
#include <string.h>
extern int classic_value;
static const char *names[] = {"zero", "one"};
int *classic_ptr(void) { return &classic_value; }
const char *classic_name(int i) { return names[i]; }
size_t classic_len(const char *s) { return strlen(s); }
#else
#include <stdio.h>
#include <string.h>
extern int *classic_ptr(void);
extern const char *classic_name(int);
extern size_t classic_len(const char *);
int main(void)
{
  printf("%d %s %s\n", *classic_ptr(), classic_name(0), classic_name(1));
  if (*classic_ptr() != 5)
    return 1;
  if (strcmp(classic_name(1), "one") || classic_len("abc") != 3)
    return 2;
  return 0;
}
#endif
