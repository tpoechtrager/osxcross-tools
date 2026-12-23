/* copyfile of a symbolic link with COPYFILE_NOFOLLOW_SRC, onto a file that can only be read, and which descriptors
   copyfile_state_free closes. The .expected file is the output on macOS 27. */
#include <copyfile.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/xattr.h>
#include <unistd.h>

static void put(const char* name, const char* text, mode_t mode) {
  int fd;

  unlink(name);
  fd = open(name, O_CREAT | O_WRONLY, 0600);
  write(fd, text, strlen(text));
  fchmod(fd, mode);
  close(fd);
}

/* The mode of a link, and of a file that got the status of one, depends on the file system: only its times are shown. */
static void show(const char* name, int mode) {
  struct stat st;
  char text[64] = "";
  int fd;

  if (lstat(name, &st)) {
    printf("  %s: gone\n", name);
    return;
  }

  if (S_ISLNK(st.st_mode)) {
    readlink(name, text, sizeof text - 1);
    printf("  %s: link to %s", name, text);
  } else {
    fd = open(name, O_RDONLY);
    read(fd, text, sizeof text - 1);
    close(fd);
    printf("  %s: '%s'", name, text);

    if (mode)
      printf(" mode %o", st.st_mode & 07777);
    if (getxattr(name, "user.x", NULL, 0, 0, 0) >= 0)
      printf(" xattr");
  }

  printf("%s\n", st.st_mtime == 1000 ? " old" : "");
}

static int copy(const char* what, const char* from, const char* to, copyfile_flags_t flags) {
  int rc = copyfile(from, to, NULL, flags);

  printf("%s: %d %s\n", what, rc, rc < 0 ? strerror(errno) : "");
  return rc;
}

/* A link "l" to the file "t" with a time of its own. */
static void link_again(const char* target) {
  struct timespec times[2] = {{1000, 0}, {1000, 0}};

  unlink("l");
  symlink(target, "l");
  utimensat(AT_FDCWD, "l", times, AT_SYMLINK_NOFOLLOW);
}

static void links(void) {
  static const struct {
    const char* what;
    copyfile_flags_t flags;
  } cases[] = {{"all", COPYFILE_ALL}, {"data", COPYFILE_DATA}, {"stat", COPYFILE_STAT}, {"none", 0},
               {"clone", COPYFILE_CLONE}, {"exclusive", COPYFILE_ALL | COPYFILE_EXCL},
               {"unlink", COPYFILE_ALL | COPYFILE_UNLINK}, {"move", COPYFILE_ALL | COPYFILE_MOVE}};

  for (unsigned i = 0; i < sizeof cases / sizeof *cases; i++) {
    for (int dst = 0; dst < 4; dst++) {
      char what[64];

      put("t", "target", 0640);
      link_again(dst == 3 ? "nowhere" : "t");
      unlink("d");
      if (dst == 1)
        put("d", "old contents", 0600);
      if (dst == 2) {
        put("o", "other", 0600);
        symlink("o", "d");
      }
      snprintf(what, sizeof what, "link, %s, destination %d", cases[i].what, dst);
      copy(what, "l", "d", cases[i].flags | COPYFILE_NOFOLLOW_SRC);
      show("d", 0);
      if (dst == 2)
        show("o", 1);
      if (cases[i].flags & COPYFILE_MOVE)
        show("l", 0);
    }
  }

  link_again("t");
  copy("link onto itself", "l", "l", COPYFILE_ALL | COPYFILE_UNLINK | COPYFILE_NOFOLLOW_SRC);
  show("l", 0);
}

static void read_only(void) {
  static const mode_t modes[] = {0444, 0400, 0555, 0, 0044};
  static const struct {
    const char* what;
    copyfile_flags_t flags;
  } cases[] = {{"data", COPYFILE_DATA}, {"all", COPYFILE_ALL}, {"stat", COPYFILE_STAT}, {"xattr", COPYFILE_XATTR}};

  put("t", "new", 0600);
  setxattr("t", "user.x", "abc", 3, 0, 0);
  chmod("t", 0640);

  for (unsigned i = 0; i < sizeof cases / sizeof *cases; i++) {
    for (unsigned m = 0; m < sizeof modes / sizeof *modes; m++) {
      char what[64];

      put("d", "old contents", modes[m]);
      snprintf(what, sizeof what, "%s onto mode %o", cases[i].what, (unsigned)modes[m]);
      copy(what, "t", "d", cases[i].flags);
      struct stat st;
      stat("d", &st);
      printf("  mode %o\n", st.st_mode & 07777);
      chmod("d", 0600);
      show("d", 0);
    }
  }

  chmod("t", 0444);
  unlink("d");
  copy("new copy of a read-only file", "t", "d", COPYFILE_ALL);
  show("d", 1);
  unlink("d");
  copy("without the status", "t", "d", COPYFILE_DATA | COPYFILE_XATTR);
  show("d", 1);
}

static void descriptors(void) {
  put("t", "new", 0640);

  for (int k = 0; k < 6; k++) {
    unlink("d");
    int in = open("t", O_RDONLY), out = open("d", O_RDWR | O_CREAT, 0600), rc = 0;
    copyfile_state_t s = copyfile_state_alloc();

    if (k == 0) /* fcopyfile has no names */
      rc = fcopyfile(in, out, s, COPYFILE_DATA);
    if (k >= 1 && k <= 4 && k != 3)
      copyfile_state_set(s, COPYFILE_STATE_SRC_FD, &in);
    if (k >= 1 && k <= 4 && k != 2)
      copyfile_state_set(s, COPYFILE_STATE_DST_FD, &out);
    if (k >= 1 && k <= 3)
      rc = copyfile("t", "d", s, COPYFILE_DATA);
    if (k == 5) { /* the name of the source only */
      copyfile_state_set(s, COPYFILE_STATE_SRC_FILENAME, "t");
      rc = fcopyfile(in, out, s, COPYFILE_DATA);
    }
    copyfile_state_free(s);
    printf("state %d: %d, open after free: %d %d\n", k, rc, fcntl(in, F_GETFD) >= 0, fcntl(out, F_GETFD) >= 0);
    close(in);
    close(out);
  }
}

int main(void) {
  char dir[] = "/tmp/copyfile-link.XXXXXX";

  setvbuf(stdout, NULL, _IOLBF, 0);
  umask(022);
  if (!mkdtemp(dir) || chdir(dir))
    return 1;
  links();
  read_only();
  descriptors();

  for (const char* const* n = (const char*[]){"t", "l", "d", "o", NULL}; *n; n++)
    unlink(*n);
  chdir("/");
  rmdir(dir);
  return 0;
}
