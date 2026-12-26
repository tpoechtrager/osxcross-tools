// The ACL functions (libc/file/acl.c) and filesec_t with statx_np, openx_np and the like (libc/file/filesec.c). The exit code is
// the number of the first failed check.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h> /* before sys/acl.h: older SDKs need it */
#include <sys/acl.h>
#include <sys/stat.h>
#include <unistd.h>

static int n;
#define CHECK(c)                                                                   \
  do {                                                                             \
    n++;                                                                           \
    if (!(c)) {                                                                    \
      fprintf(stderr, "check %d failed, line %d, errno %d\n", n, __LINE__, errno); \
      return n;                                                                    \
    }                                                                              \
  } while (0)

static const unsigned char user501[16] = {0xff, 0xff, 0xee, 0xee, 0xdd, 0xdd, 0xcc, 0xcc, 0xbb, 0xbb, 0xaa, 0xaa, 0, 0, 1, 0xf5};

int main(void) {
  char top[64], cwd[1024];
  struct stat st;

  snprintf(top, sizeof top, "/tmp/mrun-fs-acl-%d", (int)getpid());
  CHECK(mkdir(top, 0755) == 0 && getcwd(cwd, sizeof cwd) && chdir(top) == 0);
  CHECK(close(open("f", O_CREAT | O_WRONLY, 0640)) == 0);

  // ACLs in memory
  acl_t a = acl_init(2), none = acl_init(0);
  acl_entry_t e, e2;
  acl_permset_t perms;
  acl_flagset_t flags;
  acl_tag_t tag;
  CHECK(a && none);
  CHECK(acl_init(-1) == NULL && errno == EINVAL && acl_init(129) == NULL && errno == ENOMEM);
  CHECK(acl_get_entry(a, ACL_FIRST_ENTRY, &e) == -1 && errno == EINVAL);
  CHECK(acl_create_entry(&a, &e) == 0 && acl_set_tag_type(e, ACL_EXTENDED_ALLOW) == 0 && acl_set_qualifier(e, user501) == 0);
  CHECK(acl_get_permset(e, &perms) == 0 && acl_add_perm(perms, ACL_READ_DATA) == 0 && acl_add_perm(perms, ACL_DELETE) == 0);
  CHECK(acl_get_perm_np(perms, ACL_DELETE) == 1 && acl_get_perm_np(perms, ACL_WRITE_DATA) == 0);
  CHECK(acl_get_flagset_np(e, &flags) == 0 && acl_add_flag_np(flags, ACL_ENTRY_FILE_INHERIT) == 0);
  CHECK(acl_get_flag_np(flags, ACL_ENTRY_FILE_INHERIT) == 1 && acl_set_permset(e, perms) == 0);
  CHECK(acl_create_entry_np(&a, &e2, 0) == 0 && acl_set_tag_type(e2, ACL_EXTENDED_DENY) == 0);
  CHECK(acl_get_entry(a, ACL_FIRST_ENTRY, &e) == 0 && acl_get_tag_type(e, &tag) == 0 && tag == ACL_EXTENDED_DENY);
  CHECK(acl_get_entry(a, ACL_NEXT_ENTRY, &e) == 0 && acl_get_tag_type(e, &tag) == 0 && tag == ACL_EXTENDED_ALLOW);
  CHECK(acl_get_entry(a, ACL_NEXT_ENTRY, &e) == -1 && errno == EINVAL);
  CHECK(acl_get_entry(a, ACL_LAST_ENTRY, &e) == 0 && acl_get_tag_type(e, &tag) == 0 && tag == ACL_EXTENDED_ALLOW);
  void* q = acl_get_qualifier(e);
  CHECK(q && !memcmp(q, user501, 16) && acl_free(q) == 0);
  CHECK(acl_get_entry(a, ACL_FIRST_ENTRY, &e) == 0 && acl_delete_entry(a, e) == 0);
  CHECK(acl_get_entry(a, ACL_FIRST_ENTRY, &e) == 0 && acl_get_tag_type(e, &tag) == 0 && tag == ACL_EXTENDED_ALLOW);
  CHECK(acl_valid(a) == 0 && acl_size(a) == 68 && acl_size(none) == 44);

  // external and text forms
  unsigned char ext[128];
  CHECK(acl_copy_ext(ext, a, 10) == -1 && errno == ERANGE);
  CHECK(acl_copy_ext(ext, a, sizeof ext) == 68 && ext[0] == 0x01 && ext[1] == 0x2c && ext[39] == 1);
  acl_t b = acl_copy_int(ext);
  ssize_t len = 0;
  char* text = acl_to_text(a, &len);
  CHECK(text && len == (ssize_t)strlen(text));
  /* name and id are filled in only if the host has a user 501 */
  CHECK(strstr(text, "user:FFFFEEEE-DDDD-CCCC-BBBB-AAAA000001F5:") && strstr(text, ":allow,file_inherit:read,delete\n"));
  char* text2 = b ? acl_to_text(b, NULL) : NULL;
  CHECK(text2 && !strcmp(text, text2));
  acl_t c = acl_from_text(text);
  char* text3 = c ? acl_to_text(c, NULL) : NULL;
  CHECK(text3 && !strcmp(text, text3));
  CHECK(acl_from_text("junk") == NULL && errno == EINVAL);
  CHECK(acl_from_text("!#acl 1\nuser:::501:allow:fly\n") == NULL && errno == EINVAL);
  CHECK(acl_free(text) == 0 && acl_free(text2) == 0 && acl_free(text3) == 0 && acl_free(b) == 0 && acl_free(c) == 0);

  // files have no ACL
  int fd = open("f", O_RDONLY);
  CHECK(acl_get_file("f", ACL_TYPE_EXTENDED) == NULL && errno == ENOENT);
  CHECK(acl_get_link_np("f", ACL_TYPE_EXTENDED) == NULL && errno == ENOENT);
  CHECK(acl_get_fd(fd) == NULL && errno == ENOENT);
  CHECK(acl_get_file("f", ACL_TYPE_ACCESS) == NULL && errno == EINVAL);
  CHECK(acl_get_fd(1000) == NULL && errno == EBADF);
  CHECK(acl_set_file("f", ACL_TYPE_EXTENDED, none) == 0 && acl_set_fd(fd, none) == 0);
  CHECK(acl_set_file("f", ACL_TYPE_EXTENDED, a) == -1 && errno == ENOTSUP);
  CHECK(acl_set_fd_np(fd, a, ACL_TYPE_EXTENDED) == -1 && errno == ENOTSUP);
  CHECK(acl_set_file("gone", ACL_TYPE_EXTENDED, a) == -1 && errno == ENOENT);
  CHECK(acl_valid_file_np("f", ACL_TYPE_EXTENDED, a) == -1 && errno == ENOTSUP);

  // filesec_t
  filesec_t fsec = filesec_init(), dup;
  uid_t uid = 0;
  mode_t mode = 0600;
  acl_t got = NULL;
  int valid = -1;
  CHECK(fsec && filesec_get_property(fsec, FILESEC_OWNER, &uid) == -1 && errno == ENOENT);
  CHECK(statx_np("f", &st, fsec) == 0 && filesec_get_property(fsec, FILESEC_OWNER, &uid) == 0 && uid == st.st_uid);
  CHECK(filesec_get_property(fsec, FILESEC_MODE, &mode) == 0 && mode == st.st_mode);
  CHECK(filesec_query_property(fsec, FILESEC_ACL, &valid) == 0 && valid == 0);
  CHECK(lstatx_np("f", &st, fsec) == 0 && fstatx_np(fd, &st, fsec) == 0 && statx_np("gone", &st, fsec) == -1 && errno == ENOENT);
  CHECK(filesec_set_property(fsec, FILESEC_ACL, &a) == 0 && filesec_get_property(fsec, FILESEC_ACL, &got) == 0);
  CHECK(acl_size(got) == 68 && acl_free(got) == 0);
  dup = filesec_dup(fsec);
  CHECK(dup && filesec_query_property(dup, FILESEC_ACL, &valid) == 0 && valid == 32); // a bit per property
  CHECK(openx_np("g", O_CREAT | O_WRONLY, dup) == -1 && errno == ENOTSUP && stat("g", &st) == -1);
  CHECK(mkdirx_np("d", dup) == -1 && errno == ENOTSUP && chmodx_np("f", dup) == -1 && errno == ENOTSUP);
  CHECK(filesec_set_property(dup, FILESEC_ACL, _FILESEC_REMOVE_ACL) == 0 && filesec_unset_property(dup, FILESEC_OWNER) == 0);
  CHECK(filesec_query_property(dup, FILESEC_OWNER, &valid) == 0 && valid == 0);
  mode = 0700;
  CHECK(filesec_set_property(dup, FILESEC_MODE, &mode) == 0 && filesec_unset_property(dup, FILESEC_GROUP) == 0);
  umask(022);
  int g = openx_np("g", O_CREAT | O_WRONLY, dup);
  CHECK(g >= 0 && fstat(g, &st) == 0 && (st.st_mode & 07777) == 0700 && close(g) == 0);
  CHECK(openx_np("g", O_CREAT | O_EXCL | O_WRONLY, dup) == -1 && errno == EEXIST);
  CHECK(mkdirx_np("d", dup) == 0 && stat("d", &st) == 0 && S_ISDIR(st.st_mode) && (st.st_mode & 07777) == 0700);
  CHECK(mkfifox_np("p", dup) == 0 && stat("p", &st) == 0 && S_ISFIFO(st.st_mode));
  CHECK(chmodx_np("f", dup) == 0 && stat("f", &st) == 0 && (st.st_mode & 07777) == 0700);
  mode = 0600;
  CHECK(filesec_set_property(dup, FILESEC_MODE, &mode) == 0 && fchmodx_np(fd, dup) == 0 && fstat(fd, &st) == 0 && (st.st_mode & 07777) == 0600);
  filesec_free(dup);
  filesec_free(fsec);
  CHECK(acl_free(a) == 0 && acl_free(none) == 0 && close(fd) == 0);
  CHECK(unlink("f") == 0 && unlink("g") == 0 && unlink("p") == 0 && rmdir("d") == 0 && chdir(cwd) == 0 && rmdir(top) == 0);
  return 0;
}
