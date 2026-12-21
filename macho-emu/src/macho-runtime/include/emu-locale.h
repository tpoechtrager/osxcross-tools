/* The link between the locale-independent parts of the C library (ctype-locale.c, multibyte.c, wchar-string.c)
   and the locale state (locale.c). A program that never selects a locale does not link locale.c, and everything
   stays in the C locale. */
#include <stddef.h>

/* The locale of the calling thread (uselocale), else the global one. Passed where a locale_t is expected. A
   locale_t of NULL is the C locale and LC_GLOBAL_LOCALE is (locale_t)-1, as on Darwin. */
#define EMU_CURRENT_LOCALE ((void*)-2)

/* How the characters of a locale work (the low byte of ops->ctype). */
#define EMU_CT_NONE 0  /* a byte is a character of the same value (the C locale, and code sets without support) */
#define EMU_CT_UTF8 1
#define EMU_CT_ASCII 2 /* bytes above 127 are invalid */
#define EMU_CT_SB 3    /* a single-byte code set: a byte is a character of the same value, its class comes from a table */

struct emu_locale_ops {
  int (*ctype)(const void* loc);                 /* EMU_CT_*, and the table of EMU_CT_SB in the next byte */
  unsigned (*flags)(const void* loc, int c);     /* class bits (<runetype.h>, with the column width) of c above 127 */
  int (*upper)(const void* loc, int c);          /* case mapping of c above 127 */
  int (*lower)(const void* loc, int c);
  int (*collation)(const void* loc);             /* 0: compare by code point, else the table of the collation */
  const char* (*radix)(const void* loc);         /* the decimal point of LC_NUMERIC */
};
extern const struct emu_locale_ops* emu_locale_ops;

static inline int emu_locale_ctype(const void* loc) {
  return emu_locale_ops ? emu_locale_ops->ctype(loc) & 255 : EMU_CT_NONE;
}

static inline int emu_utf8_locale(const void* loc) {
  return emu_locale_ctype(loc) == EMU_CT_UTF8;
}

/* The decimal point that printf, scanf and strtod use. */
static inline const char* emu_radix(const void* loc) {
  return emu_locale_ops ? emu_locale_ops->radix(loc) : ".";
}
