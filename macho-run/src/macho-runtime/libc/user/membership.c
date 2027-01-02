/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* <membership.h> without a directory service. A user or group has the UUID that macOS gives one without a directory
   record (acl.c knows the same ones), names and group members come from the user database of the host, and there are no
   SIDs: the calls that need one return ENOENT. */
#include <errno.h>
#include <grp.h>
/* The iPhoneOS 4.2 SDK declares mbr_check_membership without const. */
#define mbr_check_membership mbr_check_membership_of_the_header
#include <membership.h>
#undef mbr_check_membership
#include <pwd.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef ID_TYPE_UUID /* not in the iPhoneOS 4.2 SDK */
#define ID_TYPE_UUID 6
#endif

static const unsigned char user_prefix[12] = {0xff, 0xff, 0xee, 0xee, 0xdd, 0xdd, 0xcc, 0xcc, 0xbb, 0xbb, 0xaa, 0xaa};
static const unsigned char group_prefix[12] = {0xab, 0xcd, 0xef, 0xab, 0xcd, 0xef, 0xab, 0xcd, 0xef, 0xab, 0xcd, 0xef};

static int to_uuid(const unsigned char* prefix, uint32_t id, unsigned char* uu) {
  memcpy(uu, prefix, 12);

  for (int i = 0; i < 4; i++)
    uu[12 + i] = (unsigned char)(id >> (24 - 8 * i));

  return 0;
}

int mbr_uid_to_uuid(uid_t uid, uuid_t uu) {
  return to_uuid(user_prefix, uid, uu);
}

int mbr_gid_to_uuid(gid_t gid, uuid_t uu) {
  return to_uuid(group_prefix, gid, uu);
}

int mbr_uuid_to_id(const uuid_t uu, id_t* id, int* type) {
  if (!memcmp(uu, user_prefix, 12))
    *type = ID_TYPE_UID;
  else if (!memcmp(uu, group_prefix, 12))
    *type = ID_TYPE_GID;
  else
    return ENOENT;

  *id = (id_t)uu[12] << 24 | (id_t)uu[13] << 16 | (id_t)uu[14] << 8 | uu[15];
  return 0;
}

int mbr_identifier_to_uuid(int type, const void* identifier, size_t size, uuid_t uu) {
  switch (type) {
    case ID_TYPE_UID:
    case ID_TYPE_GID: {
      uint32_t id;

      if (size < sizeof id)
        return EINVAL;

      memcpy(&id, identifier, sizeof id);
      return type == ID_TYPE_UID ? mbr_uid_to_uuid(id, uu) : mbr_gid_to_uuid(id, uu);
    }
    case ID_TYPE_USERNAME:
    case ID_TYPE_GROUPNAME: {
      char name[256];

      if (size >= sizeof name)
        return ENOENT;

      memcpy(name, identifier, size); /* SIZE may or may not count the terminating NUL */
      name[size] = 0;

      if (type == ID_TYPE_USERNAME) {
        struct passwd* p = getpwnam(name);

        return p ? mbr_uid_to_uuid(p->pw_uid, uu) : ENOENT;
      }

      struct group* g = getgrnam(name);

      return g ? mbr_gid_to_uuid(g->gr_gid, uu) : ENOENT;
    }
    case ID_TYPE_UUID:
      if (size < sizeof(uuid_t))
        return EINVAL;

      memcpy(uu, identifier, sizeof(uuid_t));
      return 0;
    default:
      return ENOENT;
  }
}

int mbr_sid_to_uuid(const nt_sid_t* sid, uuid_t uu) {
  (void)sid;
  (void)uu;
  return ENOENT;
}

int mbr_uuid_to_sid(const uuid_t uu, nt_sid_t* sid) {
  (void)uu;
  (void)sid;
  return ENOENT;
}

