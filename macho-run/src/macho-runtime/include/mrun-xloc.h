/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The *_l variants call their function with the locale they are given as the locale of the thread. As on Darwin, a
   null locale is the C locale and LC_GLOBAL_LOCALE the global one. */
extern void* uselocale(void*);
extern void* newlocale(int, const char*, void*);
extern int freelocale(void*);

static inline void* mrun_enter_locale(void* loc) {
  static void* c_locale;

  if (!loc) {
    loc = __atomic_load_n(&c_locale, __ATOMIC_ACQUIRE);
    if (!loc) {
      void* made = newlocale(0x3f /* LC_ALL_MASK */, "C", 0);

      /* Another thread may have published its own first: then LOC is that one. */
      if (__atomic_compare_exchange_n(&c_locale, &loc, made, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        loc = made;
      else
        freelocale(made);
    }
  }
  return uselocale(loc);
}

#define WITH(loc, expr)                                                                                                \
  do {                                                                                                                 \
    void* old_ = mrun_enter_locale(loc);                                                                               \
    __typeof__(expr) r_ = (expr);                                                                                      \
    uselocale(old_);                                                                                                   \
    return r_;                                                                                                         \
  } while (0)
