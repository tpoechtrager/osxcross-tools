// syslog with LOG_PERROR writes "Mon dd hh:mm:ss  ident[pid] <Level>: message" to stderr as macOS 26 does; without
// it nothing is written. setlogmask, %m and the indented later lines of a message. The exit code is the number of
// the first check that fails.
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/syslog.h>
#include <unistd.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

static int pipe_end[2];

// The next line of stderr behind the time stamp; "" when there is none.
static const char* line(void) {
  static char b[256];
  size_t len = 0;
  char ch;
  while (len + 1 < sizeof b && read(pipe_end[0], &ch, 1) == 1 && ch != '\n')
    b[len++] = ch;
  b[len] = 0;
  return len > 17 && b[0] != '\t' ? b + 17 : b;
}

static int is(const char* ident, const char* rest) {
  char want[256];
  if (ident)
    snprintf(want, sizeof want, "%s[%d] %s", ident, (int)getpid(), rest);
  else
    snprintf(want, sizeof want, "%s", rest);
  return !strcmp(line(), want);
}

int main(void) {
  CHECK(pipe(pipe_end) == 0 && dup2(pipe_end[1], 2) == 2);
  close(pipe_end[1]);
  syslog(LOG_ERR, "not opened");
  openlog("idx", LOG_PID, LOG_USER);
  syslog(LOG_ERR, "no copy");
  openlog("idx", LOG_PERROR, LOG_USER);
  errno = ENOENT;
  syslog(LOG_ERR, "a %s: %m, %%m", "b");
  CHECK(errno == ENOENT);
  syslog(LOG_DEBUG, "debug\n\n");
  syslog(LOG_INFO, "two\nlines");
  CHECK(setlogmask(LOG_UPTO(LOG_WARNING)) == 0xff);
  CHECK(setlogmask(0) == 0x1f);
  syslog(LOG_INFO, "masked");
  syslog(LOG_WARNING | LOG_DAEMON, "warning");
  closelog();
  syslog(LOG_ERR, "closed");
  openlog("", LOG_PERROR, 0);
  syslog(LOG_EMERG, "%d", 7);
  close(2);

  CHECK(is("idx", "<Error>: a b: No such file or directory, %m"));
  CHECK(is("idx", "<Debug>: debug"));
  CHECK(is("idx", "<Info>: two"));
  CHECK(is(0, "\tlines"));
  CHECK(is("idx", "<Warning>: warning"));
  CHECK(is("", "<Emergency>: 7"));
  CHECK(is(0, ""));
  return 0;
}
