/* What Xcode's ld, libcodedirectory, libLTO and libswiftDemangle import from libSystem beyond what the C library of
   the emulator had: string and path functions, mkdtemp and mkpath_np, the page size variables, the os_unfair_lock
   family, the _simple_ string buffers of libsystem_platform (ld of the Command Line Tools), and stubs for logging,
   signposts and XPC (they do nothing; the XPC calls that answer are in xpc-reply.c). */
#include <mrun-objc.h>
#include <errno.h>
#include <limits.h>
#include <mach/mach_types.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#ifndef CLOCK_MONOTONIC /* the iOS 4.2 SDK has no clock_gettime and clockid_t; the C library has one */
typedef int clockid_t;
extern int clock_gettime(clockid_t, struct timespec*);
#endif

extern void mrun_lock_user(volatile int* lock);
extern void mrun_unlock(volatile int* lock);
extern void uuid_unparse(const unsigned char uu[16], char out[37]);

/* ---- strings ---- */
char* strtok_r(char* s, const char* delim, char** save) {
  if (!s)
    s = *save;
  s += strspn(s, delim);

  if (!*s) {
    *save = s;
    return 0;
  }

  char* end = s + strcspn(s, delim);

  if (*end)
    *end++ = 0;
  *save = end;
  return s;
}

char* strtok(char* s, const char* delim) {
  static char* save;

  return strtok_r(s, delim, &save);
}

int vasprintf(char** out, const char* fmt, va_list ap) {
  va_list copy;

  va_copy(copy, ap);
  int n = vsnprintf(0, 0, fmt, copy);
  va_end(copy);

  if (n < 0 || !(*out = malloc((size_t)n + 1))) {
    *out = 0;
    return -1;
  }

  vsnprintf(*out, (size_t)n + 1, fmt, ap);
  return n;
}

int asprintf(char** out, const char* fmt, ...) {
  va_list ap;

  va_start(ap, fmt);
  int n = vasprintf(out, fmt, ap);
  va_end(ap);
  return n;
}

/* ---- path names ---- */
/* The part after the last slash. Trailing slashes are cut off in the string itself, as POSIX allows. */
char* basename(char* path) {
  if (!path || !*path)
    return ".";

  size_t n = strlen(path);

  while (n > 1 && path[n - 1] == '/')
    path[--n] = 0;

  if (n == 1 && path[0] == '/')
    return path;

  char* slash = strrchr(path, '/');

  return slash ? slash + 1 : path;
}

/* basename into the buffer (PATH_MAX bytes); 0 and ENAMETOOLONG when it does not fit. */
char* basename_r(const char* path, char* bname) {
  size_t n = path ? strlen(path) : 0, start;

  if (n >= 1024) {
    errno = ENAMETOOLONG;
    return 0;
  }
  if (!n) {
    strcpy(bname, ".");
    return bname;
  }
  while (n > 1 && path[n - 1] == '/')
    n--;
  start = n;
  while (start > 0 && path[start - 1] != '/')
    start--;
  if (start == n) /* only slashes */
    start = n - 1;
  memcpy(bname, path + start, n - start);
  bname[n - start] = 0;
  return bname;
}

/* The part before the last component, in the buffer (PATH_MAX bytes); 0 and ENAMETOOLONG when it does not fit. */
char* dirname_r(const char* path, char* dname) {
  size_t n = path ? strlen(path) : 0, end;

  if (n >= 1024) {
    errno = ENAMETOOLONG;
    return 0;
  }

  while (n > 1 && path[n - 1] == '/')
    n--;
  end = n;

  while (end > 0 && path[end - 1] != '/')
    end--;

  if (end == 0) {
    strcpy(dname, ".");
    return dname;
  }

  while (end > 1 && path[end - 1] == '/')
    end--;
  memcpy(dname, path, end);
  dname[end] = 0;
  return dname;
}

/* dirname of <libgen.h>: the result is in a buffer of the library (not thread safe, as on Darwin). */
char* dirname(char* path) {
  static char buf[1024];

  if (!path || !*path)
    return (char*)".";

  char* r = dirname_r(path, buf);

  return r ? r : (char*)".";
}

