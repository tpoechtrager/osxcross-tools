// getopt_long and getopt_long_only: permutation of the arguments, abbreviations, arguments of long options,
// flags, "--", the '+' and '-' prefixes, errors and their messages. The expected output is getopt-long.expected
// (printed by this program on macOS 26).
#include <getopt.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int verbose_flag;
static const struct option lo[] = {
    {"verbose", no_argument, &verbose_flag, 1}, {"file", required_argument, 0, 'f'},
    {"debug", no_argument, 0, 'd'},             {"depth", required_argument, 0, 'D'},
    {"opt", optional_argument, 0, 'o'},         {"quiet", no_argument, 0, 'q'},
    {"qux", no_argument, 0, 'x'},               {0, 0, 0, 0}};

static int messages; /* opterr of the runs */

static void run(const char* label, int only, const char* shortopts, const char* a0, ...) {
  char* argv[16];
  int argc = 0, c, idx;
  __builtin_va_list ap;
  const char* s;

  argv[argc++] = (char*)"prog";
  if (a0) {
    argv[argc++] = (char*)a0;
    __builtin_va_start(ap, a0);
    while ((s = __builtin_va_arg(ap, const char*)))
      argv[argc++] = (char*)s;
    __builtin_va_end(ap);
  }
  argv[argc] = 0;

  verbose_flag = 0;
  opterr = messages;
  optind = 1;
  optreset = 1;
  printf("%s:", label);
  for (;;) {
    idx = -7;
    c = only ? getopt_long_only(argc, argv, shortopts, lo, &idx) : getopt_long(argc, argv, shortopts, lo, &idx);
    if (c == -1)
      break;
    printf(" [%d '%c' arg=%s idx=%d optopt=%d]", c, c >= 32 && c < 127 ? c : '.', optarg ? optarg : "null", idx, optopt);
  }
  printf(" optind=%d flag=%d rest:", optind, verbose_flag);
  for (c = optind; c < argc; c++)
    printf(" %s", argv[c]);
  printf("\n");
}

int main(void) {
  run("short", 0, "abf:", "-a", "-bf", "x", "y", 0);
  run("permute", 0, "ab", "one", "-a", "two", "-b", "three", 0);
  run("long", 0, "", "--verbose", "--file=a", "--file", "b", "rest", 0);
  run("abbrev", 0, "", "--verb", "--fi", "z", "--dep=3", "--de", 0);
  run("ambig", 0, "", "--qu", "--q", 0);
  run("exact", 0, "", "--qux", "--quiet", 0);
  run("optional", 0, "", "--opt", "--opt=v", "--opt", "w", 0);
  run("noarg", 0, "", "--debug=1", 0);
  run("missing", 0, "", "--file", 0);
  run("unknown", 0, "ab", "--nope", "-c", "-a", 0);
  run("dashdash", 0, "ab", "-a", "--", "-b", "x", 0);
  run("plus", 0, "+ab", "-a", "x", "-b", 0);
  run("minus", 0, "-ab", "x", "-a", "y", "--debug", 0);
  run("colon", 0, ":f:", "-f", 0);
  run("colon2", 0, ":f:", "-x", 0);
  run("only", 1, "ab", "-verbose", "-file=q", "-a", "-b", "-d", 0);
  run("only-short", 1, "dab", "-d", "-ab", 0);
  run("dash", 0, "a", "-", "-a", 0);
  run("empty", 0, "a", 0);
  /* The messages on stderr, without the program name in front; -W and getopt. */
  FILE* err = tmpfile();
  int saved = dup(2);
  dup2(fileno(err), 2);
  messages = 1;
  run("msg", 0, "ab:W;", "-z", "-:", "--nope=1", "--debug=1", "--q", "--=1", "-b", 0);
  run("msg-only", 1, "ab:", "-nope", "-z", "-debug=1", "-qu", "-file", 0);
  run("msg-short-only", 0, "ab:", "-nope", 0);
  run("msg-long", 0, "ab:", "--file", 0);
  run("W", 0, "W;", "-Wquiet", "-W", "file=x", "-Wnope", "-Wdebug=1", "-Wfile", 0);
  run("W-last", 0, "W;", "-W", 0);
  char p0[] = "dir/name", z[] = "-z", b[] = "-b";
  char* av[] = {p0, z, b, 0};
  opterr = 1;
  optind = 1;
  optreset = 1;
  for (int i = 0; i < 2; i++) {
    int c = getopt(3, av, "ab:");
    printf("getopt: %d optopt=%d optind=%d\n", c, optopt, optind);
  }
  dup2(saved, 2);
  rewind(err);
  char line[256];
  while (fgets(line, sizeof line, err)) {
    const char* m = strstr(line, ": ");
    printf("stderr %.*s| %s", !strncmp(line, "dir/name:", 9) ? 9 : 0, line, m ? m + 2 : line);
  }
  return 0;
}
