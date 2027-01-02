/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The ACL functions of sys/acl.h. ACLs exist in memory only: a file has none (acl_get_* fails with ENOENT, as for a
   file without an ACL on macOS), setting an empty ACL succeeds and a non-empty one fails with ENOTSUP.
   The external form is the kauth_filesec of sys/kauth.h, big-endian from acl_copy_ext and in the host's order from
   acl_copy_ext_native. The text form is "!#acl 1" and a line per entry:
   (user|group):UUID:name:id:(allow|deny)[,flag...][:permission[,permission...]]
   Name and id are known for the UUIDs that stand for a user or group of the host (there is no directory service);
   for the others the line begins with "user" and leaves both empty.
   Accepted values, errno and the text are those of macOS 26 (tests/selftest/fs-acl-print.c). */
#include <errno.h>
#include <grp.h>
#include <pwd.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h> /* before sys/acl.h: older SDKs need it */
#include <sys/acl.h>
#include <sys/stat.h>

#ifndef ENOTSUP
#define ENOTSUP 45
#endif

#define MAX_ENTRIES 128
#define TYPE_EXTENDED 0x100
#define ACL_MAGIC 0x61636c31u
#define ENTRY_MAGIC 0x61636531u
#define FILESEC_MAGIC 0x012cc16du
#define HEADER_SIZE 44 /* KAUTH_FILESEC_SIZE(0) */
#define ENTRY_SIZE 24  /* struct kauth_ace */
#define ALLOW 1
#define DENY 2
#define PERMISSIONS 0x103ffeull
#define ENTRY_FLAGS 0x1f0u

/* magic and flags lead both structures: acl_get_flagset_np takes either. */
struct _acl_entry {
  uint32_t magic, flags;
  uint32_t tag;
  uint64_t perms;
  unsigned char qualifier[16];
};

struct _acl {
  uint32_t magic, flags;
  int count, next; /* next: the entry that ACL_NEXT_ENTRY returns */
  struct _acl_entry e[MAX_ENTRIES];
};

static int error(int e) {
  errno = e;
  return -1;
}

static void* null_error(int e) {
  errno = e;
  return NULL;
}

static int is_acl(const struct _acl* a) {
  return a && a->magic == ACL_MAGIC;
}

static int is_entry(const struct _acl_entry* e) {
  return e && e->magic == ENTRY_MAGIC;
}

acl_t acl_init(int count) {
  if (count < 0)
    return null_error(EINVAL);
  if (count > MAX_ENTRIES)
    return null_error(ENOMEM);

  struct _acl* a = calloc(1, sizeof *a);

  if (a)
    a->magic = ACL_MAGIC;
  return a;
}

acl_t acl_dup(acl_t a) {
  if (!is_acl(a))
    return null_error(EINVAL);

  struct _acl* n = malloc(sizeof *n);

  if (n)
    *n = *a;
  return n;
}

/* ACLs, texts and qualifiers are all single blocks of the heap. */
int acl_free(void* p) {
  free(p);
  return 0;
}

int acl_create_entry_np(acl_t* ap, acl_entry_t* ep, int at) {
  if (!ap || !is_acl(*ap) || !ep)
    return error(EINVAL);

  struct _acl* a = *ap;

  if (a->count == MAX_ENTRIES)
    return error(ENOMEM);
  if (at < 0 || at > a->count)
    at = a->count;
  memmove(&a->e[at + 1], &a->e[at], (size_t)(a->count - at) * sizeof a->e[0]);
  memset(&a->e[at], 0, sizeof a->e[0]);
  a->e[at].magic = ENTRY_MAGIC;
  a->count++;
  *ep = &a->e[at];
  return 0;
}

int acl_create_entry(acl_t* ap, acl_entry_t* ep) {
  return acl_create_entry_np(ap, ep, -1);
}

