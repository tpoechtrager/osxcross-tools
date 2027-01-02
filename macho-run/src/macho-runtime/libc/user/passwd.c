/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The user and group databases: /etc/passwd and /etc/group of the host, read again for every lookup. A name or id
   that is not there gives NULL with errno unchanged (0 from the _r calls), as on macOS 26; a buffer that is too small
   gives ERANGE. pw_class is empty, pw_change and pw_expire are 0. The shells of getusershell come from /etc/shells
   (without one: /bin/sh and /bin/csh, as in BSD). */
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <mrun-old-sdk.h>

#define MAXFIELDS 7
#define MAXMEM 256

/* The whole file, NUL-terminated (NULL if it cannot be read). The caller frees it. */
static char* read_file(const char* path) {
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  size_t n = 0, cap = 4096;
  char* buf;
  ssize_t r;

  if (fd < 0)
    return NULL;
  buf = malloc(cap + 1);
  while (buf && (r = read(fd, buf + n, cap - n)) > 0) {
    n += (size_t)r;
    if (n == cap) {
      char* b = realloc(buf, 2 * cap + 1);

      if (!b) {
        free(buf);
        buf = NULL;
        break;
      }
      buf = b;
      cap *= 2;
    }
  }
  close(fd);
  if (buf)
    buf[n] = 0;
  return buf;
}

/* Splits the line at *pos into fields at ':', NUL-terminates them and moves *pos to the next line. Returns the number
   of fields; comment lines and empty lines give 0. */
static int next_line(char** pos, char* f[MAXFIELDS]) {
  char* s = *pos;
  char* e = strchr(s, '\n');
  int n = 0;

  if (e)
    *e = 0, *pos = e + 1;
  else
    *pos = s + strlen(s);
  if (*s == '#' || !*s)
    return 0;
  f[n++] = s;
  for (; *s && n < MAXFIELDS; s++)
    if (*s == ':') {
      *s = 0;
      f[n++] = s + 1;
    }
  return n;
}

/* Copies s into the buffer at *p (with room up to end); NULL if it does not fit. */
static char* put(char** p, char* end, const char* s) {
  size_t n = strlen(s) + 1;
  char* d = *p;

  if ((size_t)(end - d) < n)
    return NULL;
  memcpy(d, s, n);
  *p += n;
  return d;
}

/* ---- passwd ---- */
/* pw_passwd as Darwin shows it: "********" for an account that can log in with a password, "*" for the others.
   The hash is in /etc/shadow on Linux, which a program cannot read; an account with a login shell counts as one
   with a password. */
static const char* passwd_field(const char* hash, const char* shell) {
  size_t n = strlen(shell);

  if (*hash == '*' || *hash == '!' || (n >= 7 && !strcmp(shell + n - 7, "nologin")) || (n >= 5 && !strcmp(shell + n - 5, "false")))
    return "*";
  return "********";
}

/* f: name, password, uid, gid, gecos, home, shell. Returns 0 or ERANGE. */
static int fill_passwd(char* f[MAXFIELDS], struct passwd* pw, char* buf, size_t size) {
  char *p = buf, *end = buf + size;

  memset(pw, 0, sizeof *pw);
  if (!(pw->pw_name = put(&p, end, f[0])) || !(pw->pw_passwd = put(&p, end, passwd_field(f[1], f[6]))) ||
      !(pw->pw_class = put(&p, end, "")) || !(pw->pw_gecos = put(&p, end, f[4])) ||
      !(pw->pw_dir = put(&p, end, f[5])) || !(pw->pw_shell = put(&p, end, f[6])))
    return ERANGE;
  pw->pw_uid = (uid_t)strtoul(f[2], NULL, 10);
  pw->pw_gid = (gid_t)strtoul(f[3], NULL, 10);
  return 0;
}

/* The entry with the name (if name is set) or the uid. 0 with *out NULL if there is none. */
static int find_passwd(const char* name, uid_t uid, struct passwd* pw, char* buf, size_t size, struct passwd** out) {
  char *file = read_file("/etc/passwd"), *pos = file, *f[MAXFIELDS];
  int e = 0;

  *out = NULL;
  while (pos && *pos) {
    if (next_line(&pos, f) != 7)
      continue;
    if (name ? !strcmp(f[0], name) : (uid_t)strtoul(f[2], NULL, 10) == uid) {
      if (!(e = fill_passwd(f, pw, buf, size)))
        *out = pw;
      break;
    }
  }
  free(file);
  return e;
}

static struct passwd pw_static;
static char pw_buf[4096];
static char* pw_file;
static char* pw_pos;

int getpwnam_r(const char* name, struct passwd* pw, char* buf, size_t size, struct passwd** out) {
  return find_passwd(name, 0, pw, buf, size, out);
}

int getpwuid_r(uid_t uid, struct passwd* pw, char* buf, size_t size, struct passwd** out) {
  return find_passwd(NULL, uid, pw, buf, size, out);
}

struct passwd* getpwnam(const char* name) {
  struct passwd* r;

  find_passwd(name, 0, &pw_static, pw_buf, sizeof pw_buf, &r);
  return r;
}

struct passwd* getpwuid(uid_t uid) {
  struct passwd* r;

  find_passwd(NULL, uid, &pw_static, pw_buf, sizeof pw_buf, &r);
  return r;
}

void setpwent(void) {
  free(pw_file);
  pw_file = pw_pos = NULL;
}

void endpwent(void) {
  setpwent();
}

struct passwd* getpwent(void) {
  char* f[MAXFIELDS];

  if (!pw_file && !(pw_pos = pw_file = read_file("/etc/passwd")))
    return NULL;
  while (*pw_pos)
    if (next_line(&pw_pos, f) == 7 && !fill_passwd(f, &pw_static, pw_buf, sizeof pw_buf))
      return &pw_static;
  return NULL;
}

