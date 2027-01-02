/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The plain names of the ncurses functions that take a cchar_t, for programs that do not use the $NCURSES60 names:
   their cchar_t may end before ext_color (SDKs up to macOS 14). A cchar_t that is read is copied without it, the
   color pair then comes from the attributes; a cchar_t that is written is written up to it. The functions named
   here are renamed to <name>$NCURSES60 in the objects of ncurses (ncurses.sh reads the WRAP lines and NEW()). The arrays
   of add_wchnstr and in_wchnstr and the WACS_ constants keep the size with ext_color. */
#define NCURSES_WIDECHAR 1
#include <curses.h>
#include <stddef.h>
#include <string.h>

#define OLD_SIZE offsetof(cchar_t, ext_color)
#define NEW(name) __asm__("_" #name "$NCURSES60")

static const cchar_t* from_old(cchar_t* tmp, const cchar_t* old) {
  if (!old)
    return 0;
  memcpy(tmp, old, OLD_SIZE);
  tmp->ext_color = PAIR_NUMBER(tmp->attr);
  return tmp;
}

/* WRAP(name, result, parameters, arguments): one cchar_t read (c). */
#define WRAP(name, type, params, args)  \
  extern type name##_new params NEW(name); \
  type name##_old params __asm__("_" #name); \
  type name##_old params {               \
    cchar_t tmp;                        \
    c = from_old(&tmp, c);              \
    return name##_new args;             \
  }
/* WRAP_OUT: one cchar_t written (c). */
#define WRAP_OUT(name, type, params, args)  \
  extern type name##_new params NEW(name); \
  type name##_old params __asm__("_" #name); \
  type name##_old params {                   \
    cchar_t tmp, *out = c;                  \
    if (out) {                              \
      memset(&tmp, 0, sizeof tmp);          \
      c = &tmp;                             \
    }                                       \
    type r = name##_new args;               \
    if (out)                                \
      memcpy(out, &tmp, OLD_SIZE);          \
    return r;                               \
  }

WRAP_OUT(setcchar, int, (cchar_t * c, const wchar_t* w, const attr_t a, short p, const void* o), (c, w, a, p, o))
WRAP(getcchar, int, (const cchar_t* c, wchar_t* w, attr_t* a, short* p, void* o), (c, w, a, p, o))
WRAP_OUT(wgetbkgrnd, int, (WINDOW * win, cchar_t* c), (win, c))
WRAP_OUT(getbkgrnd, int, (cchar_t * c), (c))
WRAP_OUT(win_wch, int, (WINDOW * win, cchar_t* c), (win, c))
WRAP_OUT(in_wch, int, (cchar_t * c), (c))
WRAP_OUT(mvin_wch, int, (int y, int x, cchar_t* c), (y, x, c))
WRAP_OUT(mvwin_wch, int, (WINDOW * win, int y, int x, cchar_t* c), (win, y, x, c))
WRAP(wadd_wch, int, (WINDOW * win, const cchar_t* c), (win, c))
WRAP(add_wch, int, (const cchar_t* c), (c))
WRAP(mvadd_wch, int, (int y, int x, const cchar_t* c), (y, x, c))
WRAP(mvwadd_wch, int, (WINDOW * win, int y, int x, const cchar_t* c), (win, y, x, c))
WRAP(wins_wch, int, (WINDOW * win, const cchar_t* c), (win, c))
WRAP(ins_wch, int, (const cchar_t* c), (c))
WRAP(mvins_wch, int, (int y, int x, const cchar_t* c), (y, x, c))
WRAP(mvwins_wch, int, (WINDOW * win, int y, int x, const cchar_t* c), (win, y, x, c))
WRAP(wecho_wchar, int, (WINDOW * win, const cchar_t* c), (win, c))
WRAP(echo_wchar, int, (const cchar_t* c), (c))
WRAP(pecho_wchar, int, (WINDOW * win, const cchar_t* c), (win, c))
WRAP(wbkgrnd, int, (WINDOW * win, const cchar_t* c), (win, c))
WRAP(bkgrnd, int, (const cchar_t* c), (c))
WRAP(whline_set, int, (WINDOW * win, const cchar_t* c, int n), (win, c, n))
WRAP(hline_set, int, (const cchar_t* c, int n), (c, n))
WRAP(mvhline_set, int, (int y, int x, const cchar_t* c, int n), (y, x, c, n))
WRAP(mvwhline_set, int, (WINDOW * win, int y, int x, const cchar_t* c, int n), (win, y, x, c, n))
WRAP(wvline_set, int, (WINDOW * win, const cchar_t* c, int n), (win, c, n))
WRAP(vline_set, int, (const cchar_t* c, int n), (c, n))
WRAP(mvvline_set, int, (int y, int x, const cchar_t* c, int n), (y, x, c, n))
WRAP(mvwvline_set, int, (WINDOW * win, int y, int x, const cchar_t* c, int n), (win, y, x, c, n))