/* Unlike POSIX, Darwin returns 0 for an entry and -1 with EINVAL when there is none. */
int acl_get_entry(acl_t a, int id, acl_entry_t* ep) {
  if (!is_acl(a) || !ep)
    return error(EINVAL);

  int i = id == ACL_FIRST_ENTRY ? 0 : id == ACL_NEXT_ENTRY ? a->next : id == ACL_LAST_ENTRY ? a->count - 1 : id;

  if (i < 0 || i >= a->count)
    return error(EINVAL);
  a->next = i + 1;
  *ep = &a->e[i];
  return 0;
}

int acl_delete_entry(acl_t a, acl_entry_t e) {
  if (!is_acl(a) || !is_entry(e) || e < a->e || e >= a->e + a->count)
    return error(EINVAL);

  int i = (int)(e - a->e);

  memmove(e, e + 1, (size_t)(a->count - i - 1) * sizeof *e);
  a->count--;
  if (a->next > i)
    a->next--;
  return 0;
}

int acl_copy_entry(acl_entry_t to, acl_entry_t from) {
  if (!is_entry(to) || !is_entry(from) || to == from)
    return error(EINVAL);
  *to = *from;
  return 0;
}

int acl_get_tag_type(acl_entry_t e, acl_tag_t* tag) {
  if (!is_entry(e) || !tag)
    return error(EINVAL);
  *tag = (acl_tag_t)e->tag;
  return 0;
}

int acl_set_tag_type(acl_entry_t e, acl_tag_t tag) {
  if (!is_entry(e) || ((int)tag != ALLOW && (int)tag != DENY))
    return error(EINVAL);
  e->tag = (uint32_t)tag;
  return 0;
}

void* acl_get_qualifier(acl_entry_t e) {
  if (!is_entry(e) || (e->tag != ALLOW && e->tag != DENY))
    return null_error(EINVAL);

  void* q = malloc(sizeof e->qualifier);

  if (q)
    memcpy(q, e->qualifier, sizeof e->qualifier);
  return q;
}

int acl_set_qualifier(acl_entry_t e, const void* q) {
  if (!is_entry(e) || !q)
    return error(EINVAL);
  memcpy(e->qualifier, q, sizeof e->qualifier);
  return 0;
}

/* ---- permissions and flags ---- */

int acl_get_permset(acl_entry_t e, acl_permset_t* p) {
  if (!is_entry(e) || !p)
    return error(EINVAL);
  *p = (acl_permset_t)&e->perms;
  return 0;
}

int acl_set_permset(acl_entry_t e, acl_permset_t p) {
  if (!is_entry(e) || !p)
    return error(EINVAL);
  e->perms = *(uint64_t*)p;
  return 0;
}

int acl_clear_perms(acl_permset_t p) {
  if (!p)
    return error(EINVAL);
  *(uint64_t*)p = 0;
  return 0;
}

/* A permission argument may hold several permissions. */
static int bad_perm(acl_permset_t p, uint64_t perm) {
  return !p || (perm & ~PERMISSIONS);
}

int acl_add_perm(acl_permset_t p, acl_perm_t perm) {
  if (bad_perm(p, (uint64_t)perm))
    return error(EINVAL);
  *(uint64_t*)p |= (uint64_t)perm;
  return 0;
}

int acl_delete_perm(acl_permset_t p, acl_perm_t perm) {
  if (bad_perm(p, (uint64_t)perm))
    return error(EINVAL);
  *(uint64_t*)p &= ~(uint64_t)perm;
  return 0;
}

int acl_get_perm_np(acl_permset_t p, acl_perm_t perm) {
  if (bad_perm(p, (uint64_t)perm))
    return error(EINVAL);
  return (*(uint64_t*)p & (uint64_t)perm) != 0;
}

int acl_maximal_permset_mask_np(uint64_t* mask) {
  if (!mask)
    return error(EINVAL);
  *mask = PERMISSIONS;
  return 0;
}

int acl_get_permset_mask_np(acl_entry_t e, uint64_t* mask) {
  if (!is_entry(e) || !mask)
    return error(EINVAL);
  *mask = e->perms;
  return 0;
}

