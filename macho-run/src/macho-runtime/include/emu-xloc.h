/* The *_l variants call their function with the locale they are given as the locale of the thread. As on Darwin, a
   null locale is the C locale and LC_GLOBAL_LOCALE the global one. */
extern void* uselocale(void*);
extern void* newlocale(int, const char*, void*);

static inline void* emu_enter_locale(void* loc) {
  static void* c_locale;

  if (!loc) {
    if (!c_locale)
      c_locale = newlocale(0x3f /* LC_ALL_MASK */, "C", 0);
    loc = c_locale;
  }
  return uselocale(loc);
}

#define WITH(loc, expr)                                                                                                \
  do {                                                                                                                 \
    void* old_ = emu_enter_locale(loc);                                                                                \
    __typeof__(expr) r_ = (expr);                                                                                      \
    uselocale(old_);                                                                                                   \
    return r_;                                                                                                         \
  } while (0)
