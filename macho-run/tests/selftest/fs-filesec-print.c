// Prints what filesec_t, the statx_np family, openx_np and the like (libc/file/filesec.c) return: the properties, the
// default modes and the errors. The output is compared with that of macOS 26 (fs-filesec-print.expected).
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h> /* before sys/acl.h: older SDKs need it */
#include <sys/acl.h>
#include <sys/stat.h>
#include <unistd.h>

#define R(call) \
  do { \
    errno = 0; \
    long long r_ = (long long)(call); \
    printf("%-52s %lld errno %d\n", #call, r_, r_ == -1 ? errno : 0); \
  } while (0)

static const char* names[] = {"?", "owner", "group", "uuid", "mode", "acl", "grpuuid"};

// Which properties F has, and what the getter says for each.
static void show(const char* label, filesec_t f) {
  printf("%s:", label);
  for (int p = 1; p <= 6; p++) {
    int valid = -7;
    union {
      uid_t uid;
      mode_t mode;
      unsigned char uuid[16];
      acl_t acl;
      char pad[64];
    } v;
    memset(&v, 0, sizeof v);
    errno = 0;
    int q = filesec_query_property(f, (filesec_property_t)p, &valid);
    errno = 0;
    int r = filesec_get_property(f, (filesec_property_t)p, &v);
    printf(" %s=%d/%d", names[p], q ? -errno : valid, r ? -errno : 0);
    if (!r && p == FILESEC_MODE)
      printf("(%o)", v.mode);
    if (!r && p == FILESEC_OWNER)
      printf("(%s)", v.uid == geteuid() ? "me" : "other");
    if (!r && p == FILESEC_ACL) {
      printf("(%d)", (int)acl_size(v.acl));
      acl_free(v.acl);
    }
  }
  printf("\n");
}

static void file_mode(const char* path) {
  struct stat st;
  if (lstat(path, &st))
    printf("  %s: gone\n", path);
  else
    printf("  %s: %o size %d, %s\n", path, st.st_mode, S_ISREG(st.st_mode) ? (int)st.st_size : 0,
           st.st_uid == geteuid() ? "mine" : "other");
}

int main(void) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  char top[64], cwd[1024];
  snprintf(top, sizeof top, "/tmp/mrun-fs-sec-%d", (int)getpid());
  if (mkdir(top, 0755) || !getcwd(cwd, sizeof cwd) || chdir(top))
    return 1;
  umask(0);

  filesec_t f = filesec_init(), d;
  uid_t uid = geteuid();
  gid_t gid = getegid();
  mode_t mode = 0640;
  int valid = 0;
  acl_t none = acl_init(0), got;

  show("empty", f);
  R(filesec_query_property(f, (filesec_property_t)0, &valid));
  R(filesec_query_property(f, (filesec_property_t)7, &valid));
  R(filesec_get_property(f, (filesec_property_t)0, &mode));
  R(filesec_get_property(f, (filesec_property_t)7, &mode));
  R(filesec_set_property(f, (filesec_property_t)7, &mode));
  R(filesec_unset_property(f, (filesec_property_t)7));
  R(filesec_unset_property(f, FILESEC_MODE));
  R(filesec_set_property(f, FILESEC_MODE, NULL));
  R(filesec_set_property(f, FILESEC_MODE, _FILESEC_UNSET_PROPERTY));
  // _FILESEC_REMOVE_ACL for another property crashes on macOS; here it fails with EINVAL (not compared)

  R(filesec_set_property(f, FILESEC_OWNER, &uid));
  R(filesec_set_property(f, FILESEC_GROUP, &gid));
  R(filesec_set_property(f, FILESEC_MODE, &mode));
  show("owner group mode", f);
  R(filesec_set_property(f, FILESEC_ACL, &none));
  show("empty acl", f);
  R(filesec_set_property(f, FILESEC_ACL, _FILESEC_REMOVE_ACL));
  show("remove acl", f);
  R(filesec_get_property(f, FILESEC_ACL, &got));
  R(filesec_set_property(f, FILESEC_ACL, _FILESEC_UNSET_PROPERTY));
  show("unset acl", f);
  unsigned char u[16] = {1, 2, 3};
  R(filesec_set_property(f, FILESEC_UUID, &u));
  show("uuid", f);
  R(filesec_set_property(f, FILESEC_GRPUUID, &u));
  show("grpuuid", f);
  R(filesec_set_property(f, FILESEC_UUID, _FILESEC_UNSET_PROPERTY));
  R(filesec_set_property(f, FILESEC_GRPUUID, _FILESEC_UNSET_PROPERTY));
  R(filesec_set_property(f, FILESEC_ACL, _FILESEC_REMOVE_ACL));
  show("remove acl, fresh", f);
  R(filesec_get_property(f, FILESEC_ACL, &got));
  R(filesec_unset_property(f, FILESEC_ACL));
  d = filesec_dup(f);
  show("dup", d);
  filesec_free(d);
  filesec_free(f);

  // default modes of an empty filesec, with no umask
  f = filesec_init();
  int fd;
  R((fd = openx_np("a", O_CREAT | O_WRONLY, f)) < 0 ? -1 : 0);
  close(fd);
  file_mode("a");
  R(mkdirx_np("d", f));
  file_mode("d");
  R(mkfifox_np("p", f));
  file_mode("p");
  umask(022);
  R((fd = openx_np("a2", O_CREAT | O_WRONLY, f)) < 0 ? -1 : 0);
  close(fd);
  file_mode("a2");
  R(mkdirx_np("d2", f));
  file_mode("d2");
  R(mkfifox_np("p2", f));
  file_mode("p2");
  umask(0);
  show("after the calls", f);

  chmod("a", 0600);
  R((fd = openx_np("x", O_CREAT | O_WRONLY, NULL)) < 0 ? -1 : 0);
  close(fd);
  chmod("x", 0600); // macOS creates it with a random mode here
  file_mode("x");
  unlink("x");
  R((fd = openx_np("a", O_CREAT | O_WRONLY, f)) < 0 ? -1 : 0);
  close(fd);
  file_mode("a");

  // a mode, also on an existing file
  mode = 0705;
  filesec_set_property(f, FILESEC_MODE, &mode);
  R((fd = openx_np("a", O_CREAT | O_WRONLY, f)) < 0 ? -1 : 0);
  close(fd);
  file_mode("a");
  R((fd = openx_np("a", O_CREAT | O_EXCL | O_WRONLY, f)));
  R((fd = openx_np("a", O_WRONLY, f)) < 0 ? -1 : 0);
  close(fd);
  file_mode("a");
  R((fd = openx_np("none", O_WRONLY, f)));
  R((fd = openx_np("b", O_CREAT | O_WRONLY, f)) < 0 ? -1 : 0);
  close(fd);
  file_mode("b");
  mode = 0100601;
  filesec_set_property(f, FILESEC_MODE, &mode);
  show("mode with the type bits", f);
  R((fd = openx_np("c", O_CREAT | O_WRONLY, f)) < 0 ? -1 : 0);
  close(fd);
  file_mode("c");
  R(mkdirx_np("e", f));
  file_mode("e");
  R(mkdirx_np("e", f));
  R(mkfifox_np("e", f));
  R(mkdirx_np("none/x", f));
  R(chmodx_np("b", f));
  file_mode("b");
  R(chmodx_np("none", f));
  chmod("a", 0600);
  fd = open("a", O_RDWR);
  R(fchmodx_np(fd, f));
  file_mode("a");
  R(fchmodx_np(1000, f));
  filesec_t blank = filesec_init();
  chmod("a", 0640);
  R(chmodx_np("a", blank));
  R(fchmodx_np(fd, blank));
  filesec_set_property(blank, FILESEC_ACL, _FILESEC_REMOVE_ACL);
  R(chmodx_np("a", blank));
  filesec_unset_property(blank, FILESEC_ACL);
  R(chmodx_np("none", blank));
  R(fchmodx_np(1000, blank));
  file_mode("a");

  // owner and group of the caller
  filesec_set_property(blank, FILESEC_OWNER, &uid);
  filesec_set_property(blank, FILESEC_GROUP, &gid);
  R(chmodx_np("a", blank));
  R((fd = openx_np("o", O_CREAT | O_WRONLY, blank)) < 0 ? -1 : 0);
  close(fd);
  file_mode("o");

  // statx_np and its relatives
  chmod("a", 0640);
  chmod("d", 0750);
  chmod("p", 0620);
  if (symlink("a", "l"))
    return 2;
  struct stat st;
  const char* what[] = {"a", "d", "l", "p"};
  for (int i = 0; i < 4; i++) {
    printf("%s\n", what[i]);
    filesec_t s = filesec_init();
    R(statx_np(what[i], &st, s));
    show(" statx", s);
    printf("  st_mode %o\n", st.st_mode);
    R(lstatx_np(what[i], &st, s));
    show(" lstatx", s);
    printf("  st_mode %o\n", st.st_mode);
    filesec_free(s);
  }
  fd = open("d", O_RDONLY);
  filesec_t s = filesec_init();
  R(fstatx_np(fd, &st, s));
  show(" fstatx", s);
  R(fstatx_np(1000, &st, s));
  show(" after a failure", s);
  R(statx_np("none", &st, s));
  show(" after a failure", s);
  R(statx_np("a", &st, s));
  R(statx_np("none", &st, s));
  show(" after a success and a failure", s);
  // properties of an earlier use
  filesec_set_property(s, FILESEC_ACL, &none);
  R(statx_np("a", &st, s));
  show(" statx on a filesec with an ACL", s);
  R(statx_np("a", &st, NULL));
  R(lstatx_np("a", &st, NULL));
  R(fstatx_np(fd, &st, NULL));
  R(openx_np("a", O_RDONLY, NULL) < 0 ? -1 : 0);
  filesec_free(s);
  filesec_free(blank);
  filesec_free(f);
  acl_free(none);

  const char* all[] = {"a", "a2", "b", "c", "o", "p", "p2", "l"};
  for (int i = 0; i < 8; i++)
    unlink(all[i]);
  const char* dirs[] = {"d", "d2", "e"};
  for (int i = 0; i < 3; i++)
    rmdir(dirs[i]);
  if (chdir(cwd) || rmdir(top))
    return 3;
  return 0;
}