/* acl_permset_mask_t, which the iPhoneOS 4.2 SDK lacks */
int acl_set_permset_mask_np(acl_entry_t e, uint64_t mask) {
  if (!is_entry(e) || (mask & ~PERMISSIONS))
    return error(EINVAL);
  e->perms = mask;
  return 0;
}

int acl_get_flagset_np(void* obj, acl_flagset_t* f) {
  if (!f || (!is_acl(obj) && !is_entry(obj)))
    return error(EINVAL);
  *f = (acl_flagset_t)&((struct _acl_entry*)obj)->flags;
  return 0;
}

int acl_set_flagset_np(void* obj, acl_flagset_t f) {
  if (!f || (!is_acl(obj) && !is_entry(obj)))
    return error(EINVAL);
  ((struct _acl_entry*)obj)->flags = *(uint32_t*)f;
  return 0;
}

int acl_clear_flags_np(acl_flagset_t f) {
  if (!f)
    return error(EINVAL);
  *(uint32_t*)f = 0;
  return 0;
}

/* The flag functions take any value. */
int acl_add_flag_np(acl_flagset_t f, acl_flag_t flag) {
  if (!f)
    return error(EINVAL);
  *(uint32_t*)f |= (uint32_t)flag;
  return 0;
}

int acl_delete_flag_np(acl_flagset_t f, acl_flag_t flag) {
  if (!f)
    return error(EINVAL);
  *(uint32_t*)f &= ~(uint32_t)flag;
  return 0;
}

int acl_get_flag_np(acl_flagset_t f, acl_flag_t flag) {
  if (!f)
    return error(EINVAL);
  return (*(uint32_t*)f & (uint32_t)flag) != 0;
}

int acl_valid(acl_t a) {
  if (!is_acl(a) || a->count > MAX_ENTRIES)
    return error(EINVAL);

  for (int i = 0; i < a->count; i++)
    if (a->e[i].tag && a->e[i].tag != ALLOW && a->e[i].tag != DENY) /* 0: not set yet */
      return error(EINVAL);
  return 0;
}

int acl_calc_mask(acl_t* a) {
  (void)a;
  return error(ENOTSUP);
}

/* ---- external form ---- */

ssize_t acl_size(acl_t a) {
  if (!is_acl(a))
    return error(EINVAL);
  return HEADER_SIZE + (ssize_t)a->count * ENTRY_SIZE;
}

static void put32(unsigned char* p, uint32_t v, int big) {
  if (big)
    v = __builtin_bswap32(v);
  memcpy(p, &v, 4);
}

static uint32_t get32(const unsigned char* p, int big) {
  uint32_t v;

  memcpy(&v, p, 4);
  return big ? __builtin_bswap32(v) : v;
}

static ssize_t copy_ext(void* buf, acl_t a, ssize_t size, int big) {
  ssize_t need = acl_size(a);
  unsigned char* p = buf;

  if (need < 0 || !buf)
    return error(EINVAL);
  if (size < need)
    return error(ERANGE);
  memset(p, 0, HEADER_SIZE);
  put32(p, FILESEC_MAGIC, big);
  put32(p + 36, (uint32_t)a->count, big);
  put32(p + 40, a->flags, big);
  p += HEADER_SIZE;

  for (int i = 0; i < a->count; i++, p += ENTRY_SIZE) {
    memcpy(p, a->e[i].qualifier, 16);
    put32(p + 16, a->e[i].tag | (a->e[i].flags & ~0xfu), big); /* the low bits hold the tag */
    put32(p + 20, (uint32_t)a->e[i].perms, big);
  }

  return need;
}

