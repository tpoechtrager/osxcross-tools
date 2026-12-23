/* readpassphrase and getpass on a terminal, for tests/tty-host.py: "secret" must not be echoed. */
#include <pwd.h>
#include <readpassphrase.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char** argv) {
  char buf[64];
  const char* p;

  if (argc > 1 && !strcmp(argv[1], "getpass"))
    p = getpass("Pass:");
  else
    p = readpassphrase("Pass:", buf, sizeof buf, RPP_ECHO_OFF | RPP_REQUIRE_TTY);
  if (!p || strcmp(p, "secret"))
    return 1;
  write(1, "ok\n", 3);
  return 0;
}
