//--- copyfile-state.c
/* The state of copyfile(3): what copyfile_state_get returns before and after a copy, copyfile_state_set, the progress
   callback, and the clone flags. The expected output is what macOS 27 prints. A copy instead of a clone is all right with
   COPYFILE_CLONE, so the program prints no difference there. */
#include <copyfile.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int calls, last_stage;
static off_t seen;

static int progress(int what, int stage, copyfile_state_t s, const char* src, const char* dst, void* ctx) {
  if (what != COPYFILE_COPY_DATA)
    return COPYFILE_CONTINUE;
  calls++;
  last_stage = stage;
  copyfile_state_get(s, COPYFILE_STATE_COPIED, &seen);
  return *(int*)ctx;
}

static void show(copyfile_state_t s, const char* when) {
  int in = -7, out = -7, r1, r2, r3, r4, r5;
  char *from = NULL, *to = NULL;
  off_t copied = -7;

  r1 = copyfile_state_get(s, COPYFILE_STATE_SRC_FD, &in);
  r2 = copyfile_state_get(s, COPYFILE_STATE_DST_FD, &out);
  r3 = copyfile_state_get(s, COPYFILE_STATE_SRC_FILENAME, &from);
  r4 = copyfile_state_get(s, COPYFILE_STATE_DST_FILENAME, &to);
  r5 = copyfile_state_get(s, COPYFILE_STATE_COPIED, &copied);
  printf("%s: %d%d%d%d%d src %s %s dst %s %s copied %lld\n", when, r1, r2, r3, r4, r5, in >= 0 ? "open" : in == -2 ? "-2" : "other",
         from ? strrchr(from, '/') : "none", out >= 0 ? "open" : out == -2 ? "-2" : "other", to ? strrchr(to, '/') : "none",
         (long long)copied);
}

int main(void) {
  char dir[] = "/tmp/copyfile-state.XXXXXX", a[64], b[64], *big = malloc(300000);
  copyfile_state_t s;
  int in, out, rc, answer = COPYFILE_CONTINUE;
  uint32_t v = 77;
  struct stat st;

  if (!mkdtemp(dir))
    return 1;
  snprintf(a, sizeof a, "%s/a", dir);
  snprintf(b, sizeof b, "%s/b", dir);
  memset(big, 'x', 300000);
  in = open(a, O_RDWR | O_CREAT, 0644);
  write(in, big, 300000);
  lseek(in, 0, SEEK_SET);

  s = copyfile_state_alloc();
  show(s, "new state");
  errno = 0;
  rc = copyfile_state_get(s, 1000, &v);
  printf("unknown item: %d %d\n", rc, errno);
  errno = 0;
  rc = copyfile_state_set(s, 1000, &v);
  printf("set unknown item: %d %d\n", rc, errno);
  rc = copyfile(a, b, s, COPYFILE_DATA);
  printf("copyfile: %d\n", rc);
  show(s, "after copyfile");
  copyfile_state_free(s);

  s = copyfile_state_alloc();
  out = open(b, O_RDWR | O_TRUNC);
  copyfile_state_set(s, COPYFILE_STATE_STATUS_CB, (void*)progress);
  copyfile_state_set(s, COPYFILE_STATE_STATUS_CTX, &answer);
  rc = fcopyfile(in, out, s, COPYFILE_DATA);
  printf("fcopyfile: %d, callback %s, stage %d, seen %d\n", rc, calls ? "called" : "not called", last_stage, seen > 0);
  show(s, "after fcopyfile");
  lseek(in, 0, SEEK_SET);
  answer = COPYFILE_QUIT;
  errno = 0;
  rc = fcopyfile(in, out, s, COPYFILE_DATA);
  printf("quit in the callback: %d %d\n", rc, errno);
  copyfile_state_free(s);
  close(in);
  close(out);

  /* The names have to be arguments, those of the state do not count. */
  s = copyfile_state_alloc();
  unlink(b);
  copyfile_state_set(s, COPYFILE_STATE_SRC_FILENAME, a);
  copyfile_state_set(s, COPYFILE_STATE_DST_FILENAME, b);
  rc = copyfile(NULL, NULL, s, COPYFILE_DATA);
  printf("names of the state: %d size %lld\n", rc, stat(b, &st) ? -1LL : (long long)st.st_size);
  copyfile_state_free(s);

  errno = 0;
  rc = copyfile(a, b, NULL, COPYFILE_CLONE);
  printf("clone onto a file: %d %d\n", rc, errno);
  unlink(b);
  rc = copyfile(a, b, NULL, COPYFILE_CLONE);
  printf("clone: %d size %lld mode %o\n", rc, stat(b, &st) ? -1LL : (long long)st.st_size, st.st_mode & 0777);
  unlink(b);
  chmod(a, 0600);
  rc = copyfile(a, b, NULL, COPYFILE_DATA | COPYFILE_MOVE);
  printf("move: %d source %s size %lld\n", rc, access(a, F_OK) ? "gone" : "there", stat(b, &st) ? -1LL : (long long)st.st_size);
  unlink(a);
  unlink(b);
  rmdir(dir);
  return 0;
}
//--- copyfile-state.expected
new state: 00000 src -2 none dst -2 none copied 0
unknown item: -1 22
set unknown item: -1 22
copyfile: 0
after copyfile: 00000 src open /a dst open /b copied 300000
fcopyfile: 0, callback called, stage 4, seen 1
after fcopyfile: 00000 src open none dst open none copied 300000
quit in the callback: -1 89
names of the state: -1 size -1
clone onto a file: 0 0
clone: 0 size 300000 mode 644
move: 0 source gone size 300000