static acl_t copy_int(const void* buf, int big) {
  const unsigned char* p = buf;

  if (!p || get32(p, big) != FILESEC_MAGIC)
    return null_error(EINVAL);

  uint32_t count = get32(p + 36, big);

  if (count == (uint32_t)-1) /* KAUTH_FILESEC_NOACL */
    return null_error(EINVAL);
  if (count > MAX_ENTRIES)
    return null_error(ENOMEM);

  struct _acl* a = acl_init((int)count);

  if (!a)
    return NULL;
  a->flags = get32(p + 40, big);
  a->count = (int)count;
  p += HEADER_SIZE;

  for (uint32_t i = 0; i < count; i++, p += ENTRY_SIZE) {
    struct _acl_entry* e = &a->e[i];
    uint32_t kind = get32(p + 16, big);

    e->magic = ENTRY_MAGIC;
    memcpy(e->qualifier, p, 16);
    e->tag = kind & 0xf;
    e->flags = kind & ~0xfu;
    e->perms = get32(p + 20, big);
  }

  return a;
}

ssize_t acl_copy_ext(void* buf, acl_t a, ssize_t size) {
  return copy_ext(buf, a, size, 1);
}

ssize_t acl_copy_ext_native(void* buf, acl_t a, ssize_t size) {
  return copy_ext(buf, a, size, 0);
}

acl_t acl_copy_int(const void* buf) {
  return copy_int(buf, 1);
}

acl_t acl_copy_int_native(const void* buf) {
  return copy_int(buf, 0);
}

/* ---- text form ---- */

struct name {
  uint32_t bit;
  const char* name;
};

static const struct name permission_names[] = {
    {1 << 1, "read"},          {1 << 2, "write"},          {1 << 3, "execute"},      {1 << 4, "delete"},
    {1 << 5, "append"},        {1 << 6, "delete_child"},   {1 << 7, "readattr"},     {1 << 8, "writeattr"},
    {1 << 9, "readextattr"},   {1 << 10, "writeextattr"},  {1 << 11, "readsecurity"}, {1 << 12, "writesecurity"},
    {1 << 13, "chown"},        {1 << 20, "synchronize"},   {0, 0}};
static const struct name flag_names[] = {
    {1, "defer_inherit"},          {1 << 17, "no_inherit"},      {1 << 4, "inherited"},
    {1 << 5, "file_inherit"},      {1 << 6, "directory_inherit"}, {1 << 7, "limit_inherit"},
    {1 << 8, "only_inherit"},      {0, 0}};

/* The UUIDs that macOS gives a user or group without a directory record: these 12 bytes and the id. */
static const unsigned char user_prefix[12] = {0xff, 0xff, 0xee, 0xee, 0xdd, 0xdd, 0xcc, 0xcc, 0xbb, 0xbb, 0xaa, 0xaa};
static const unsigned char group_prefix[12] = {0xab, 0xcd, 0xef, 0xab, 0xcd, 0xef, 0xab, 0xcd, 0xef, 0xab, 0xcd, 0xef};

struct text {
  char* s;
  size_t len, cap;
};

static void add(struct text* t, const char* s) {
  size_t n = strlen(s);

  if (!t->s)
    return;

  if (t->len + n + 1 > t->cap) {
    char* g = realloc(t->s, t->cap = (t->len + n + 1) * 2);

    if (!g) {
      free(t->s);
      t->s = NULL;
      return;
    }

    t->s = g;
  }

  memcpy(t->s + t->len, s, n + 1);
  t->len += n;
}

static void add_names(struct text* t, const struct name* names, uint32_t bits, int* first) {
  for (; names->name; names++)
    if (bits & names->bit) {
      if (!*first)
        add(t, ",");
      *first = 0;
      add(t, names->name);
    }
}

