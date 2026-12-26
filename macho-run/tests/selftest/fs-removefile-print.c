// Prints what removefile (libc/file/removefile.c) returns and calls back, with REMOVEFILE_STOP, REMOVEFILE_SKIP and errors.
// The output is compared with that of macOS 26 (fs-removefile-print.expected). Every directory has one entry, or the
// order would depend on the file system.
#include <errno.h>
#include <fcntl.h>
#include <fts.h>
#include <removefile.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// Older SDKs lack it.
extern int removefileat(int, const char*, removefile_state_t, removefile_flags_t);

static const char* stop_name[3]; // confirm, status, error: the entry that gets the answer
static int answer[3];
static int cancel_at = -1; // the callback that calls removefile_cancel
static const char* top_path;

static const char* rel(const char* p) {
  size_t n = strlen(top_path);
  return !strncmp(p, top_path, n) && p[n] == '/' ? p + n + 1 : p;
}

static int callback(int which, removefile_state_t s, const char* path) {
  static const char* kind[] = {"confirm", "status", "error"};
  int e = -1;
  FTSENT* ent = NULL;
  removefile_state_get(s, 5 /* REMOVEFILE_STATE_ERRNO */, &e);
  printf("  %-7s %-10s", kind[which], rel(path));
  if (which == 2)
    printf(" errno %d", e);
  printf("\n");
  if (cancel_at == which && (!stop_name[which] || !strcmp(rel(path), stop_name[which])))
    removefile_cancel(s);
  return stop_name[which] && !strcmp(rel(path), stop_name[which]) ? answer[which] : REMOVEFILE_PROCEED;
}

static int confirm(removefile_state_t s, const char* path, void* ctx) { return callback(0, s, path); }
static int status(removefile_state_t s, const char* path, void* ctx) { return callback(1, s, path); }
static int failed(removefile_state_t s, const char* path, void* ctx) { return callback(2, s, path); }

static int exists(const char* p) {
  struct stat st;
  return lstat(p, &st) == 0;
}

static void put(const char* p) {
  int fd = open(p, O_CREAT | O_WRONLY, 0644);
  if (fd >= 0)
    close(fd);
}

static void cleanup(void) {
  chmod("t", 0755);
  chmod("t/d", 0755);
  chmod("t/d/e", 0755);
  unlink("t/d/e/f");
  rmdir("t/d/e");
  rmdir("t/d");
  rmdir("t");
  unlink("f");
}

static void tree(void) {
  cleanup();
  mkdir("t", 0755);
  mkdir("t/d", 0755);
  mkdir("t/d/e", 0755);
  put("t/d/e/f");
  put("f");
}

static void left(void) {
  const char* all[] = {"t", "t/d", "t/d/e", "t/d/e/f", "f"};
  printf("  left:");
  for (int i = 0; i < 5; i++)
    if (exists(all[i]))
      printf(" %s", all[i]);
  printf("\n");
}

static void report(removefile_state_t s, int rc) {
  int e = errno, serr = -1;
  printf("  rc %d", rc);
  if (rc)
    printf(" errno %d", e);
  if (s) {
    removefile_state_get(s, 5, &serr);
    printf(" state errno %d", serr);
  }
  printf("\n");
}

static removefile_state_t state(int callbacks) {
  removefile_state_t s = removefile_state_alloc();
  if (callbacks & 1)
    removefile_state_set(s, REMOVEFILE_STATE_CONFIRM_CALLBACK, (void*)confirm);
  if (callbacks & 2)
    removefile_state_set(s, REMOVEFILE_STATE_STATUS_CALLBACK, (void*)status);
  if (callbacks & 4)
    removefile_state_set(s, REMOVEFILE_STATE_ERROR_CALLBACK, (void*)failed);
  return s;
}

static void run(const char* label, const char* path, int callbacks, int flags) {
  printf("%s: %s %d %#x\n", label, path, callbacks, flags);
  removefile_state_t s = callbacks < 0 ? NULL : state(callbacks);
  errno = 0;
  int rc = removefile(path, s, flags);
  report(s, rc);
  left();
  if (s)
    removefile_state_free(s);
}

