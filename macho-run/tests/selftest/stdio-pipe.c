// stdio on pipes and on commands: short reads, buffering, streams that cannot seek, popen and pclose.
// Exit 0 when all checks pass, else 1; stderr names the first check that failed.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(c)                                                  \
  do {                                                            \
    if (!(c)) {                                                   \
      fprintf(stderr, "stdio-pipe: line %d: %s\n", __LINE__, #c); \
      return 1;                                                   \
    }                                                             \
  } while (0)

static char path[96];

static long slurp(const char* p, char* buf, size_t size) {
  int fd = open(p, O_RDONLY);
  long n;

  if (fd < 0)
    return -1;
  n = read(fd, buf, size);
  close(fd);
  return n;
}

static long now_ms(void) {
  struct timeval tv;

  gettimeofday(&tv, NULL);
  return tv.tv_sec * 1000L + tv.tv_usec / 1000;
}

static int pipes(void) {
  int fds[2];
  char buf[64];
  FILE *r, *w;

  CHECK(pipe(fds) == 0);
  r = fdopen(fds[0], "r");
  w = fdopen(fds[1], "w");
  CHECK(r && w);
  CHECK(fputs("ab\ncd", w) >= 0 && fclose(w) == 0);
  CHECK(fgets(buf, sizeof buf, r) && !strcmp(buf, "ab\n"));
  CHECK(fgetc(r) == 'c' && ungetc('C', r) == 'C' && fgetc(r) == 'C' && fgetc(r) == 'd');
  CHECK(fgetc(r) == EOF && feof(r));
  CHECK(fclose(r) == 0);

  // a read that wants more than the writer sent returns what there is once the writer has closed
  CHECK(pipe(fds) == 0);
  r = fdopen(fds[0], "r");
  w = fdopen(fds[1], "w");
  CHECK(r && w);
  CHECK(fwrite("12345", 1, 5, w) == 5 && fflush(w) == 0);
  CHECK(fread(buf, 1, 5, r) == 5 && !memcmp(buf, "12345", 5));
  CHECK(fputs("678", w) >= 0 && fclose(w) == 0);
  CHECK(fread(buf, 1, 50, r) == 3 && feof(r) && !memcmp(buf, "678", 3));
  CHECK(fclose(r) == 0);

  // a stream that cannot seek
  CHECK(pipe(fds) == 0);
  r = fdopen(fds[0], "r");
  w = fdopen(fds[1], "w");
  CHECK(r && w);
  errno = 0;
  CHECK(fseek(r, 0, SEEK_SET) == -1 && errno == ESPIPE);
  CHECK(ftell(r) == -1 && errno == ESPIPE);
  CHECK(fputs("x\n", w) >= 0 && fflush(w) == 0);
  CHECK(fgetc(r) == 'x' && fseek(r, 0, SEEK_CUR) == -1); // the failed seek keeps the buffer
  CHECK(fgetc(r) == '\n');
  CHECK(fclose(w) == 0 && fclose(r) == 0);

  // buffering: unbuffered and line buffered writers
  CHECK(pipe(fds) == 0);
  w = fdopen(fds[1], "w");
  CHECK(w && setvbuf(w, NULL, _IONBF, 0) == 0);
  CHECK(fputs("abc", w) >= 0);
  CHECK(read(fds[0], buf, sizeof buf) == 3); // there at once
  CHECK(setvbuf(w, NULL, _IOLBF, 0) == 0);
  CHECK(fputs("de", w) >= 0 && fputs("f\n", w) >= 0);
  CHECK(read(fds[0], buf, sizeof buf) == 4 && !memcmp(buf, "def\n", 4)); // one write
  CHECK(fclose(w) == 0);
  CHECK(read(fds[0], buf, sizeof buf) == 0);
  close(fds[0]);
  return 0;
}

static int commands(void) {
  char buf[128];
  FILE *p, *q;
  int status;
  long t0;

  p = popen("echo hello", "r");
  CHECK(p && fgets(buf, sizeof buf, p) && !strcmp(buf, "hello\n"));
  CHECK(fgetc(p) == EOF);
  CHECK(pclose(p) == 0);

  p = popen("exit 3", "r");
  CHECK(p);
  status = pclose(p);
  CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 3);

  snprintf(buf, sizeof buf, "cat > %s", path);
  p = popen(buf, "w");
  CHECK(p && fputs("through cat\n", p) >= 0);
  CHECK(pclose(p) == 0);
  CHECK(slurp(path, buf, sizeof buf) == 12 && !memcmp(buf, "through cat\n", 12));

  CHECK(!popen("true", "x") && errno == EINVAL);
  CHECK(!popen("true", "") && errno == EINVAL);

  // the command of a second popen does not hold the pipe of the first one open
  snprintf(buf, sizeof buf, "cat > %s", path);
  p = popen(buf, "w");
  q = popen("sleep 2; echo done", "r");
  CHECK(p && q);
  CHECK(fputs("first\n", p) >= 0);
  t0 = now_ms();
  CHECK(pclose(p) == 0);
  CHECK(now_ms() - t0 < 1500); // else cat waited for the sleep
  CHECK(slurp(path, buf, sizeof buf) == 6);
  CHECK(fgets(buf, sizeof buf, q) && !strcmp(buf, "done\n"));
  CHECK(pclose(q) == 0);

  p = fopen(path, "r");
  CHECK(p);
  fclose(p);
  return 0;
}

int main(void) {
  int r;

  snprintf(path, sizeof path, "/tmp/macho-run-stdio-pipe-%d", (int)getpid());
  r = pipes();

  if (!r)
    r = commands();
  unlink(path);
  return r;
}