static void add_entry(struct text* t, const struct _acl_entry* e) {
  static const char hex[] = "0123456789ABCDEF";
  const unsigned char* q = e->qualifier;
  uint32_t id = (uint32_t)q[12] << 24 | (uint32_t)q[13] << 16 | (uint32_t)q[14] << 8 | q[15];
  char uuid[37], number[16];
  const char* name = NULL;
  int o = 0, first = 0, group = 0;

  for (int i = 0; i < 16; i++) {
    if (i == 4 || i == 6 || i == 8 || i == 10)
      uuid[o++] = '-';
    uuid[o++] = hex[q[i] >> 4];
    uuid[o++] = hex[q[i] & 15];
  }

  uuid[o] = 0;

  if (!memcmp(q, user_prefix, 12)) {
    struct passwd* p = getpwuid(id);

    name = p ? p->pw_name : NULL;
  } else if (!memcmp(q, group_prefix, 12)) {
    struct group* g = getgrgid(id);

    name = g ? g->gr_name : NULL;
    group = g != NULL;
  }

  add(t, group ? "group:" : "user:");
  add(t, uuid);
  add(t, ":");
  add(t, name ? name : "");
  add(t, ":");

  if (name) {
    snprintf(number, sizeof number, "%u", (unsigned)id);
    add(t, number);
  }

  add(t, e->tag == DENY ? ":deny" : ":allow");
  add_names(t, flag_names, e->flags & ENTRY_FLAGS, &first);

  if (e->perms) {
    add(t, ":");
    first = 1;
    add_names(t, permission_names, (uint32_t)e->perms, &first);
  }

  add(t, "\n");
}

char* acl_to_text(acl_t a, ssize_t* len) {
  if (acl_valid(a))
    return NULL;

  struct text t = {malloc(64), 0, 64};
  int first = 0;

  add(&t, "!#acl 1");

  if (a->flags) {
    add(&t, " ");
    first = 1;
    add_names(&t, flag_names, a->flags, &first);
  }

  add(&t, "\n");

  for (int i = 0; i < a->count; i++)
    if (a->e[i].tag)
      add_entry(&t, &a->e[i]);

  if (!t.s)
    return null_error(ENOMEM);
  if (len)
    *len = (ssize_t)t.len;
  return t.s;
}

/* The bits of a comma separated list; -1 for an unknown name. */
static int parse_names(const struct name* names, char* list, uint32_t* bits) {
  char* word;

  while ((word = strsep(&list, ","))) {
    const struct name* n = names;

    if (!*word)
      continue;
    while (n->name && strcmp(n->name, word))
      n++;
    if (!n->name)
      return -1;
    *bits |= n->bit;
  }

  return 0;
}