extern void wbkgrndset_new(WINDOW*, const cchar_t*) NEW(wbkgrndset);
void wbkgrndset_old(WINDOW* win, const cchar_t* c) __asm__("_wbkgrndset");
void wbkgrndset_old(WINDOW* win, const cchar_t* c) {
  cchar_t tmp;
  wbkgrndset_new(win, from_old(&tmp, c));
}
extern void bkgrndset_new(const cchar_t*) NEW(bkgrndset);
void bkgrndset_old(const cchar_t* c) __asm__("_bkgrndset");
void bkgrndset_old(const cchar_t* c) {
  cchar_t tmp;
  bkgrndset_new(from_old(&tmp, c));
}

extern int wborder_set_new(WINDOW*, const cchar_t*, const cchar_t*, const cchar_t*, const cchar_t*, const cchar_t*,
                           const cchar_t*, const cchar_t*, const cchar_t*) NEW(wborder_set);
int wborder_set_old(WINDOW* win, const cchar_t* a, const cchar_t* b, const cchar_t* c, const cchar_t* d,
                    const cchar_t* e, const cchar_t* f, const cchar_t* g, const cchar_t* h) __asm__("_wborder_set");
int wborder_set_old(WINDOW* win, const cchar_t* a, const cchar_t* b, const cchar_t* c, const cchar_t* d,
                    const cchar_t* e, const cchar_t* f, const cchar_t* g, const cchar_t* h) {
  cchar_t t[8];
  return wborder_set_new(win, from_old(&t[0], a), from_old(&t[1], b), from_old(&t[2], c), from_old(&t[3], d),
                         from_old(&t[4], e), from_old(&t[5], f), from_old(&t[6], g), from_old(&t[7], h));
}
extern int border_set_new(const cchar_t*, const cchar_t*, const cchar_t*, const cchar_t*, const cchar_t*,
                          const cchar_t*, const cchar_t*, const cchar_t*) NEW(border_set);
int border_set_old(const cchar_t* a, const cchar_t* b, const cchar_t* c, const cchar_t* d, const cchar_t* e,
                   const cchar_t* f, const cchar_t* g, const cchar_t* h) __asm__("_border_set");
int border_set_old(const cchar_t* a, const cchar_t* b, const cchar_t* c, const cchar_t* d, const cchar_t* e,
                   const cchar_t* f, const cchar_t* g, const cchar_t* h) {
  cchar_t t[8];
  return border_set_new(from_old(&t[0], a), from_old(&t[1], b), from_old(&t[2], c), from_old(&t[3], d),
                        from_old(&t[4], e), from_old(&t[5], f), from_old(&t[6], g), from_old(&t[7], h));
}
extern int box_set_new(WINDOW*, const cchar_t*, const cchar_t*) NEW(box_set);
int box_set_old(WINDOW* win, const cchar_t* v, const cchar_t* h) __asm__("_box_set");
int box_set_old(WINDOW* win, const cchar_t* v, const cchar_t* h) {
  cchar_t t[2];
  return box_set_new(win, from_old(&t[0], v), from_old(&t[1], h));
}
