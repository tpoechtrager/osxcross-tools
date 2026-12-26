// Prints what the ACL functions (libc/file/acl.c) return: the text and external forms and the errors. The output is
// compared with that of macOS 26 (fs-acl-print.expected).
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h> /* before sys/acl.h: older SDKs need it */
#include <sys/acl.h>
#include <sys/stat.h>
#include <unistd.h>

// Older SDKs lack these two.
#define ACL_SYNCHRONIZE ((acl_perm_t)(1 << 20))
#define ACL_FLAG_NO_INHERIT ((acl_flag_t)(1 << 17))

#define R(call) \
  do { \
    errno = 0; \
    long long r_ = (long long)(call); \
    printf("%-52s %lld errno %d\n", #call, r_, r_ == -1 ? errno : 0); \
  } while (0)
#define P(call) \
  do { \
    errno = 0; \
    const void* p_ = (call); \
    printf("%-52s %s errno %d\n", #call, p_ ? "pointer" : "NULL", p_ ? 0 : errno); \
    if (p_) \
      acl_free((void*)p_); \
  } while (0)

static void uuid(unsigned char* q, int group, uint32_t id) {
  static const unsigned char user[12] = {0xff, 0xff, 0xee, 0xee, 0xdd, 0xdd, 0xcc, 0xcc, 0xbb, 0xbb, 0xaa, 0xaa};
  static const unsigned char grp[12] = {0xab, 0xcd, 0xef, 0xab, 0xcd, 0xef, 0xab, 0xcd, 0xef, 0xab, 0xcd, 0xef};
  memcpy(q, group ? grp : user, 12);
  q[12] = id >> 24, q[13] = id >> 16, q[14] = id >> 8, q[15] = id;
}

static void text(const char* label, acl_t a) {
  ssize_t len = -5;
  errno = 0;
  char* t = acl_to_text(a, &len);
  if (!t) {
    printf("%s: acl_to_text NULL errno %d\n", label, errno);
    return;
  }
  printf("%s: len %d\n%s|\n", label, (int)len, t);
  acl_free(t);
}

static void hex(const unsigned char* p, ssize_t n) {
  for (ssize_t i = 0; i < n; i++)
    printf("%02x%s", p[i], i % 32 == 31 || i == n - 1 ? "\n" : "");
}

static void external(const char* label, acl_t a) {
  unsigned char b[4096];
  memset(b, 0xaa, sizeof b);
  ssize_t size = acl_size(a), n = acl_copy_ext(b, a, sizeof b);
  printf("%s: size %d copy %d\n", label, (int)size, (int)n);
  if (n > 0)
    hex(b, n);
  acl_t c = acl_copy_int(b);
  printf("copy_int %s\n", c ? "ok" : "failed");
  if (c) {
    text(" back", c);
    acl_free(c);
  }
  memset(b, 0xaa, sizeof b);
  n = acl_copy_ext_native(b, a, sizeof b);
  printf("native %d\n", (int)n);
  if (n > 0)
    hex(b, n);
  c = acl_copy_int_native(b);
  printf("copy_int_native %s\n", c ? "ok" : "failed");
  if (c) {
    text(" back", c);
    acl_free(c);
  }
}

static void parse(const char* s) {
  errno = 0;
  acl_t a = acl_from_text(s);
  printf("from_text \"");
  for (const char* p = s; *p; p++)
    if (*p == '\n')
      printf("\\n");
    else
      putchar(*p);
  printf("\": %s errno %d\n", a ? "ok" : "NULL", a ? 0 : errno);
  if (a) {
    text("  ", a);
    acl_free(a);
  }
}

int main(void) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  unsigned char q[16];
  acl_t a = acl_init(4), empty = acl_init(0), b;
  acl_entry_t e, e2;
  acl_permset_t perms;
  acl_flagset_t flags, aflags;
  acl_tag_t tag;
  text("empty", empty);
  external("empty", empty);
  R(acl_valid(empty));
  R(acl_size(empty));
  R(acl_get_entry(empty, ACL_FIRST_ENTRY, &e));
  R(acl_get_entry(empty, ACL_NEXT_ENTRY, &e));
  R(acl_get_entry(empty, ACL_LAST_ENTRY, &e));

  R(acl_create_entry(&a, &e));
  text("new entry", a);
  R(acl_valid(a));
  R(acl_size(a));
  R(acl_get_tag_type(e, &tag));
  printf("tag %d\n", tag);
  P(acl_get_qualifier(e));
  R(acl_set_tag_type(e, ACL_EXTENDED_ALLOW));
  uuid(q, 0, 0);
  R(acl_set_qualifier(e, q));
  R(acl_get_permset(e, &perms));
  acl_perm_t all[] = {ACL_READ_DATA, ACL_WRITE_DATA, ACL_EXECUTE, ACL_DELETE, ACL_APPEND_DATA, ACL_DELETE_CHILD,
                      ACL_READ_ATTRIBUTES, ACL_WRITE_ATTRIBUTES, ACL_READ_EXTATTRIBUTES, ACL_WRITE_EXTATTRIBUTES,
                      ACL_READ_SECURITY, ACL_WRITE_SECURITY, ACL_CHANGE_OWNER, ACL_SYNCHRONIZE};
  for (size_t i = 0; i < sizeof all / sizeof *all; i++)
    acl_add_perm(perms, all[i]);
  text("all permissions", a);
  external("all permissions", a);
  R(acl_clear_perms(perms));
  text("no permissions", a);
  R(acl_add_perm(perms, 0));
  R(acl_add_perm(perms, 1));
  R(acl_add_perm(perms, 3 << 1));
  R(acl_add_perm(perms, 1 << 14));
  R(acl_add_perm(perms, 1 << 30));
  R(acl_delete_perm(perms, 1 << 30));
  R(acl_get_perm_np(perms, 1 << 30));
  R(acl_get_perm_np(perms, ACL_READ_DATA));
  R(acl_add_perm(perms, ACL_WRITE_DATA));
  R(acl_get_flagset_np(e, &flags));
  int entry_flags[] = {ACL_ENTRY_INHERITED, ACL_ENTRY_FILE_INHERIT, ACL_ENTRY_DIRECTORY_INHERIT,
                       ACL_ENTRY_LIMIT_INHERIT, ACL_ENTRY_ONLY_INHERIT};
  for (int i = 0; i < 5; i++)
    R(acl_add_flag_np(flags, (acl_flag_t)entry_flags[i]));
  R(acl_add_flag_np(flags, (acl_flag_t)0));
  R(acl_add_flag_np(flags, (acl_flag_t)1));
  R(acl_add_flag_np(flags, (acl_flag_t)(1 << 17)));
  R(acl_add_flag_np(flags, (acl_flag_t)(1 << 3)));
  R(acl_add_flag_np(flags, (acl_flag_t)(1 << 20)));
  R(acl_get_flag_np(flags, (acl_flag_t)ACL_ENTRY_INHERITED));
  text("entry flags", a);
  external("entry flags", a);
  R(acl_clear_flags_np(flags));
  R(acl_get_flagset_np(a, &aflags));
  R(acl_add_flag_np(aflags, ACL_FLAG_DEFER_INHERIT));
  R(acl_add_flag_np(aflags, ACL_FLAG_NO_INHERIT));
  text("acl flags", a);
  external("acl flags", a);
  R(acl_clear_flags_np(aflags));

  R(acl_create_entry(&a, &e2));
  R(acl_set_tag_type(e2, ACL_EXTENDED_DENY));
  uuid(q, 1, 54321);
  R(acl_set_qualifier(e2, q));
  R(acl_get_permset(e2, &perms));
  R(acl_add_perm(perms, ACL_EXECUTE));
  R(acl_create_entry_np(&a, &e2, 1));
  R(acl_set_tag_type(e2, ACL_EXTENDED_DENY));
  uuid(q, 0, 54321);
  R(acl_set_qualifier(e2, q));
  text("unknown ids", a);
  memset(q, 0x12, 16);
  R(acl_set_qualifier(e2, q));
  R(acl_get_permset(e2, &perms));
  text("random uuid", a);
  R(acl_set_tag_type(e2, ACL_UNDEFINED_TAG));
  R(acl_set_tag_type(e2, (acl_tag_t)3));
  R(acl_set_tag_type(e2, (acl_tag_t)99));
  R(acl_valid(a));

  R(acl_get_entry(a, ACL_FIRST_ENTRY, &e));
  R(acl_get_entry(a, ACL_NEXT_ENTRY, &e));
  R(acl_get_entry(a, ACL_NEXT_ENTRY, &e));
  R(acl_get_entry(a, ACL_NEXT_ENTRY, &e));
  R(acl_get_entry(a, ACL_NEXT_ENTRY, &e));
  R(acl_get_entry(a, 1, &e));
  R(acl_get_entry(a, 3, &e));
  R(acl_get_entry(a, 99, &e));
  R(acl_get_entry(a, -3, &e));
  R(acl_get_entry(a, ACL_LAST_ENTRY, &e));
  R(acl_delete_entry(a, e));
  R(acl_delete_entry(a, e));
  R(acl_copy_entry(e2, e2));
  R(acl_calc_mask(&a));
  b = acl_dup(a);
  R(acl_get_entry(b, ACL_FIRST_ENTRY, &e2));
  // macOS also takes an entry of another ACL here; that fails with EINVAL (not compared)
  acl_free(b);

  R(acl_init(-1) != NULL);
  R(acl_init(129) != NULL);
  R(acl_init(128) != NULL);
  b = acl_init(0);
  int n = 0;
  while (n < 200 && acl_create_entry(&b, &e) == 0)
    n++;
  printf("entries %d errno %d, size %d\n", n, errno, (int)acl_size(b));
  acl_free(b);
  R(acl_free(NULL));

  unsigned char buf[256] = {0};
  R(acl_copy_ext(buf, a, 0));
  R(acl_copy_ext(buf, a, 43));
  R(acl_copy_ext(buf, a, acl_size(a) - 1));
  R(acl_copy_ext(buf, a, -1));
  R(acl_copy_ext_native(buf, a, 3));
  memset(buf, 0, sizeof buf);
  P(acl_copy_int(buf));
  P(acl_copy_int_native(buf));
  // the header of the external form: magic, owner and group, then the count and flags
  acl_copy_ext(buf, empty, sizeof buf);
  buf[39] = 0;
  buf[36] = buf[37] = buf[38] = 0xff;
  buf[39] = 0xff;
  P(acl_copy_int(buf));
  buf[36] = buf[37] = 0;
  buf[38] = 1;
  buf[39] = 0;
  P(acl_copy_int(buf));

  parse("");
  parse("!#acl 1");
  parse("!#acl 1\n");
  parse("!#acl 2\n");
  parse("!#acl 1x\n");
  parse("junk");
  parse("!#acl 1 no_inherit\n");
  parse("!#acl 1 defer_inherit,no_inherit\n");
  parse("!#acl 1 bogus\n");
  parse("!#acl 1\n\n");
  parse("!#acl 1\nuser:FFFFEEEE-DDDD-CCCC-BBBB-AAAA00000000:root:0:allow:read\n");
  parse("!#acl 1\nuser:FFFFEEEE-DDDD-CCCC-BBBB-AAAA00000000:::allow:read");
  parse("!#acl 1\nuser::root::allow:read\n");
  parse("!#acl 1\nuser:::0:allow:read\n");
  parse("!#acl 1\nuser::nosuchuser::allow:read\n");
  parse("!#acl 1\nuser:::54321:allow:read\n");
  parse("!#acl 1\ngroup:::54321:deny:write\n");
  parse("!#acl 1\nuser:12121212-1212-1212-1212-121212121212:x:5:allow:read\n");
  parse("!#acl 1\nuser:12121212121212121212121212121212:::allow:read\n");
  parse("!#acl 1\nuser:ffffeeee-ddddcccc-bbbbaaaa00000000:::allow:read\n");
  parse("!#acl 1\nuser:1212:::allow:read\n");
  parse("!#acl 1\nuser::::allow:read\n");
  parse("!#acl 1\nuser:::0:allow\n");
  parse("!#acl 1\nuser:::0:allow:\n");
  parse("!#acl 1\nuser:::0:allow:read,write,,read\n");
  parse("!#acl 1\nuser:::0:allow,file_inherit,directory_inherit:read\n");
  parse("!#acl 1\nuser:::0:allow,bogus:read\n");
  parse("!#acl 1\nuser:::0:allow:bogus\n");
  parse("!#acl 1\nuser:::0:permit:read\n");
  parse("!#acl 1\nother:::0:allow:read\n");
  parse("!#acl 1\nuser:::0:allow:read:extra\n");
  parse("!#acl 1\nuser:::0x:allow:read\n");
  parse("!#acl 1\nuser:::0:allow:list,add_file,search,add_subdirectory\n");

  char top[64], cwd[1024];
  snprintf(top, sizeof top, "/tmp/mrun-fs-acl-print-%d", (int)getpid());
  if (mkdir(top, 0755) || !getcwd(cwd, sizeof cwd) || chdir(top))
    return 1;
  int fd = open("f", O_CREAT | O_RDWR, 0644);
  if (fd < 0 || mkdir("d", 0755) || symlink("f", "l") || symlink("gone", "g"))
    return 2;
  acl_type_t types[] = {ACL_TYPE_EXTENDED, ACL_TYPE_ACCESS, ACL_TYPE_DEFAULT, ACL_TYPE_AFS, ACL_TYPE_CODA,
                        ACL_TYPE_NTFS, ACL_TYPE_NWFS, (acl_type_t)99};
  for (int i = 0; i < 8; i++) {
    printf("type %#x\n", types[i]);
    P(acl_get_file("f", types[i]));
    P(acl_get_file("d", types[i]));
    P(acl_get_file("gone", types[i]));
    P(acl_get_link_np("g", types[i]));
    P(acl_get_fd_np(fd, types[i]));
    P(acl_get_fd_np(1000, types[i]));
    R(acl_set_file("f", types[i], empty));
    R(acl_set_fd_np(fd, empty, types[i]));
    R(acl_set_file("gone", types[i], empty));
    R(acl_set_fd_np(1000, empty, types[i]));
    R(acl_valid_file_np("f", types[i], a));
    R(acl_valid_file_np("gone", types[i], a));
  }
  P(acl_get_file("l", ACL_TYPE_EXTENDED));
  P(acl_get_file("g", ACL_TYPE_EXTENDED));
  P(acl_get_link_np("l", ACL_TYPE_EXTENDED));
  P(acl_get_file("", ACL_TYPE_EXTENDED));
  P(acl_get_file("f/x", ACL_TYPE_EXTENDED));
  P(acl_get_fd(fd));
  P(acl_get_fd(1000));
  P(acl_get_fd(-1));
  R(acl_set_file("f", ACL_TYPE_EXTENDED, empty));
  R(acl_set_file("d", ACL_TYPE_EXTENDED, empty));
  R(acl_set_link_np("l", ACL_TYPE_EXTENDED, empty));
  R(acl_set_fd(fd, empty));
  R(acl_set_fd(1000, empty));
  P(acl_get_file("f", ACL_TYPE_EXTENDED));
  R(acl_valid_fd_np(fd, ACL_TYPE_EXTENDED, a));
  R(acl_valid_fd_np(1000, ACL_TYPE_EXTENDED, a));
  R(acl_delete_def_file("d"));
  R(acl_delete_def_file("gone"));

  close(fd);
  if (unlink("f") || unlink("l") || unlink("g") || rmdir("d") || chdir(cwd) || rmdir(top))
    return 3;
  acl_free(a);
  acl_free(empty);
  return 0;
}
