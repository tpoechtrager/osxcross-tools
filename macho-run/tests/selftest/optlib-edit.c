// A program that links /usr/lib/libedit.3.dylib (OPTLIBS=edit): lines typed on a pseudo-terminal are edited through
// the readline interface and through el_gets, and the history goes to a file and back. SDKs without the headers get
// declarations here. The exit code is the number of the first failed check.
#include <fcntl.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#if __has_include(<histedit.h>)
#include <histedit.h>
#include <editline/readline.h>
#else
typedef struct editline EditLine;
extern EditLine* el_init(const char*, FILE*, FILE*, FILE*);
extern int el_set(EditLine*, int, ...);
extern const char* el_gets(EditLine*, int*);
extern void el_end(EditLine*);
#define EL_PROMPT 0
#define EL_EDITOR 2
extern FILE *rl_instream, *rl_outstream;
extern char* readline(const char*);
extern int add_history(const char*);
extern int write_history(const char*);
extern int read_history(const char*);
extern void clear_history(void);
typedef struct {
  const char* line;
  void* data;
} HIST_ENTRY;
extern HIST_ENTRY* history_get(int);
extern int history_length;
#endif

static int n;
#define CHECK(c)   \
  do {             \
    n++;           \
    if (!(c))      \
      return n;    \
  } while (0)

static int master;

static void type(const char* keys) {
  if (write(master, keys, strlen(keys)) != (ssize_t)strlen(keys))
    exit(99);
}

static void drain(void) {
  char buf[4096];

  while (read(master, buf, sizeof buf) > 0) {
  }
}

static char* prompt(EditLine* el) {
  (void)el;
  return "> ";
}

int main(void) {
  setlocale(LC_ALL, "en_US.UTF-8");
  setenv("TERM", "xterm", 1);
  unsetenv("EDITRC");
  setenv("HOME", "/nonexistent", 1);

  master = posix_openpt(O_RDWR | O_NOCTTY);
  CHECK(master >= 0 && !grantpt(master) && !unlockpt(master));
  int slave = open(ptsname(master), O_RDWR | O_NOCTTY);
  CHECK(slave >= 0);
  // Raw from the start: keys that are typed before the library reads must not go through the line discipline.
  struct termios t;
  CHECK(!tcgetattr(slave, &t));
  cfmakeraw(&t);
  t.c_lflag |= ECHO; // libedit does not edit on a terminal without echo
  CHECK(!tcsetattr(slave, TCSANOW, &t));
  fcntl(master, F_SETFL, O_NONBLOCK);
  FILE *in = fdopen(slave, "r"), *out = fdopen(dup(slave), "w");
  CHECK(in && out);

  rl_instream = in;
  rl_outstream = out;
  type("hellp\x7fo\n");
  char* line = readline("$ ");
  CHECK(line && !strcmp(line, "hello"));
  add_history(line);
  free(line);
  drain();
  // Cursor left three times, then an insertion; a UTF-8 character.
  type("wrld\x1b[D\x1b[D\x1b[Do\x05 \xc3\xbc\n");
  line = readline("$ ");
  CHECK(line && !strcmp(line, "world \xc3\xbc"));
  add_history(line);
  free(line);
  drain();
  // The previous line from the history (cursor up).
  type("\x1b[A\x1b[A\n");
  line = readline("$ ");
  CHECK(line && !strcmp(line, "hello"));
  free(line);
  drain();

  CHECK(write_history("optlib-history") == 0);
  clear_history();
  CHECK(read_history("optlib-history") == 0);
  CHECK(history_length == 2);
  HIST_ENTRY* e = history_get(2);
  CHECK(e && !strcmp(e->line, "world \xc3\xbc"));
  unlink("optlib-history");

  EditLine* el = el_init("optlib-edit", in, out, out);
  CHECK(el);
  el_set(el, EL_PROMPT, prompt);
  el_set(el, EL_EDITOR, "emacs");
  type("abc\x01X\n");
  int len = 0;
  const char* got = el_gets(el, &len);
  CHECK(got && len == 5 && !memcmp(got, "Xabc\n", 5));
  el_end(el);
  return 0;
}