int main(void) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  char top[64], cwd[1024];
  snprintf(top, sizeof top, "/tmp/mrun-fs-rm-print-%d", (int)getpid());
  static char real[1024];
  if (mkdir(top, 0755) || !getcwd(cwd, sizeof cwd) || chdir(top) || !realpath(".", real))
    return 1;
  top_path = real; /* callbacks get resolved paths: /private/tmp on macOS */

  const char* names[] = {"t", "t/d", "t/d/e/f"};
  int answers[] = {REMOVEFILE_SKIP, REMOVEFILE_STOP};

  tree();
  run("all callbacks", "t", 7, REMOVEFILE_RECURSIVE);
  tree();
  run("keep parent", "t", 7, REMOVEFILE_RECURSIVE | REMOVEFILE_KEEP_PARENT);
  tree();
  run("plain file", "f", 7, 0);
  tree();
  run("plain file, recursive", "f", 7, REMOVEFILE_RECURSIVE);
  tree();
  run("plain file, keep parent", "f", 7, REMOVEFILE_KEEP_PARENT);
  tree();
  run("directory, not recursive", "t", 7, 0);
  tree();
  run("directory, not recursive, keep parent", "t", 7, REMOVEFILE_KEEP_PARENT);
  tree();
  run("directory, not recursive, no callbacks", "t", -1, 0);
  tree();
  unlink("t/d/e/f");
  rmdir("t/d/e");
  rmdir("t/d");
  run("empty directory", "t", 7, 0);
  tree();
  stop_name[1] = "t";
  answer[1] = REMOVEFILE_STOP;
  run("directory, not recursive, status stops", "t", 7, 0);
  stop_name[1] = NULL;
  tree();
  run("unknown flag", "t", -1, REMOVEFILE_RECURSIVE | 0x10000);
  tree();
  run("missing", "none", 7, 0);
  run("missing, recursive", "none", 7, REMOVEFILE_RECURSIVE);
  run("missing, no callbacks", "none", -1, REMOVEFILE_RECURSIVE);
  run("empty path", "", 7, 0);
  run("below a file", "f/x", 7, 0);

  for (int cb = 0; cb < 2; cb++)
    for (int a = 0; a < 2; a++)
      for (int i = 0; i < 3; i++) {
        tree();
        stop_name[cb] = names[i];
        answer[cb] = answers[a];
        printf("%s answers %d at %s\n", cb ? "status" : "confirm", answers[a], names[i]);
        run(" ", "t", 3, REMOVEFILE_RECURSIVE);
        stop_name[cb] = NULL;
      }
  for (int a = 0; a < 2; a++) {
    for (int cb = 0; cb < 2; cb++) {
      tree();
      stop_name[cb] = "f";
      answer[cb] = answers[a];
      printf("%s answers %d for a file\n", cb ? "status" : "confirm", answers[a]);
      run(" ", "f", 3, 0);
      stop_name[cb] = NULL;
    }
  }

  for (int cb = 0; cb < 2; cb++)
    for (int i = 0; i < 3; i++) {
      tree();
      cancel_at = cb;
      stop_name[cb] = names[i];
      answer[cb] = REMOVEFILE_PROCEED;
      printf("%s cancels at %s\n", cb ? "status" : "confirm", names[i]);
      run(" ", "t", 3, REMOVEFILE_RECURSIVE);
      stop_name[cb] = NULL;
      cancel_at = -1;
    }

  for (int a = 0; a < 2; a++) {
    tree();
    stop_name[0] = "t/d/e/f";
    answer[0] = answers[a];
    printf("confirm answers %d, with an error callback\n", answers[a]);
    run(" ", "t", 7, REMOVEFILE_RECURSIVE);
    stop_name[0] = NULL;
  }
  cancel_at = 0;
  tree();
  run("confirm cancels a file", "f", 3, 0);
  tree();
  run("confirm cancels, not recursive", "t", 3, 0);
  cancel_at = 1;
  tree();
  run("status cancels a file", "f", 3, 0);
  cancel_at = -1;
  stop_name[2] = "none";
  answer[2] = REMOVEFILE_STOP;
  run("missing, error stops", "none", 4, 0);
  stop_name[2] = NULL;
  run("missing, status only", "none", 2, 0);

  // symbolic links as the argument, and in the tree
  tree();
  symlink("t", "tl");
  run("link to a directory", "tl", 3, REMOVEFILE_RECURSIVE);
  printf("  link %d\n", exists("tl"));
  unlink("t/d/e/f");
  symlink("../../../f", "t/d/e/f"); // one entry per directory
  run("tree with a link", "t", 3, REMOVEFILE_RECURSIVE);

  // errors: t/d/e cannot be changed, so f, e and the directories above it remain
  if (geteuid() != 0) {
    int error_answers[] = {REMOVEFILE_PROCEED, REMOVEFILE_SKIP, REMOVEFILE_STOP};
    const char* at[] = {"t/d/e/f", "t/d/e", "t/d", "t"};
    for (int a = 0; a < 3; a++)
      for (int i = 0; i < 4; i++) {
        tree();
        chmod("t/d/e", 0500);
        stop_name[2] = at[i];
        answer[2] = error_answers[a];
        printf("error answers %d at %s\n", error_answers[a], at[i]);
        run(" ", "t", 4 | 2, REMOVEFILE_RECURSIVE);
        stop_name[2] = NULL;
      }
    tree();
    chmod("t/d/e", 0500);
    run("unchangeable, no callbacks", "t", -1, REMOVEFILE_RECURSIVE);
    tree();
    chmod("t/d/e", 0500);
    run("unchangeable, only status", "t", 2, REMOVEFILE_RECURSIVE);
    for (int m = 0; m < 2; m++) {
      tree();
      chmod("t/d", m ? 0 : 0600);
      printf("t/d mode %o\n", m ? 0 : 0600);
      run(" ", "t", 7, REMOVEFILE_RECURSIVE);
      tree();
      chmod("t/d", m ? 0 : 0600);
      run(" no callbacks", "t", -1, REMOVEFILE_RECURSIVE);
    }
    tree();
    chmod("t", 0500);
    run("unchangeable parent, not recursive", "t/d", 7, 0);
    tree();
    chmod("t/d/e", 0500);
    run("unchangeable directory, file", "t/d/e/f", 7, 0);
    cancel_at = 2;
    tree();
    chmod("t/d/e", 0500);
    run("error cancels", "t", 4, REMOVEFILE_RECURSIVE);
    cancel_at = -1;
  }

  printf("removefileat\n");
  tree();
  int fd = open("t", O_RDONLY), file = open("f", O_RDONLY);
  errno = 0;
  report(NULL, removefileat(fd, "d/e/f", NULL, 0));
  left();
  errno = 0;
  report(NULL, removefileat(1000, "d", NULL, 0));
  errno = 0;
  report(NULL, removefileat(file, "d", NULL, 0));
  errno = 0;
  report(NULL, removefileat(fd, "", NULL, 0));
  removefile_state_t s = state(1);
  errno = 0;
  report(s, removefileat(fd, "d", s, REMOVEFILE_RECURSIVE));
  removefile_state_free(s);
  close(fd);
  close(file);

  errno = 0;
  s = removefile_state_alloc();
  int e = -1;
  printf("state: get %d", removefile_state_get(s, 5, &e));
  printf(" value %d, set unknown %d errno %d", e, removefile_state_set(s, 99, s), errno);
  errno = 0;
  printf(", get unknown %d errno %d\n", removefile_state_get(s, 99, &e), errno);
  printf("free %d %d\n", removefile_state_free(s), removefile_state_free(NULL));

  cleanup();
  if (chdir(cwd) || rmdir(top))
    return 2;
  return 0;
}
