// LLVM links driver, process and directory services even for -cc1. Report
// unsupported operations to the guest.
#include <errno.h>
#include <pwd.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <sys/types.h>
#include <malloc/malloc.h>
#include <mach-o/loader.h>

/* stdlib.h and unistd.h declare getpriority and setpriority, which this file defines without arguments. */
extern unsigned long strtoul(const char*, char**, int);

#define UNAVAILABLE(name)                                                                          \
  int name(void) {                                                                                 \
    errno = ENOSYS;                                                                                \
    return -1;                                                                                     \
  }
UNAVAILABLE(getpriority)
UNAVAILABLE(setpriority)
UNAVAILABLE(copyfile)
/* dladdr and the other dyld functions are in dyld/dlfcn.c and dyld/dyld-images.c. */

static int name16(const char* a, const char* b) {
  return strncmp(a, b, 16) == 0;
}

uint8_t* getsectdatafromheader(const struct mach_header* h, const char* seg, const char* sec,
                               uint32_t* size) {
  const struct load_command* lc = (const void*)((const char*)h + sizeof(*h));
  uint32_t i, j;
  *size = 0;
  for (i = 0; i < h->ncmds; ++i) {
    if (lc->cmd == LC_SEGMENT) {
      const struct segment_command* s = (const void*)lc;
      const struct section* p = (const void*)(s + 1);

      if (name16(s->segname, seg))
        for (j = 0; j < s->nsects; ++j)
          if (name16(p[j].sectname, sec)) {
            *size = p[j].size;
            return (uint8_t*)(uintptr_t)p[j].addr;
          }
    }

    lc = (const void*)((const char*)lc + lc->cmdsize);
  }

  return NULL;
}

uint8_t* getsectdatafromheader_64(const struct mach_header_64* h, const char* seg, const char* sec,
                                  uint64_t* size) {
  const struct load_command* lc = (const void*)((const char*)h + sizeof(*h));
  uint32_t i, j;
  *size = 0;
  for (i = 0; i < h->ncmds; ++i) {
    if (lc->cmd == LC_SEGMENT_64) {
      const struct segment_command_64* s = (const void*)lc;
      const struct section_64* p = (const void*)(s + 1);

      if (name16(s->segname, seg))
        for (j = 0; j < s->nsects; ++j)
          if (name16(p[j].sectname, sec)) {
            *size = p[j].size;
            return (uint8_t*)(uintptr_t)p[j].addr;
          }
    }

    lc = (const void*)((const char*)lc + lc->cmdsize);
  }

  return NULL;
}

/* pthread_create, pthread_join and pthread_detach are in dylib-libc.c. */
/* The password database is /etc/passwd of the host (name:password:uid:gid:gecos:dir:shell). Darwin's struct passwd
   has the same first fields as the one of the SDK; pw_change and pw_expire are 0, pw_class is empty and the
   password is "*". */
static int pw_lookup(const char* name, uid_t id, struct passwd* pw, char* buf, size_t n, struct passwd** out) {
  FILE* f = fopen("/etc/passwd", "r");
  char line[512];

  *out = NULL;
  if (!f)
    return 0;

  while (fgets(line, sizeof line, f)) {
    char* field[7];
    char* p = line;
    int i;
    size_t len;

    line[strcspn(line, "\n")] = 0;
    for (i = 0; i < 7; i++) {
      field[i] = p;
      p = strchr(p, ':');
      if (!p)
        break;
      *p++ = 0;
    }
    if (i < 6 || line[0] == '#')
      continue;
    if (name ? strcmp(field[0], name) : (uid_t)strtoul(field[2], 0, 10) != id)
      continue;

    len = strlen(field[0]) + strlen(field[4]) + strlen(field[5]) + strlen(field[6]) + 5;
    if (len + 2 > n) {
      fclose(f);
      return ERANGE;
    }

    {
      char* w = buf;
      char* parts[4] = {field[0], field[4], field[5], field[6]};
      char* put[4];

      for (i = 0; i < 4; i++) {
        put[i] = w;
        w += strlen(parts[i]) + 1;
        memcpy(put[i], parts[i], strlen(parts[i]) + 1);
      }
      *w = 0;
      pw->pw_name = put[0];
      pw->pw_passwd = (char*)"*";
      pw->pw_uid = (uid_t)strtoul(field[2], 0, 10);
      pw->pw_gid = (gid_t)strtoul(field[3], 0, 10);
      pw->pw_change = 0;
      pw->pw_class = w;
      pw->pw_gecos = put[1];
      pw->pw_dir = put[2];
      pw->pw_shell = put[3];
      pw->pw_expire = 0;
    }

    fclose(f);
    *out = pw;
    return 0;
  }

  fclose(f);
  return 0;
}

int getpwuid_r(uid_t id, struct passwd* pw, char* buf, size_t n, struct passwd** out) {
  return pw_lookup(NULL, id, pw, buf, n, out);
}

int getpwnam_r(const char* name, struct passwd* pw, char* buf, size_t n, struct passwd** out) {
  return pw_lookup(name, 0, pw, buf, n, out);
}

struct passwd* getpwuid(uid_t id) {
  static struct passwd pw;
  static char buf[1024];
  struct passwd* r;

  return pw_lookup(NULL, id, &pw, buf, sizeof buf, &r) ? NULL : r;
}

struct passwd* getpwnam(const char* name) {
  static struct passwd pw;
  static char buf[1024];
  struct passwd* r;

  return pw_lookup(name, 0, &pw, buf, sizeof buf, &r) ? NULL : r;
}