/* ---- group ---- */
/* f: name, password, gid, members (separated by ','). Returns 0 or ERANGE. */
static int fill_group(char* f[MAXFIELDS], struct group* gr, char* buf, size_t size) {
  char *p = buf, *end = buf + size, *m = f[3];
  size_t n = 0, i;

  memset(gr, 0, sizeof *gr);
  for (i = 0; m[i]; i++)
    n += m[i] == ',';
  n += *m != 0;
  /* the member list first, aligned for pointers */
  p += (sizeof(char*) - ((uintptr_t)p & (sizeof(char*) - 1))) & (sizeof(char*) - 1);
  if (n >= MAXMEM || (size_t)(end - p) < (n + 1) * sizeof(char*))
    return ERANGE;
  gr->gr_mem = (char**)p;
  p += (n + 1) * sizeof(char*);
  for (i = 0; i < n; i++) {
    char* c = strchr(m, ',');

    if (c)
      *c = 0;
    if (!(gr->gr_mem[i] = put(&p, end, m)))
      return ERANGE;
    m = c ? c + 1 : m + strlen(m);
  }
  gr->gr_mem[n] = NULL;
  if (!(gr->gr_name = put(&p, end, f[0])) || !(gr->gr_passwd = put(&p, end, "*")))
    return ERANGE;
  gr->gr_gid = (gid_t)strtoul(f[2], NULL, 10);
  return 0;
}

static int find_group(const char* name, gid_t gid, struct group* gr, char* buf, size_t size, struct group** out) {
  char *file = read_file("/etc/group"), *pos = file, *f[MAXFIELDS];
  int e = 0;

  *out = NULL;
  while (pos && *pos) {
    if (next_line(&pos, f) != 4)
      continue;
    if (name ? !strcmp(f[0], name) : (gid_t)strtoul(f[2], NULL, 10) == gid) {
      if (!(e = fill_group(f, gr, buf, size)))
        *out = gr;
      break;
    }
  }
  free(file);
  return e;
}

static struct group gr_static;
static char* gr_buf[8192 / sizeof(char*)];
static char* gr_file;
static char* gr_pos;

int getgrnam_r(const char* name, struct group* gr, char* buf, size_t size, struct group** out) {
  return find_group(name, 0, gr, buf, size, out);
}

int getgrgid_r(gid_t gid, struct group* gr, char* buf, size_t size, struct group** out) {
  return find_group(NULL, gid, gr, buf, size, out);
}

struct group* getgrnam(const char* name) {
  struct group* r;

  find_group(name, 0, &gr_static, (char*)gr_buf, sizeof gr_buf, &r);
  return r;
}

struct group* getgrgid(gid_t gid) {
  struct group* r;

  find_group(NULL, gid, &gr_static, (char*)gr_buf, sizeof gr_buf, &r);
  return r;
}

int setgroupent(int stayopen) {
  (void)stayopen;
  free(gr_file);
  gr_file = gr_pos = NULL;
  return 1;
}

void setgrent(void) {
  setgroupent(0);
}

void endgrent(void) {
  setgroupent(0);
}

struct group* getgrent(void) {
  char* f[MAXFIELDS];

  if (!gr_file && !(gr_pos = gr_file = read_file("/etc/group")))
    return NULL;
  while (*gr_pos)
    if (next_line(&gr_pos, f) == 4 && !fill_group(f, &gr_static, (char*)gr_buf, sizeof gr_buf))
      return &gr_static;
  return NULL;
}

/* The groups of a process cannot be changed here: as on macOS for a user who is not root, EPERM. */
int initgroups(const char* name, int basegid) {
  (void)name;
  (void)basegid;
  errno = EPERM;
  return -1;
}

/* The base group first, then the groups of /etc/group that list NAME. With too small a list the result is -1. */
int getgrouplist(const char* name, int basegid, int* groups, int* count) {
  char* f[MAXFIELDS];
  char* text = read_file("/etc/group");
  char* pos = text;
  int n = 0, max = *count, full = 0;

  if (max > 0)
    groups[n++] = basegid;
  else
    full = 1;

  while (pos && *pos) {
    if (next_line(&pos, f) != 4)
      continue;

    gid_t gid = (gid_t)strtoul(f[2], NULL, 10);
    char* save = NULL;

    for (char* m = strtok_r(f[3], ",", &save); m; m = strtok_r(NULL, ",", &save)) {
      if (strcmp(m, name))
        continue;

      int i = 0;

      while (i < n && groups[i] != (int)gid)
        i++;
      if (i < n)
        break;
      if (n < max)
        groups[n++] = (int)gid;
      else
        full = 1;
      break;
    }
  }

  free(text);
  *count = n;
  return full ? -1 : 0;
}

/* ---- shells ---- */
static char* sh_file;
static char* sh_pos;
static int sh_default;

void setusershell(void) {
  free(sh_file);
  sh_file = sh_pos = NULL;
  sh_default = 0;
}

void endusershell(void) {
  setusershell();
}

char* getusershell(void) {
  static char* defaults[] = {"/bin/sh", "/bin/csh"};

  if (!sh_file && !sh_default && !(sh_pos = sh_file = read_file("/etc/shells")))
    sh_default = 1;
  if (sh_default)
    return sh_default <= 2 ? defaults[sh_default++ - 1] : NULL;
  while (*sh_pos) {
    char* s = sh_pos;
    char* e = strchr(s, '\n');

    if (e)
      *e = 0, sh_pos = e + 1;
    else
      sh_pos = s + strlen(s);
    if (*s == '/')
      return s;
  }
  return NULL;
}
