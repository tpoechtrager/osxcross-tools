// A program that links /usr/lib/libncurses.5.4.dylib and, where the SDK has their stubs, libpanel, libmenu and
// libform (OPTLIBS=ncurses): it runs a screen on a pseudo-terminal and reads back what arrives on the other side,
// reads the terminfo database of the host and one in the layout of macOS, and uses wide characters. SDKs without
// curses.h get declarations here. The exit code is the number of the first failed check.
#include <fcntl.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wchar.h>

#if __has_include(<curses.h>)
#define _XOPEN_SOURCE_EXTENDED 1
#define NCURSES_WIDECHAR 1
#include <curses.h>
#include <term.h>
#define HAVE_HEADERS 1
#ifdef HAVE_PANEL
#include <panel.h>
#endif
#ifdef HAVE_MENU
#include <menu.h>
#endif
#ifdef HAVE_FORM
#include <form.h>
#endif
#else
typedef void WINDOW, SCREEN, PANEL, MENU, ITEM, FORM, FIELD;
extern SCREEN* newterm(const char*, FILE*, FILE*);
extern int endwin(void);
extern void delscreen(SCREEN*);
extern WINDOW* newwin(int, int, int, int);
extern int waddnstr(WINDOW*, const char*, int);
extern int wmove(WINDOW*, int, int);
extern int winnstr(WINDOW*, char*, int);
extern int wrefresh(WINDOW*);
extern int delwin(WINDOW*);
extern int setupterm(const char*, int, int*);
extern char* tigetstr(const char*);
extern PANEL* new_panel(WINDOW*);
extern void update_panels(void);
extern int del_panel(PANEL*);
extern ITEM* new_item(const char*, const char*);
extern MENU* new_menu(ITEM**);
extern int post_menu(MENU*);
extern int unpost_menu(MENU*);
extern int free_menu(MENU*);
extern int free_item(ITEM*);
extern FIELD* new_field(int, int, int, int, int, int);
extern FORM* new_form(FIELD**);
extern int post_form(FORM*);
extern int unpost_form(FORM*);
extern int free_form(FORM*);
extern int free_field(FIELD*);
#endif

static int n;
#define CHECK(c)   \
  do {             \
    n++;           \
    if (!(c))      \
      return n;    \
  } while (0)

static char seen[65536];
static size_t seenLen;

// What the screen wrote to the terminal so far.
static void drain(int master) {
  ssize_t r;

  usleep(100000);
  while (seenLen < sizeof seen - 1 && (r = read(master, seen + seenLen, sizeof seen - 1 - seenLen)) > 0)
    seenLen += r;
  seen[seenLen] = 0;
}

// The host's entry of xterm under another name in a directory of macOS's layout ("78" for x).
static int hex_database(void) {
  static const char* const from[] = {"/usr/share/terminfo/x/xterm", "/lib/terminfo/x/xterm",
                                     "/etc/terminfo/x/xterm", "/usr/share/terminfo/78/xterm"};
  char buf[8192];
  ssize_t len = -1;

  for (int i = 0; i < 4 && len <= 0; i++) {
    int fd = open(from[i], O_RDONLY);

    if (fd >= 0) {
      len = read(fd, buf, sizeof buf);
      close(fd);
    }
  }
  if (len <= 0)
    return 0;
  mkdir("optlib-terminfo", 0755);
  mkdir("optlib-terminfo/78", 0755);
  int fd = open("optlib-terminfo/78/xterm-hexdir", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  int ok = fd >= 0 && write(fd, buf, len) == len;
  close(fd);
  return ok;
}

int main(void) {
  setlocale(LC_ALL, "en_US.UTF-8");
  unsetenv("LINES");
  unsetenv("COLUMNS");

  int master = posix_openpt(O_RDWR | O_NOCTTY);
  CHECK(master >= 0 && !grantpt(master) && !unlockpt(master));
  int slave = open(ptsname(master), O_RDWR | O_NOCTTY);
  CHECK(slave >= 0);
  fcntl(master, F_SETFL, O_NONBLOCK);
  FILE *out = fdopen(slave, "w"), *in = fdopen(dup(slave), "r");
  CHECK(out && in);

  SCREEN* sc = newterm("xterm", out, in);
  CHECK(sc);
  WINDOW* w = newwin(5, 30, 1, 1);
  CHECK(w);
  wmove(w, 1, 2);
  waddnstr(w, "Hello from curses", -1);
  CHECK(wrefresh(w) == 0);
  char back[32] = "";
  wmove(w, 1, 2);
  winnstr(w, back, 17);
  CHECK(!strcmp(back, "Hello from curses"));
  drain(master);
  CHECK(strstr(seen, "Hello from curses") || (strstr(seen, "Hello") && strstr(seen, "curses")));

#ifdef HAVE_HEADERS
  // Wide characters: a cchar_t through setcchar, wadd_wch, win_wch and getcchar.
  cchar_t c, c2;
  wchar_t wc[CCHARW_MAX] = {0x20ac, 0};
  CHECK(setcchar(&c, wc, A_BOLD, 0, 0) == OK);
  wmove(w, 2, 2);
  CHECK(wadd_wch(w, &c) == OK);
  wmove(w, 2, 2);
  CHECK(win_wch(w, &c2) == OK);
  wchar_t got[CCHARW_MAX];
  attr_t at;
  short pair;
  CHECK(getcchar(&c2, got, &at, &pair, 0) == OK && got[0] == 0x20ac && (at & A_BOLD));
  wmove(w, 2, 3);
  CHECK(waddwstr(w, L" \x00fc\x4e2d") == OK);
  CHECK(wrefresh(w) == 0);
  seenLen = 0;
  drain(master);
  CHECK(strstr(seen, "\xe2\x82\xac") && strstr(seen, "\xc3\xbc") && strstr(seen, "\xe4\xb8\xad"));
#endif

#ifdef HAVE_PANEL
  PANEL* p = new_panel(w);
  CHECK(p);
  update_panels();
  del_panel(p);
#endif
#ifdef HAVE_MENU
  ITEM* items[] = {new_item("one", "first"), new_item("two", "second"), 0};
  CHECK(items[0] && items[1]);
  MENU* m = new_menu(items);
  CHECK(m && post_menu(m) == 0 && unpost_menu(m) == 0);
  free_menu(m);
  free_item(items[0]);
  free_item(items[1]);
#endif
#ifdef HAVE_FORM
  FIELD* fields[] = {new_field(1, 10, 1, 1, 0, 0), 0};
  CHECK(fields[0]);
  FORM* f = new_form(fields);
  CHECK(f && post_form(f) == 0 && unpost_form(f) == 0);
  free_form(f);
  free_field(fields[0]);
#endif
  delwin(w);
  endwin();
  delscreen(sc);

  // The terminfo database: the host's "linux" entry is not one of the built-in ones.
  int err = 0;
  if (!access("/usr/share/terminfo/l/linux", R_OK) || !access("/usr/share/terminfo/6c/linux", R_OK))
    CHECK(setupterm("linux", 1, &err) == 0 && tigetstr("cup"));
  CHECK(setupterm("vt100", 1, &err) == 0 && tigetstr("cup"));
  if (hex_database()) {
    setenv("TERMINFO", "optlib-terminfo", 1);
    CHECK(setupterm("xterm-hexdir", 1, &err) == 0 && tigetstr("cup"));
    unlink("optlib-terminfo/78/xterm-hexdir");
    rmdir("optlib-terminfo/78");
    rmdir("optlib-terminfo");
  }
  return 0;
}
