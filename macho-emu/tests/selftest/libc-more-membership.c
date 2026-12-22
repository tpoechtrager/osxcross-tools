// The <membership.h> calls. The exit code is the number of the first check that fails.
#include <errno.h>
#include <grp.h>
#include <membership.h>
#include <pwd.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

// not declared by the iPhoneOS 4.2 SDK
int mbr_sid_to_string(const nt_sid_t* sid, char* string);
int mbr_string_to_sid(const char* string, nt_sid_t* sid);

static int n;
#define CHECK(c) do { n++; if (!(c)) { fprintf(stderr, "check %d failed (errno %d)\n", n, errno); return n; } } while (0)

int main(void) {
  static const unsigned char u501[16] = {0xff, 0xff, 0xee, 0xee, 0xdd, 0xdd, 0xcc, 0xcc,
                                         0xbb, 0xbb, 0xaa, 0xaa, 0, 0, 1, 0xf5};
  uuid_t u, g, x;
  id_t id;
  int type, is = -1;
  uid_t me = getuid();
  nt_sid_t sid, back;
  char s[200];

  CHECK(mbr_uid_to_uuid(501, u) == 0 && !memcmp(u, u501, 16));
  CHECK(mbr_uuid_to_id(u, &id, &type) == 0 && id == 501 && type == ID_TYPE_UID);
  CHECK(mbr_gid_to_uuid(20, g) == 0 && mbr_uuid_to_id(g, &id, &type) == 0 && id == 20 && type == ID_TYPE_GID);
  memset(x, 7, 16);
  CHECK(mbr_uuid_to_id(x, &id, &type) == ENOENT);

  CHECK(mbr_uid_to_uuid(me, u) == 0);
  CHECK(mbr_identifier_to_uuid(ID_TYPE_UID, &me, sizeof me, x) == 0 && !memcmp(x, u, 16));
  struct passwd* p = getpwuid(me);
  CHECK(p != 0);
  CHECK(mbr_identifier_to_uuid(ID_TYPE_USERNAME, p->pw_name, strlen(p->pw_name), x) == 0 && !memcmp(x, u, 16));
  CHECK(mbr_identifier_to_uuid(ID_TYPE_USERNAME, "no-such-user-here", 17, x) == ENOENT);

  CHECK(mbr_gid_to_uuid(p->pw_gid, g) == 0);
  CHECK(mbr_check_membership(u, g, &is) == 0 && is == 1);
  int groups[256], count = 256;
  CHECK(getgrouplist(p->pw_name, (int)p->pw_gid, groups, &count) == 0 && count >= 1);
  CHECK(mbr_gid_to_uuid((gid_t)groups[count - 1], g) == 0 && mbr_check_membership(u, g, &is) == 0 && is == 1);
  CHECK(mbr_gid_to_uuid(54321, g) == 0 && mbr_check_membership(u, g, &is) == 0 && is == 0);
  CHECK(mbr_check_membership(g, u, &is) == ENOENT);
  CHECK(mbr_check_service_membership(u, "no-such-service", &is) == ENOENT);

  CHECK(mbr_string_to_sid("S-1-5-21-4294967295-7", &sid) == 0);
  CHECK(sid.sid_kind == 1 && sid.sid_authcount == 3 && sid.sid_authority[5] == 5 &&
        sid.sid_authorities[1] == 4294967295u);
  CHECK(mbr_sid_to_string(&sid, s) == 0 && !strcmp(s, "S-1-5-21-4294967295-7"));
  CHECK(mbr_string_to_sid("S-1-", &back) == EINVAL && mbr_string_to_sid("S-1-5-4294967296", &back) == EINVAL &&
        mbr_string_to_sid("X-1-5", &back) == EINVAL);
  CHECK(mbr_sid_to_uuid(&sid, x) == ENOENT && mbr_uuid_to_sid(u, &back) == ENOENT);
  return 0;
}
