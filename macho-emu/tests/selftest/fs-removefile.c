// removefile (libc/removefile.c): files and trees, the callbacks, cancel and the secure flags. The exit code is the
// number of the first failed check.
#include <errno.h>
#include <fcntl.h>
#include <fts.h>
#include <removefile.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// Older SDKs lack these.
extern int removefileat(int, const char*, removefile_state_t, removefile_flags_t);
#define SECURE_3_PASS (1 << 5)
#define SECURE_1_PASS_ZERO (1 << 6)

static int n;
#define CHECK(c)                                                                   \
  do {                                                                             \
    n++;                                                                           \
    if (!(c)) {                                                                    \
      fprintf(stderr, "check %d failed, line %d, errno %d: %s\n", n, __LINE__, errno, seen); \
      return n;                                                                    \
    }                                                                              \
  } while (0)

static char seen[1024];
static int answer, errors, last_errno;
static const char* stop_at;

static const char* base(const char* p) {
  const char* s = strrchr(p, '/');
  return s ? s + 1 : p;
}

static int confirm(removefile_state_t s, const char* path, void* ctx) {
  FTSENT* e = NULL;
  strcat(seen, "?");
  strcat(seen, base(path));
  if (ctx != (void*)seen)
    return REMOVEFILE_STOP;
  return stop_at && !strcmp(base(path), stop_at) ? answer : REMOVEFILE_PROCEED;
}

static int status(removefile_state_t s, const char* path, void* ctx) {
  strcat(seen, "-");
  strcat(seen, base(path));
  return REMOVEFILE_PROCEED;
}

static int failed(removefile_state_t s, const char* path, void* ctx) {
  errors++;
  removefile_state_get(s, 5 /* REMOVEFILE_STATE_ERRNO */, &last_errno);
  return answer;
}

static int cancel(removefile_state_t s, const char* path, void* ctx) {
  removefile_cancel(s);
  return REMOVEFILE_PROCEED;
}

static int exists(const char* p) {
  struct stat st;
  return lstat(p, &st) == 0;
}

static int put(const char* p) {
  int fd = open(p, O_CREAT | O_WRONLY, 0644);
  return fd >= 0 && write(fd, "secret", 6) == 6 && close(fd) == 0;
}

static int tree(void) {
  return mkdir("t", 0755) == 0 && put("t/a") && mkdir("t/d", 0755) == 0 && put("t/d/b") && symlink("../keep", "t/d/l") == 0;
}

