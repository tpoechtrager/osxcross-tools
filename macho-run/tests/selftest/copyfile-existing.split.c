//--- copyfile-existing.c
/* copyfile onto a file that exists: the file itself, another name of it, COPYFILE_CLONE, COPYFILE_UNLINK, a longer file for
   fcopyfile and a copy that the callback ends. The .expected file is the output on macOS 27. */
#include <copyfile.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void put(const char* name, const char* text) {
  int fd;

  unlink(name);
  fd = open(name, O_CREAT | O_WRONLY, 0644);
  write(fd, text, strlen(text));
  close(fd);
}

static void show(const char* what, int rc, const char* name) {
  char text[64] = "";
  int error = errno, fd = open(name, O_RDONLY);
  ssize_t n = fd < 0 ? 0 : read(fd, text, sizeof text - 1);

  printf("%s: %d %s, %s: %s\n", what, rc, rc < 0 ? strerror(error) : "", name, fd < 0 ? "gone" : n ? text : "empty");
  close(fd);
}

static int quit(int what, int stage, copyfile_state_t s, const char* from, const char* to, void* ctx) {
  (void)what, (void)stage, (void)s, (void)from, (void)to, (void)ctx;
  return COPYFILE_QUIT;
}

int main(void) {
  char dir[] = "/tmp/copyfile-existing.XXXXXX";
  copyfile_state_t s;
  int in, out;

  if (!mkdtemp(dir) || chdir(dir))
    return 1;

  put("a", "source");
  put("b", "destination");
  link("a", "hard");
  symlink("a", "soft");
  show("onto itself", copyfile("a", "a", NULL, COPYFILE_ALL), "a");
  show("onto a hard link", copyfile("a", "hard", NULL, COPYFILE_DATA), "a");
  show("onto a symbolic link", copyfile("a", "soft", NULL, COPYFILE_DATA), "a");
  show("move onto itself", copyfile("a", "a", NULL, COPYFILE_DATA | COPYFILE_MOVE), "a");
  show("unlink itself", copyfile("a", "a", NULL, COPYFILE_DATA | COPYFILE_UNLINK), "a");
  show("itself, exclusive", copyfile("a", "a", NULL, COPYFILE_DATA | COPYFILE_EXCL), "a");
  show("clone", copyfile("a", "b", NULL, COPYFILE_CLONE), "b");
  link("b", "other");
  show("clone, unlink", copyfile("a", "b", NULL, COPYFILE_CLONE | COPYFILE_UNLINK), "b");
  show("its other name", 0, "other");

  put("b", "a longer destination");
  in = open("a", O_RDONLY);
  out = open("b", O_RDWR);
  show("fcopyfile", fcopyfile(in, out, NULL, COPYFILE_DATA), "b");
  close(in);
  close(out);

  put("c", "from the descriptor");
  s = copyfile_state_alloc();
  in = open("c", O_RDONLY);
  copyfile_state_set(s, COPYFILE_STATE_SRC_FD, &in);
  show("descriptor of the state", copyfile(NULL, "d", s, COPYFILE_DATA), "d");
  copyfile_state_free(s);

  s = copyfile_state_alloc();
  copyfile_state_set(s, COPYFILE_STATE_STATUS_CB, (void*)quit);
  show("quit", copyfile("a", "e", s, COPYFILE_DATA), "e");
  copyfile_state_free(s);

  for (const char* const* n = (const char*[]){"a", "b", "c", "d", "e", "hard", "soft", "other", NULL}; *n; n++)
    unlink(*n);
  chdir("/");
  rmdir(dir);
  return 0;
}
//--- copyfile-existing.expected
onto itself: 0 , a: source
onto a hard link: 0 , a: source
onto a symbolic link: 0 , a: source
move onto itself: 0 , a: source
unlink itself: 0 , a: source
itself, exclusive: -1 File exists, a: source
clone: -1 File exists, b: destination
clone, unlink: 0 , b: source
its other name: 0 , other: destination
fcopyfile: 0 , b: source
descriptor of the state: 0 , d: from the descriptor
quit: -1 Operation canceled, e: gone