/* "S-revision-authority-subauthority...", the authority a 48-bit number in big-endian bytes. */
int mbr_sid_to_string(const nt_sid_t* sid, char* string) {
  uint64_t authority = 0;

  if (sid->sid_authcount > NTSID_MAX_AUTHORITIES)
    return EINVAL;

  for (int i = 0; i < 6; i++)
    authority = authority << 8 | sid->sid_authority[i];

  int n = sprintf(string, "S-%u-%llu", sid->sid_kind, (unsigned long long)authority);

  for (int i = 0; i < sid->sid_authcount; i++)
    n += sprintf(string + n, "-%u", (unsigned)sid->sid_authorities[i]);

  return 0;
}

/* The decimal number at *S, at most MAX; moves *S behind it. */
static int number(const char** s, uint64_t max, uint64_t* value) {
  const char* p = *s;
  uint64_t v = 0;

  if (*p < '0' || *p > '9')
    return 0;

  for (; *p >= '0' && *p <= '9'; p++)
    if ((v = v * 10 + (uint64_t)(*p - '0')) > max)
      return 0;

  *s = p;
  *value = v;
  return 1;
}

int mbr_string_to_sid(const char* string, nt_sid_t* sid) {
  nt_sid_t out;
  uint64_t v;
  const char* p = string;

  memset(&out, 0, sizeof out);

  if (strncmp(p, "S-", 2))
    return EINVAL;

  p += 2;

  if (!number(&p, 0xff, &v) || *p++ != '-')
    return EINVAL;

  out.sid_kind = (uint8_t)v;

  if (!number(&p, 0xffffffffffffULL, &v))
    return EINVAL;

  for (int i = 0; i < 6; i++)
    out.sid_authority[i] = (uint8_t)(v >> (40 - 8 * i));

  while (*p == '-') {
    p++;

    if (out.sid_authcount == NTSID_MAX_AUTHORITIES || !number(&p, 0xffffffffULL, &v))
      return EINVAL;

    out.sid_authorities[out.sid_authcount++] = (uint32_t)v;
  }

  if (*p)
    return EINVAL;

  *sid = out;
  return 0;
}

static int member(uid_t uid, gid_t gid) {
  struct passwd* p = getpwuid(uid);
  int* groups = NULL;
  int found = 0;

  if (!p)
    return 0;

  /* getgrouplist fails while the list is too small */
  for (int max = 32; max <= 1 << 16; max *= 2) {
    int count = max;
    int* grown = realloc(groups, (size_t)max * sizeof *groups);

    if (!grown)
      break;

    groups = grown;

    if (getgrouplist(p->pw_name, (int)p->pw_gid, groups, &count) >= 0) {
      for (int i = 0; i < count; i++)
        found |= (gid_t)groups[i] == gid;
      break;
    }
  }

  free(groups);
  return found || p->pw_gid == gid;
}

int mbr_check_membership(const uuid_t user, const uuid_t group, int* ismember) {
  id_t uid, gid;
  int user_type, group_type;

  if (mbr_uuid_to_id(user, &uid, &user_type) || mbr_uuid_to_id(group, &gid, &group_type) || user_type != ID_TYPE_UID ||
      group_type != ID_TYPE_GID)
    return ENOENT;

  *ismember = member(uid, gid);
  return 0;
}

/* ENOENT: the host has no access group for the service, which callers take as "not restricted". */
int mbr_check_service_membership(const uuid_t user, const char* service, int* ismember) {
  char name[256];
  id_t uid;
  int type, found = 0, result = 0;

  if (mbr_uuid_to_id(user, &uid, &type) || type != ID_TYPE_UID ||
      (size_t)snprintf(name, sizeof name, "com.apple.access_%s", service) >= sizeof name)
    return ENOENT;

  const char* names[] = {name, "com.apple.access_all_services"};

  for (int i = 0; i < 2; i++) {
    struct group* g = getgrnam(names[i]);

    if (g) {
      found = 1;
      result |= member(uid, g->gr_gid);
    }
  }

  if (!found)
    return ENOENT;

  *ismember = result;
  return 0;
}