int main(void) {
  char top[64], cwd[1024];

  snprintf(top, sizeof top, "/tmp/emu-fs-rm-%d", (int)getpid());
  CHECK(mkdir(top, 0755) == 0 && getcwd(cwd, sizeof cwd) && chdir(top) == 0 && mkdir("keep", 0755) == 0 && put("keep/k"));

  CHECK(removefile("none", NULL, 0) == -1 && errno == ENOENT);
  CHECK(removefile(NULL, NULL, 0) == -1 && errno == EINVAL);
  CHECK(put("f") && removefile("f", NULL, 0) == 0 && !exists("f"));
  CHECK(tree() && removefile("t", NULL, 0) == -1 && errno == ENOTEMPTY);
  CHECK(removefile("t", NULL, REMOVEFILE_RECURSIVE) == 0 && !exists("t") && exists("keep/k"));
  CHECK(tree() && removefile("t", NULL, REMOVEFILE_RECURSIVE | REMOVEFILE_KEEP_PARENT) == 0 && exists("t") && !exists("t/a") && !exists("t/d"));
  CHECK(removefile("t", NULL, 0) == 0 && !exists("t"));
  CHECK(tree() && removefileat(open(".", O_RDONLY), "t", NULL, REMOVEFILE_RECURSIVE) == 0 && !exists("t"));
  CHECK(removefileat(1000, "t", NULL, 0) == -1 && errno == EBADF);

  removefile_state_t s = removefile_state_alloc();
  CHECK(s);
  CHECK(removefile_state_set(s, REMOVEFILE_STATE_CONFIRM_CALLBACK, (void*)confirm) == 0);
  CHECK(removefile_state_set(s, REMOVEFILE_STATE_CONFIRM_CONTEXT, seen) == 0);
  CHECK(removefile_state_set(s, REMOVEFILE_STATE_STATUS_CALLBACK, (void*)status) == 0);
  removefile_callback_t got = NULL;
  CHECK(removefile_state_get(s, REMOVEFILE_STATE_CONFIRM_CALLBACK, &got) == 0 && got == confirm);
  CHECK(removefile_state_set(s, 99, s) == -1 && errno == EINVAL);
  seen[0] = 0;
  CHECK(put("f") && removefile("f", s, 0) == 0 && !strcmp(seen, "?f-f"));
  seen[0] = 0;
  stop_at = "d";
  answer = REMOVEFILE_SKIP;
  CHECK(tree() && removefile("t", s, REMOVEFILE_RECURSIVE) == -1 && errno == ENOTEMPTY && exists("t/d/b") && !exists("t/a"));
  CHECK(removefile("t", NULL, REMOVEFILE_RECURSIVE) == 0);
  answer = REMOVEFILE_STOP;
  CHECK(tree() && removefile("t", s, REMOVEFILE_RECURSIVE) == -1 && errno == ECANCELED && exists("t/d/b"));
  stop_at = NULL;

  // The error callback: a directory that cannot be changed.
  if (geteuid() != 0) {
    CHECK(chmod("t/d", 0500) == 0);
    CHECK(removefile_state_set(s, REMOVEFILE_STATE_ERROR_CALLBACK, (void*)failed) == 0);
    answer = REMOVEFILE_PROCEED;
    CHECK(removefile("t", s, REMOVEFILE_RECURSIVE) == 0 && errors >= 2 && exists("t/d/b"));
    errors = 0;
    answer = REMOVEFILE_STOP;
    CHECK(removefile("t", s, REMOVEFILE_RECURSIVE) == -1 && errno == EACCES && errors == 1 && last_errno == EACCES);
    CHECK(removefile("t", NULL, REMOVEFILE_RECURSIVE) == -1 && errno == EACCES);
    CHECK(chmod("t/d", 0755) == 0);
  }
  CHECK(removefile_state_set(s, REMOVEFILE_STATE_CONFIRM_CALLBACK, (void*)cancel) == 0);
  CHECK(removefile("t", s, REMOVEFILE_RECURSIVE) == -1 && errno == ECANCELED && exists("t"));
  CHECK(removefile_state_free(s) == 0);
  CHECK(removefile("t", NULL, REMOVEFILE_RECURSIVE) == 0);

  // Secure removal overwrites a file with one link: the other name of a file with two links keeps the data.
  char buf[8] = "";
  CHECK(put("f") && link("f", "g") == 0 && removefile("f", NULL, SECURE_1_PASS_ZERO) == 0);
  int fd = open("g", O_RDONLY);
  CHECK(fd >= 0 && read(fd, buf, 6) == 6 && !memcmp(buf, "secret", 6));
  // With the file open, the overwritten data can be read.
  CHECK(removefile("g", NULL, SECURE_1_PASS_ZERO) == 0 && lseek(fd, 0, SEEK_SET) == 0);
  CHECK(read(fd, buf, 6) == 6 && !memcmp(buf, "\0\0\0\0\0\0", 6) && close(fd) == 0);
  CHECK(put("f") && (fd = open("f", O_RDONLY)) >= 0 && removefile("f", NULL, SECURE_3_PASS) == 0);
  CHECK(read(fd, buf, 6) == 6 && memcmp(buf, "secret", 6) && close(fd) == 0);

  CHECK(removefile("keep", NULL, REMOVEFILE_RECURSIVE) == 0 && chdir(cwd) == 0 && rmdir(top) == 0);
  return 0;
}
