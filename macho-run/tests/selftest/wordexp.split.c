//--- wordexp.c
// wordexp (macOS only; the iOS SDKs mark it unavailable): quotes, variables, command substitution and the errors.
// The expected output, wordexp.expected, is from macOS 26 (x86_64).
#include <stdio.h>
#include <stdlib.h>
#include <wordexp.h>

static void show_words(const char* in, int flags) {
  wordexp_t w;
  int r = wordexp(in, &w, flags);

  printf("wordexp [%s] %d:", in, r);
  if (!r) {
    for (size_t i = 0; i < w.we_wordc; i++)
      printf(" <%s>", w.we_wordv[i]);
    printf(" (%d)", w.we_wordv[w.we_wordc] == NULL);
    wordfree(&w);
  }
  printf("\n");
}

int main(void) {
  setenv("WX", "one two", 1);
  unsetenv("WX_UNSET");
  show_words("a 'b c' \"d e\" f\\ g", 0);
  show_words("x$WX \"$WX\"", 0);
  show_words("$(echo sub)", 0);
  show_words("$(echo sub)", WRDE_NOCMD);
  show_words("`echo sub`", WRDE_NOCMD);
  show_words("a | b", 0);
  show_words("a ; b", 0);
  show_words("'unterminated", 0);
  show_words("$WX_UNSET", WRDE_UNDEF);
  show_words("", 0);

  return 0;
}
//--- wordexp.expected
wordexp [a 'b c' "d e" f\ g] 0: <a> <b c> <d e> <f g> (1)
wordexp [x$WX "$WX"] 0: <xone> <two> <one two> (1)
wordexp [$(echo sub)] 0: <sub> (1)
wordexp [$(echo sub)] 3:
wordexp [`echo sub`] 3:
wordexp [a | b] 1:
wordexp [a ; b] 1:
wordexp ['unterminated] 6:
wordexp [$WX_UNSET] 2:
wordexp [] 0: (1)
