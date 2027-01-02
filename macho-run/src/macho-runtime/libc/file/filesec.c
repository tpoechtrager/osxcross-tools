/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* filesec_t and the calls that take one: statx_np and its relatives, openx_np, mkdirx_np, mkfifox_np, chmodx_np.
   There are no ACLs on files (acl.c): a non-empty ACL fails with ENOTSUP before anything is changed.
   As on macOS 26 (tests/selftest/fs-filesec-print.c): without a FILESEC_MODE, files and directories are created
   with mode 0, a NULL filesec_t stands for an empty one where a file is created or only stat'ed, and
   filesec_query_property sets VALID to a bit of the property. */
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h> /* before sys/acl.h: older SDKs need it */
#include <sys/acl.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef ENOTSUP
#define ENOTSUP 45
#endif

/* The values of filesec_property_t and the special values of filesec_set_property (sys/fcntl.h). */
enum { P_OWNER = 1, P_GROUP = 2, P_UUID = 3, P_MODE = 4, P_ACL = 5, P_GRPUUID = 6 };
#define REMOVE_ACL ((void*)1)
/* acl_size of an ACL without entries (KAUTH_FILESEC_SIZE(0)) */
#define EMPTY_ACL_SIZE 44

struct _filesec {
  unsigned set; /* bit P of each property that has a value */
  uid_t owner;
  gid_t group;
  mode_t mode;
  unsigned char uuid[16], grpuuid[16];
  acl_t acl; /* set with the P_ACL bit */
};

#define HAS(f, p) ((f) && (((f)->set >> (p)) & 1))

filesec_t filesec_init(void) {
  return calloc(1, sizeof(struct _filesec));
}

void filesec_free(filesec_t f) {
  if (!f)
    return;
  if (f->acl)
    acl_free(f->acl);
  free(f);
}

filesec_t filesec_dup(filesec_t f) {
  filesec_t n;

  if (!f) {
    errno = EINVAL;
    return NULL;
  }

  if (!(n = malloc(sizeof *n)))
    return NULL;
  *n = *f;

  if (f->acl && !(n->acl = acl_dup(f->acl))) {
    free(n);
    return NULL;
  }

  return n;
}

static int property_size(int property) {
  switch (property) {
    case P_OWNER: return sizeof(uid_t);
    case P_GROUP: return sizeof(gid_t);
    case P_MODE: return sizeof(mode_t);
    case P_UUID:
    case P_GRPUUID: return 16;
    case P_ACL: return sizeof(acl_t);
  }

  return 0;
}

static void* property_at(filesec_t f, int property) {
  switch (property) {
    case P_OWNER: return &f->owner;
    case P_GROUP: return &f->group;
    case P_MODE: return &f->mode;
    case P_UUID: return f->uuid;
    case P_GRPUUID: return f->grpuuid;
  }

  return &f->acl;
}

static void unset(filesec_t f, int property) {
  if (property == P_ACL && f->acl) {
    acl_free(f->acl);
    f->acl = NULL;
  }

  f->set &= ~(1u << property);
}

int filesec_get_property(filesec_t f, filesec_property_t property, void* value) {
  if (!f || !value || !property_size(property)) {
    errno = EINVAL;
    return -1;
  }

  if (!HAS(f, property)) {
    errno = ENOENT;
    return -1;
  }

  if (property == P_ACL) { /* the caller frees its copy */
    acl_t copy = acl_dup(f->acl);

    if (!copy)
      return -1;
    memcpy(value, &copy, sizeof copy);
  } else {
    memcpy(value, property_at(f, property), (size_t)property_size(property));
  }

  return 0;
}

int filesec_query_property(filesec_t f, filesec_property_t property, int* valid) {
  if (!f || !valid || !property_size(property)) {
    errno = EINVAL;
    return -1;
  }

  static const int bit[] = {0, 1, 2, 4, 16, 32, 8}; /* by property */

  *valid = HAS(f, property) ? bit[property] : 0;
  return 0;
}

int filesec_set_property(filesec_t f, filesec_property_t property, const void* value) {
  if (!f || !property_size(property) || (value == REMOVE_ACL && property != P_ACL)) {
    errno = EINVAL;
    return -1;
  }

  if (!value) {
    unset(f, property);
    return 0;
  }

  if (property == P_ACL) {
    acl_t copy, from;

    if (value != REMOVE_ACL) {
      memcpy(&from, value, sizeof from);
      copy = acl_dup(from);
    } else {
      copy = acl_init(0); /* the getter returns an empty ACL */
    }

    if (!copy)
      return -1;

    unset(f, property);
    f->acl = copy;
  } else {
    memcpy(property_at(f, property), value, (size_t)property_size(property));
  }

  f->set |= 1u << property;
  return 0;
}