/* ---- files ---- */
char* mkdtemp(char* tmpl) {
  static const char chars[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
  size_t len = strlen(tmpl);
  char* x = tmpl + len - 6;

  if (len < 6 || strcmp(x, "XXXXXX")) {
    errno = EINVAL;
    return 0;
  }

  for (int i = 0; i < 100; i++) {
    for (int k = 0; k < 6; k++)
      x[k] = chars[arc4random() % 62];

    if (mkdir(tmpl, 0700) == 0)
      return tmpl;

    if (errno != EEXIST)
      return 0;
  }

  return 0;
}

/* mkdir -p: 0 or the errno value (not -1). */
int mkpath_np(const char* path, mode_t mode) {
  char* copy = malloc(strlen(path) + 1);
  int err = 0;

  if (!copy)
    return ENOMEM;
  strcpy(copy, path);

  for (char* p = copy + (copy[0] == '/'); ; p++) {
    if (*p == '/' || !*p) {
      char c = *p;

      *p = 0;

      if (copy[0] && mkdir(copy, mode) < 0 && errno != EEXIST) {
        err = errno;
        break;
      }

      *p = c;

      if (!c)
        break;
    }
  }

  free(copy);
  return err;
}

/* ---- random numbers, time, the page size ---- */
void arc4random_buf(void* buf, size_t n) {
  unsigned char* p = buf;

  while (n) {
    unsigned r = arc4random();

    for (int i = 0; i < 4 && n; i++, n--) {
      *p++ = (unsigned char)r;
      r >>= 8;
    }
  }
}

void uuid_clear(unsigned char uu[16]) {
  memset(uu, 0, 16);
}

int uuid_is_null(const unsigned char uu[16]) {
  for (int i = 0; i < 16; i++)
    if (uu[i])
      return 0;
  return 1;
}

/* A version 4 UUID (random, with the variant bits). */
void uuid_generate_random(unsigned char uu[16]) {
  arc4random_buf(uu, 16);
  uu[6] = (unsigned char)((uu[6] & 0x0f) | 0x40);
  uu[8] = (unsigned char)((uu[8] & 0x3f) | 0x80);
}

void uuid_unparse_upper(const unsigned char uu[16], char out[37]) {
  uuid_unparse(uu, out); /* uuid_unparse writes capitals */
}

void uuid_unparse_lower(const unsigned char uu[16], char out[37]) {
  uuid_unparse(uu, out);
  for (char* p = out; *p; p++)
    if (*p >= 'A' && *p <= 'F')
      *p += 'a' - 'A';
}

void uuid_generate(unsigned char uu[16]) {
  uuid_generate_random(uu);
}

/* A version 1 UUID: the time in 100 ns steps since 1582-10-15, a random clock sequence and a random node with the
   multicast bit, as for a host without a usable MAC address. */
void uuid_generate_time(unsigned char uu[16]) {
  struct timeval tv;
  gettimeofday(&tv, 0); /* the iPhoneOS 4.2 SDK has no clock_gettime */
  uint64_t t = (uint64_t)tv.tv_sec * 10000000u + (uint64_t)tv.tv_usec * 10 + 0x01b21dd213814000ull;

  arc4random_buf(uu + 8, 8);
  uu[0] = (unsigned char)(t >> 24);
  uu[1] = (unsigned char)(t >> 16);
  uu[2] = (unsigned char)(t >> 8);
  uu[3] = (unsigned char)t;
  uu[4] = (unsigned char)(t >> 40);
  uu[5] = (unsigned char)(t >> 32);
  uu[6] = (unsigned char)(((t >> 56) & 0x0f) | 0x10);
  uu[7] = (unsigned char)(t >> 48);
  uu[8] = (unsigned char)((uu[8] & 0x3f) | 0x80);
  uu[10] |= 1;
}

void uuid_copy(unsigned char dst[16], const unsigned char src[16]) {
  memcpy(dst, src, 16);
}

int uuid_compare(const unsigned char a[16], const unsigned char b[16]) {
  return memcmp(a, b, 16);
}

/* Only the form with hyphens, 36 characters and nothing after them; on an error UU is not changed. */
int uuid_parse(const char* in, unsigned char uu[16]) {
  unsigned char out[16];
  int n = 0;

  for (int i = 0; i < 36; i++) {
    int c = (unsigned char)in[i], v;

    if (i == 8 || i == 13 || i == 18 || i == 23) {
      if (c != '-')
        return -1;
      continue;
    }
    if (c >= '0' && c <= '9')
      v = c - '0';
    else if ((c | 32) >= 'a' && (c | 32) <= 'f')
      v = (c | 32) - 'a' + 10;
    else
      return -1;
    if (n & 1)
      out[n / 2] = (unsigned char)(out[n / 2] << 4 | v);
    else
      out[n / 2] = (unsigned char)v;
    n++;
  }
  if (in[36])
    return -1;
  memcpy(uu, out, 16);
  return 0;
}

uint64_t clock_gettime_nsec_np(clockid_t clock) {
  struct timespec ts;

  if (clock_gettime(clock, &ts) != 0)
    return 0;
  return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

/* The page size of the program's platform: 16 KiB on arm64 and arm64_32, 4 KiB on x86_64 (as getpagesize). */
#if defined(__aarch64__)
vm_size_t vm_page_size = 16384, vm_page_mask = 16383;
int vm_page_shift = 14;
#else
vm_size_t vm_page_size = 4096, vm_page_mask = 4095;
int vm_page_shift = 12;
#endif

/* ---- diagnostics ---- */
void abort_report_np(const char* fmt, ...) {
  char buf[512];
  va_list ap;

  va_start(ap, fmt);
  int n = vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);

  if (n > 0) {
    write(2, buf, (size_t)(n < (int)sizeof buf ? n : (int)sizeof buf - 1));
    write(2, "\n", 1);
  }

  abort();
}

/* ---- os_unfair_lock: a word that is 0 when unlocked (the lock of the C library) ---- */
void os_unfair_lock_lock(volatile int* lock) {
  mrun_lock_user(lock);
}

void os_unfair_lock_lock_with_options(volatile int* lock, unsigned long options) {
  (void)options;
  mrun_lock_user(lock);
}

_Bool os_unfair_lock_trylock(volatile int* lock) {
  int free = 0;

  return __atomic_compare_exchange_n(lock, &free, 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}

void os_unfair_lock_unlock(volatile int* lock) {
  mrun_unlock(lock);
}

/* The lock word does not name its owner: nothing to check. */
void os_unfair_lock_assert_owner(const volatile int* lock) {
  (void)lock;
}

void os_unfair_lock_assert_not_owner(const volatile int* lock) {
  (void)lock;
}

/* os_lock_t of <os/lock_private.h>: a pointer to the type of the lock, then the lock word. */
char os_lock_type_unfair[32] __asm__("__os_lock_type_unfair");

void os_lock_lock(void* lock) {
  mrun_lock_user((volatile int*)((char*)lock + sizeof(void*)));
}

_Bool os_lock_trylock(void* lock) {
  return os_unfair_lock_trylock((volatile int*)((char*)lock + sizeof(void*)));
}

void os_lock_unlock(void* lock) {
  mrun_unlock((volatile int*)((char*)lock + sizeof(void*)));
}

/* ---- _simple_*: the string buffers of libsystem_platform (the error messages of ld's mach_o::Error) ---- */
struct simple_string {
  char* buf;
  char* ptr; /* where the next text is appended */
  char* end; /* buf plus the size of the allocation */
};

static int simple_reserve(struct simple_string* b, size_t n) {
  size_t used = (size_t)(b->ptr - b->buf), size = (size_t)(b->end - b->buf);

  if (used + n < size)
    return 0;

  while (size <= used + n)
    size *= 2;

  char* buf = realloc(b->buf, size);

  if (!buf)
    return -1;
  b->buf = buf;
  b->ptr = buf + used;
  b->end = buf + size;
  return 0;
}

void* _simple_salloc(void) {
  struct simple_string* b = malloc(sizeof *b);

  if (!b)
    return 0;
  b->buf = malloc(128);

  if (!b->buf) {
    free(b);
    return 0;
  }

  b->buf[0] = 0;
  b->ptr = b->buf;
  b->end = b->buf + 128;
  return b;
}

void _simple_sfree(void* b) {
  if (b) {
    free(((struct simple_string*)b)->buf);
    free(b);
  }
}

char* _simple_string(void* b) {
  return ((struct simple_string*)b)->buf;
}

/* Appends go to the end of the text, which the caller may have changed through _simple_string. */
int _simple_sresize(void* b) {
  struct simple_string* s = b;

  s->ptr = s->buf + strlen(s->buf);
  return 0;
}

/* 0 on success, -1 when the memory is missing. */
int _simple_vsprintf(void* b, const char* fmt, va_list ap) {
  struct simple_string* s = b;
  va_list copy;

  va_copy(copy, ap);
  int n = vsnprintf(0, 0, fmt, copy);
  va_end(copy);

  if (n < 0 || simple_reserve(s, (size_t)n))
    return -1;

  vsnprintf(s->ptr, (size_t)n + 1, fmt, ap);
  s->ptr += n;
  return 0;
}

int _simple_sprintf(void* b, const char* fmt, ...) {
  va_list ap;

  va_start(ap, fmt);
  int r = _simple_vsprintf(b, fmt, ap);
  va_end(ap);
  return r;
}

int _simple_sappend(void* b, const char* str) {
  return _simple_sprintf(b, "%s", str);
}

void _simple_put(void* b, int fd) {
  struct simple_string* s = b;

  write(fd, s->buf, strlen(s->buf));
}

void _simple_putline(void* b, int fd) {
  _simple_put(b, fd);
  write(fd, "\n", 1);
}

int _simple_vdprintf(int fd, const char* fmt, va_list ap) {
  void* b = _simple_salloc();

  if (!b)
    return -1;

  int r = _simple_vsprintf(b, fmt, ap);

  if (r == 0)
    _simple_put(b, fd);
  _simple_sfree(b);
  return r;
}

int _simple_dprintf(int fd, const char* fmt, ...) {
  va_list ap;

  va_start(ap, fmt);
  int r = _simple_vdprintf(fd, fmt, ap);
  va_end(ap);
  return r;
}

/* The value of the variable in an environment array, 0 when it is not set. */
char* _simple_getenv(const char* const* envp, const char* name) {
  size_t n = strlen(name);

  for (; envp && *envp; envp++)
    if (!strncmp(*envp, name, n) && (*envp)[n] == '=')
      return (char*)*envp + n + 1;
  return 0;
}

/* ---- logging, signposts and XPC: nothing happens ---- */
_Bool os_signpost_enabled(void* log) {
  (void)log;
  return 0;
}

uint64_t os_signpost_id_make_with_pointer(void* log, const void* ptr) {
  (void)log;
  return (uint64_t)(uintptr_t)ptr;
}

void _os_signpost_emit_with_name_impl(void* dso, ...) {
  (void)dso;
}

/* XPC objects are Objective-C objects. These are never freed. */
void* mrun_class_xpc_object[5] = {0};
void* mrun_class_xpc_dictionary[5] = {0};
void* mrun_class_xpc_error[5] = {0};

void* xpc_dictionary_create(const char* const* keys, void* const* values, size_t count) {
  static struct mrun_os_object dict = MRUN_OS_OBJECT_STATIC(mrun_class_xpc_dictionary);

  (void)keys;
  (void)values;
  (void)count;
  return &dict;
}

void xpc_dictionary_set_bool(void* dict, const char* key, _Bool value) {
  (void)dict;
  (void)key;
  (void)value;
}

void xpc_dictionary_set_int64(void* dict, const char* key, int64_t value) {
  (void)dict;
  (void)key;
  (void)value;
}

void xpc_dictionary_set_string(void* dict, const char* key, const char* value) {
  (void)dict;
  (void)key;
  (void)value;
}

/* Go's runtime calls it once before a fork and ignores the result. There are no date objects. */
void* xpc_date_create_from_current(void) {
  return 0;
}

/* clangd imports the XPC service entry points. It uses them only when started as an XPC service. */
struct {
  struct mrun_os_object head;
  char unused[48];
} xpc_error_connection_invalid __asm__("__xpc_error_connection_invalid") = {MRUN_OS_OBJECT_STATIC(mrun_class_xpc_error), {0}};
char xpc_type_dictionary[64] __asm__("__xpc_type_dictionary");

void xpc_connection_cancel(void* c) {
  (void)c;
}

void xpc_connection_resume(void* c) {
  (void)c;
}

void xpc_connection_send_message(void* c, void* m) {
  (void)c;
  (void)m;
}

void xpc_connection_set_event_handler(void* c, void* handler) {
  (void)c;
  (void)handler;
}

void xpc_connection_set_target_queue(void* c, void* q) {
  (void)c;
  (void)q;
}

void* xpc_dictionary_get_remote_connection(void* dict) {
  (void)dict;
  return 0;
}

const char* xpc_dictionary_get_string(void* dict, const char* key) {
  (void)dict;
  (void)key;
  return 0;
}

void* xpc_get_type(void* object) {
  (void)object;
  return 0;
}

void xpc_main(void* handler) {
  (void)handler;
  exit(1);
}

void xpc_release(void* object) {
  (void)object;
}

void* xpc_string_create(const char* s) {
  (void)s;
  return 0;
}

void xpc_transaction_begin(void) {}

void xpc_transaction_end(void) {}

/* strtonum of OpenBSD, as in macOS 26: base 10, leading space allowed, nothing after the number. */
long long strtonum(const char* s, long long min, long long max, const char** err) {
  char* end;
  long long v = 0;
  int e = 0;
  const char* msg = 0;

  if (min > max)
    e = EINVAL, msg = "invalid";
  else {
    errno = 0;
    v = strtoll(s, &end, 10);
    if (end == s || *end)
      e = EINVAL, msg = "invalid";
    else if ((v == LLONG_MIN && errno == ERANGE) || v < min)
      e = ERANGE, msg = "too small";
    else if ((v == LLONG_MAX && errno == ERANGE) || v > max)
      e = ERANGE, msg = "too large";
  }
  if (err)
    *err = msg;
  errno = e;
  return msg ? 0 : v;
}