static int hex_digit(char c) {
  return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* A UUID in its usual form; the zero UUID otherwise. */
static void parse_uuid(unsigned char* q, const char* s) {
  unsigned char u[16];
  int n = 0;

  if (strlen(s) != 36)
    return;

  for (int i = 0; i < 36; i++) {
    if (i == 8 || i == 13 || i == 18 || i == 23) {
      if (s[i] != '-')
        return;
      continue;
    }

    int v = hex_digit(s[i]);

    if (v < 0)
      return;
    if (n % 2)
      u[n / 2] |= (unsigned char)v;
    else
      u[n / 2] = (unsigned char)(v << 4);
    n++;
  }

  memcpy(q, u, 16);
}

/* The UUID counts first, then the name, then the id. An unknown user or group gives the zero UUID, which Q holds. */
static int parse_qualifier(unsigned char* q, int group, const char* uuid, const char* name, const char* id) {
  if (*uuid) {
    parse_uuid(q, uuid);
    return 0;
  }

  if (!*name && !*id)
    return -1;

  uint32_t v;

  if (group) {
    struct group* g = *name ? getgrnam(name) : getgrgid((gid_t)strtoul(id, NULL, 10));

    if (!g)
      return 0;
    v = g->gr_gid;
  } else {
    struct passwd* p = *name ? getpwnam(name) : getpwuid((uid_t)strtoul(id, NULL, 10));

    if (!p)
      return 0;
    v = p->pw_uid;
  }

  memcpy(q, group ? group_prefix : user_prefix, 12);
  q[12] = (unsigned char)(v >> 24);
  q[13] = (unsigned char)(v >> 16);
  q[14] = (unsigned char)(v >> 8);
  q[15] = (unsigned char)v;
  return 0;
}

static int parse_entry(struct _acl* a, char* line) {
  char* field[6] = {0};
  int n = 0;

  while (n < 6 && (field[n] = strsep(&line, ":")))
    n++;
  if (n < 5) /* the permissions may be left out, further fields are ignored */
    return -1;

  int group = !strcmp(field[0], "group");

  if (!group && strcmp(field[0], "user"))
    return -1;

  acl_entry_t e;

  if (acl_create_entry(&a, &e) || parse_qualifier(e->qualifier, group, field[1], field[2], field[3]))
    return -1;

  char* kind = strsep(&field[4], ",");

  if (!strcmp(kind, "allow"))
    e->tag = ALLOW;
  else if (!strcmp(kind, "deny"))
    e->tag = DENY;
  else
    return -1;

  uint32_t perms = 0;

  if ((field[4] && parse_names(flag_names, field[4], &e->flags)) ||
      (field[5] && parse_names(permission_names, field[5], &perms)))
    return -1;
  e->perms = perms;
  return 0;
}

acl_t acl_from_text(const char* text) {
  if (!text)
    return null_error(EINVAL);

  char* copy = strdup(text);
  struct _acl* a = acl_init(0);
  char *rest = copy, *line;

  if (!copy || !a) {
    free(copy);
    free(a);
    return NULL;
  }

  line = strsep(&rest, "\n");

  if (strncmp(line, "!#acl 1", 7) || (line[7] == ' ' && parse_names(flag_names, line + 8, &a->flags)))
    goto invalid;

  while ((line = strsep(&rest, "\n")))
    if (*line && parse_entry(a, line))
      goto invalid;

  free(copy);
  return a;

invalid:
  free(copy);
  free(a);
  return null_error(EINVAL);
}

/* ---- files: none of them has an ACL ---- */

static acl_t no_acl(int r, acl_type_t type) {
  if ((int)type != TYPE_EXTENDED)
    return null_error(EINVAL);
  return r ? NULL : null_error(ENOENT);
}

acl_t acl_get_file(const char* path, acl_type_t type) {
  struct stat s;

  return no_acl((int)type == TYPE_EXTENDED ? stat(path, &s) : 0, type);
}

acl_t acl_get_link_np(const char* path, acl_type_t type) {
  struct stat s;

  return no_acl((int)type == TYPE_EXTENDED ? lstat(path, &s) : 0, type);
}

acl_t acl_get_fd_np(int fd, acl_type_t type) {
  struct stat s;

  return no_acl((int)type == TYPE_EXTENDED ? fstat(fd, &s) : 0, type);
}

acl_t acl_get_fd(int fd) {
  return acl_get_fd_np(fd, (acl_type_t)TYPE_EXTENDED);
}

/* The type does not matter here. R is the result of the stat call of the file, made before: an unknown file is
   reported first. */
static int set_acl(int r, acl_t a) {
  if (!is_acl(a))
    return error(EINVAL);
  if (r)
    return -1;
  return a->count ? error(ENOTSUP) : 0;
}

int acl_set_file(const char* path, acl_type_t type, acl_t a) {
  struct stat s;

  (void)type;
  return set_acl(stat(path, &s), a);
}

/* A symbolic link itself cannot have an ACL. */
int acl_set_link_np(const char* path, acl_type_t type, acl_t a) {
  struct stat s;
  int r = lstat(path, &s);

  (void)type;
  return !r && S_ISLNK(s.st_mode) ? error(ENOTSUP) : set_acl(r, a);
}

int acl_set_fd_np(int fd, acl_t a, acl_type_t type) {
  struct stat s;

  (void)type;
  return set_acl(fstat(fd, &s), a);
}

int acl_set_fd(int fd, acl_t a) {
  return acl_set_fd_np(fd, a, (acl_type_t)TYPE_EXTENDED);
}

/* macOS has these two but does not implement them. */
int acl_valid_file_np(const char* path, acl_type_t type, acl_t a) {
  (void)path, (void)type, (void)a;
  return error(ENOTSUP);
}

int acl_valid_fd_np(int fd, acl_type_t type, acl_t a) {
  (void)fd, (void)type, (void)a;
  return error(ENOTSUP);
}

int acl_delete_def_file(const char* path) {
  (void)path;
  return error(ENOTSUP);
}
