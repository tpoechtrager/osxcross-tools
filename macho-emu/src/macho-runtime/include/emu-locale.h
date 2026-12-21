/* The link between the locale-independent parts of the C library (ctype-locale.c, multibyte.c) and the locale
   state (locale.c). A program that never selects a UTF-8 locale does not link locale.c, and everything stays
   in the C locale. */
#include <stddef.h>

/* The locale of the calling thread (uselocale), else the global one. Passed where a locale_t is expected. A
   locale_t of NULL is the C locale and LC_GLOBAL_LOCALE is (locale_t)-1, as on Darwin. */
#define EMU_CURRENT_LOCALE ((void*)-2)

struct emu_locale_ops {
  int (*utf8)(const void* loc);  /* the LC_CTYPE category of loc is a UTF-8 locale */
  unsigned (*flags)(int c);      /* class bits (<runetype.h>, with the column width) of a code point above 127 */
  int (*upper)(int c);           /* case mapping of a code point above 127 */
  int (*lower)(int c);
};
extern const struct emu_locale_ops* emu_locale_ops;

static inline int emu_utf8_locale(const void* loc) {
  return emu_locale_ops && emu_locale_ops->utf8(loc);
}
