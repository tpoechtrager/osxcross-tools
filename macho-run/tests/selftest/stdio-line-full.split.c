//--- stdio-line-full.c
/* A line that a full non-blocking pipe does not take: the call that writes it fails, and the text stays for the next flush.
   popen with "r+" in a program that has closed its standard input. The .expected file is the output on macOS 27. */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <wchar.h>

static int p[2];

static FILE* full(void) {
  static char block[4096];
  FILE* f;

  pipe(p);
  fcntl(p[0], F_SETFL, O_NONBLOCK);
  fcntl(p[1], F_SETFL, O_NONBLOCK);
  memset(block, 'x', sizeof block);
  while (write(p[1], block, sizeof block) > 0)
    ;
  while (write(p[1], block, 1) > 0)
    ;
  f = fdopen(p[1], "w");
  setvbuf(f, NULL, _IOLBF, 1024);
  return f;
}

/* Empties the pipe, closes the stream and prints what it still had. */
static void finish(FILE* f) {
  char text[4096];
  ssize_t n;

  while (read(p[0], text, sizeof text) > 0)
    ;
  printf("fclose %d\n", fclose(f));
  n = read(p[0], text, sizeof text);
  printf("%.*s", n > 0 ? (int)n : 0, text);
  close(p[0]);
}

static void result(const char* what, int r) {
  printf("%s: %d %s\n", what, r, r < 0 ? strerror(errno) : "");
}

int main(void) {
  char line[32] = "nothing\n";
  FILE* f;

  signal(SIGPIPE, SIG_IGN);
  f = full();
  result("fputs", fputs("line\n", f));
  result("ferror", ferror(f));
  result("fputs without a newline", fputs("ab", f));
  result("fwrite", (int)fwrite("12\n34", 1, 5, f));
  result("fprintf", fprintf(f, "%d\n", 7));
  finish(f);

  f = full();
  result("fputws", fputws(L"wide\n", f));
  result("fputwc", (int)fputwc(L'\n', f));
  finish(f);
  fflush(stdout);

  close(0);
  f = popen("cat", "r+");
  if (f) {
    fputs("echo\n", f);
    fflush(f);
    if (fcntl(fileno(f), F_GETFD) >= 0)
      fgets(line, sizeof line, f);
    printf("popen: %s", line);
    printf("pclose %d\n", pclose(f));
  }

  return 0;
}
//--- stdio-line-full.expected
fputs: -1 Resource temporarily unavailable
ferror: 1 
fputs without a newline: 2 
fwrite: 0 
fprintf: -1 Resource temporarily unavailable
fclose 0
line
ab12
7
fputws: -1 Resource temporarily unavailable
fputwc: -1 Resource temporarily unavailable
fclose 0
wide

popen: echo
pclose 0
