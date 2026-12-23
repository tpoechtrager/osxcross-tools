// The <asl.h> calls within one process: messages in memory and the files a client writes to. The exit code is the
// number of the first check that fails.
#include <asl.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) { fprintf(stderr, "check %d failed (errno %d)\n", n, errno); return n; } } while (0)

static char text[4096];

static const char* drain(int fd) {
  ssize_t r = read(fd, text, sizeof text - 1);

  text[r > 0 ? r : 0] = 0;
  return text;
}

int main(void) {
  aslmsg m = asl_new(ASL_TYPE_MSG), q = asl_new(ASL_TYPE_QUERY);
  aslclient c;
  int fds[2], pid[2];
  char want[128];

  CHECK(m && q);
  CHECK(asl_set(m, "Color", "blue") == 0 && asl_set(m, "Shape", "round") == 0 && asl_set(m, "Color", "red") == 0);
  CHECK(!strcmp(asl_get(m, "Color"), "red") && asl_get(m, "Size") == 0);
  CHECK(!strcmp(asl_key(m, 0), "Color") && !strcmp(asl_key(m, 1), "Shape") && asl_key(m, 2) == 0);
  CHECK(asl_unset(m, "Color") == 0 && asl_get(m, "Color") == 0 && !strcmp(asl_key(m, 0), "Shape"));
  CHECK(asl_set(0, "a", "b") != 0);
  CHECK(asl_search(0, q) == 0);

  c = asl_open("tester", "daemon", 0);
  CHECK(c != 0);
  CHECK(asl_set_filter(c, ASL_FILTER_MASK_UPTO(ASL_LEVEL_ERR)) == ASL_FILTER_MASK_UPTO(ASL_LEVEL_NOTICE));
  CHECK(asl_log(c, 0, ASL_LEVEL_ERR, "goes nowhere") == 0);
  CHECK(pipe(fds) == 0 && pipe(pid) == 0);
  CHECK(asl_add_log_file(c, fds[1]) == 0);
  errno = ENOENT;
  CHECK(asl_log(c, m, ASL_LEVEL_DEBUG, "value %d%% %m\nnext", 7) == 0);
  drain(fds[0]);
  snprintf(want, sizeof want, " tester[%d] <Debug>: value 7%% No such file or directory\n\tnext\n", (int)getpid());
  CHECK(strstr(text, want) != 0);
#ifdef ASL_MSG_FMT_MSG // not in the iPhoneOS 4.2 SDK
  CHECK(asl_add_output_file(c, pid[1], "$Level $(Shape) $Sender $Facility $Message", "sec",
                            ASL_FILTER_MASK_UPTO(ASL_LEVEL_WARNING), ASL_ENCODE_NONE) == 0);
  CHECK(asl_log(c, m, ASL_LEVEL_WARNING, "w") == 0);
  CHECK(!strcmp(drain(pid[0]), "4 round tester daemon w\n"));
  drain(fds[0]);
  CHECK(asl_set(m, ASL_KEY_MSG, "sent") == 0 && asl_set(m, ASL_KEY_LEVEL, "2") == 0);
  CHECK(asl_send(c, m) == 0);
  CHECK(!strcmp(drain(pid[0]), "2 round tester daemon sent\n"));
  drain(fds[0]);
  CHECK(asl_remove_log_file(c, pid[1]) == 0 && asl_remove_log_file(c, pid[1]) != 0);
#endif
  CHECK(asl_remove_log_file(c, fds[1]) == 0);
  CHECK(asl_log(c, 0, ASL_LEVEL_ERR, "dropped") == 0);
  close(fds[1]);
  CHECK(*drain(fds[0]) == 0);
  asl_close(c);
  asl_free(m);
  asl_free(q);
  CHECK(asl_log(0, 0, ASL_LEVEL_NOTICE, "default client") == 0);
  return 0;
}