int filesec_unset_property(filesec_t f, filesec_property_t property) {
  if (!f || !property_size(property)) {
    errno = EINVAL;
    return -1;
  }

  unset(f, property);
  return 0;
}

/* -1 with errno when F cannot be applied to a file. */
static int applicable(filesec_t f) {
  if (f && f->acl && acl_size(f->acl) > EMPTY_ACL_SIZE) {
    errno = ENOTSUP;
    return -1;
  }

  return 0;
}

static uid_t owner_of(filesec_t f) {
  return HAS(f, P_OWNER) ? f->owner : (uid_t)-1;
}

static gid_t group_of(filesec_t f) {
  return HAS(f, P_GROUP) ? f->group : (gid_t)-1;
}

int openx_np(const char* path, int flags, filesec_t f) {
  if (applicable(f))
    return -1;

  mode_t mode = HAS(f, P_MODE) ? f->mode & 07777 : 0;

  if (!(flags & O_CREAT))
    return open(path, flags);

  /* The owner is that of a file that this call creates. */
  int fd = open(path, flags | O_EXCL, mode);

  if (fd < 0)
    return errno == EEXIST && !(flags & O_EXCL) ? open(path, flags, mode) : -1;

  if ((HAS(f, P_OWNER) || HAS(f, P_GROUP)) && fchown(fd, owner_of(f), group_of(f))) {
    int saved = errno;

    close(fd);
    unlink(path);
    errno = saved;
    return -1;
  }

  return fd;
}

static int created(const char* path, filesec_t f, int directory) {
  if ((HAS(f, P_OWNER) || HAS(f, P_GROUP)) && chown(path, owner_of(f), group_of(f))) {
    int saved = errno;

    if (directory)
      rmdir(path);
    else
      unlink(path);
    errno = saved;
    return -1;
  }

  return 0;
}

int mkdirx_np(const char* path, filesec_t f) {
  if (applicable(f) || mkdir(path, HAS(f, P_MODE) ? f->mode & 07777 : 0))
    return -1;
  return created(path, f, 1);
}

int mkfifox_np(const char* path, filesec_t f) {
  if (applicable(f) || mkfifo(path, HAS(f, P_MODE) ? f->mode & 07777 : 0))
    return -1;
  return created(path, f, 0);
}

int chmodx_np(const char* path, filesec_t f) {
  struct stat st;

  if (!f) {
    errno = EINVAL;
    return -1;
  }

  if (applicable(f) || stat(path, &st))
    return -1;
  if ((HAS(f, P_OWNER) || HAS(f, P_GROUP)) && chown(path, owner_of(f), group_of(f)))
    return -1;
  return HAS(f, P_MODE) ? chmod(path, f->mode & 07777) : 0;
}

int fchmodx_np(int fd, filesec_t f) {
  struct stat st;

  if (!f) {
    errno = EINVAL;
    return -1;
  }

  if (applicable(f) || fstat(fd, &st))
    return -1;
  if ((HAS(f, P_OWNER) || HAS(f, P_GROUP)) && fchown(fd, owner_of(f), group_of(f)))
    return -1;
  return HAS(f, P_MODE) ? fchmod(fd, f->mode & 07777) : 0;
}

/* Owner, group and mode of the file; no ACL and no UUIDs. */
static int report(int r, const struct stat* s, filesec_t f) {
  if (r || !f)
    return r;

  unset(f, P_ACL);
  unset(f, P_UUID);
  unset(f, P_GRPUUID);
  f->owner = s->st_uid;
  f->group = s->st_gid;
  f->mode = s->st_mode;
  f->set |= 1u << P_OWNER | 1u << P_GROUP | 1u << P_MODE;
  return 0;
}

int statx_np(const char* path, struct stat* s, filesec_t f) {
  return report(stat(path, s), s, f);
}

int lstatx_np(const char* path, struct stat* s, filesec_t f) {
  return report(lstat(path, s), s, f);
}

int fstatx_np(int fd, struct stat* s, filesec_t f) {
  return report(fstat(fd, s), s, f);
}
