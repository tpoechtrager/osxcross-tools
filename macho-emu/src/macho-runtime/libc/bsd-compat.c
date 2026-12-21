/* BSD functions that the command-line tools of Apple's toolchains (ar, lipo, otool, strip, size, ...) import
   from libSystem and that the C library of the emulator did not have: err and warn, getopt, the program name,
   strmode, open_memstream, mach_error_string, the architecture table of libmacho, and stand-ins for the dyld shared
   cache (the emulator has none). */
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* ---- program name ---- */
const char* __progname = "";

/* __libc_init passes argv[0]. */
void emu_set_progname(const char* argv0) {
  const char* slash = strrchr(argv0, '/');

  __progname = slash ? slash + 1 : argv0;
}

const char* getprogname(void) {
  return __progname;
}

void setprogname(const char* name) {
  emu_set_progname(name);
}

/* ---- strings ---- */
char* index(const char* s, int c) {
  return strchr(s, c);
}

char* rindex(const char* s, int c) {
  return strrchr(s, c);
}

void* reallocf(void* p, size_t size) {
  void* n = realloc(p, size);

  if (!n && size)
    free(p);
  return n;
}

/* The ls -l mode string: "drwxr-xr-x " (ten characters, a blank and a NUL). */
void strmode(int mode, char* p) {
  static const char type[] = "?pc?d?b?-?l?s?";
  static const char rwx[] = "rwxrwxrwx";

  *p++ = type[(mode >> 12) & 0xf];

  for (int i = 0; i < 9; i++) {
    int bit = 0400 >> i;
    char c = (mode & bit) ? rwx[i] : '-';

    if ((i == 2 && (mode & 04000)) || (i == 5 && (mode & 02000)))
      c = (mode & bit) ? 's' : 'S';
    else if (i == 8 && (mode & 01000))
      c = (mode & bit) ? 't' : 'T';

    *p++ = c;
  }

  *p++ = ' ';
  *p = 0;
}

char* mktemp(char* tmpl) {
  static unsigned counter;
  static const char chars[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
  size_t n = strlen(tmpl), x = 0;
  struct stat st;

  while (x < n && tmpl[n - 1 - x] == 'X')
    x++;

  if (!x) {
    errno = EINVAL;
    tmpl[0] = 0;
    return tmpl;
  }

  for (int tries = 0; tries < 1000; tries++) {
    unsigned v = (unsigned)time(0) * 2654435761u + (counter++ + (unsigned)getpid()) * 40503u;

    for (size_t i = 0; i < x; i++) {
      tmpl[n - 1 - i] = chars[v % (sizeof chars - 1)];
      v = v / 7 + 12345 + (unsigned)i * 977;
    }

    if (stat(tmpl, &st) < 0 && errno == ENOENT)
      return tmpl;
  }

  tmpl[0] = 0;
  return tmpl;
}

/* ---- err and warn ---- */
static void vwarn_common(int with_errno, const char* fmt, va_list ap) {
  int saved = errno;

  fprintf(stderr, "%s: ", __progname);

  if (fmt) {
    vfprintf(stderr, fmt, ap);

    if (with_errno)
      fputs(": ", stderr);
  }

  if (with_errno)
    fputs(strerror(saved), stderr);

  fputc('\n', stderr);
}

void vwarn(const char* fmt, va_list ap) {
  vwarn_common(1, fmt, ap);
}

void vwarnx(const char* fmt, va_list ap) {
  vwarn_common(0, fmt, ap);
}

void verr(int code, const char* fmt, va_list ap) {
  vwarn_common(1, fmt, ap);
  exit(code);
}

void verrx(int code, const char* fmt, va_list ap) {
  vwarn_common(0, fmt, ap);
  exit(code);
}

void warn(const char* fmt, ...) {
  va_list ap;

  va_start(ap, fmt);
  vwarn_common(1, fmt, ap);
  va_end(ap);
}

void warnx(const char* fmt, ...) {
  va_list ap;

  va_start(ap, fmt);
  vwarn_common(0, fmt, ap);
  va_end(ap);
}

void err(int code, const char* fmt, ...) {
  va_list ap;

  va_start(ap, fmt);
  vwarn_common(1, fmt, ap);
  va_end(ap);
  exit(code);
}

void errx(int code, const char* fmt, ...) {
  va_list ap;

  va_start(ap, fmt);
  vwarn_common(0, fmt, ap);
  va_end(ap);
  exit(code);
}

/* ---- getopt ---- */
int opterr = 1, optind = 1, optopt, optreset;
char* optarg;

/* The BSD getopt. optreset (or optind = 0) starts a new scan; "--" ends the options and a leading ':' in the option
   string turns the error messages off. */
int getopt(int argc, char* const argv[], const char* optstring) {
  static const char* place = "";
  const char* oli;

  if (optreset || !*place) {
    optreset = 0;

    if (optind < 1)
      optind = 1;

    if (optind >= argc || *(place = argv[optind]) != '-' || !place[1]) {
      place = "";
      return -1;
    }

    if (place[1] == '-' && !place[2]) {
      optind++;
      place = "";
      return -1;
    }

    place++;
  }

  optopt = *place++;
  oli = optopt == ':' ? 0 : strchr(optstring + (*optstring == ':' ? 1 : 0), optopt);

  if (!oli) {
    if (!*place)
      optind++;

    if (opterr && *optstring != ':')
      fprintf(stderr, "%s: illegal option -- %c\n", __progname, optopt);

    return '?';
  }

  if (oli[1] != ':') {
    optarg = 0;

    if (!*place)
      optind++;
  } else {
    if (*place)
      optarg = (char*)place;
    else if (argc <= ++optind) {
      place = "";

      if (*optstring == ':')
        return ':';

      if (opterr)
        fprintf(stderr, "%s: option requires an argument -- %c\n", __progname, optopt);

      return '?';
    } else
      optarg = argv[optind];

    place = "";
    optind++;
  }

  return optopt;
}

/* ---- open_memstream ---- */
/* The stdio of the emulator is unbuffered and works on file descriptors, so the stream writes into an unlinked
   temporary file. fflush and fclose copy the contents into the caller's buffer (emu_memstream_sync, called from
   them), which is what a memory stream does: the buffer and its size are valid after those two only. */
struct memstream {
  char** bufp;
  size_t* sizep;
  int fd;
};

void emu_memstream_sync(void* cookie) {
  struct memstream* m = cookie;
  off_t end = lseek(m->fd, 0, SEEK_END);
  off_t pos = lseek(m->fd, 0, SEEK_CUR);
  char* buf = realloc(*m->bufp, (size_t)end + 1);

  if (!buf)
    return;

  *m->bufp = buf;
  lseek(m->fd, 0, SEEK_SET);

  size_t got = 0;

  while (got < (size_t)end) {
    ssize_t n = read(m->fd, buf + got, (size_t)end - got);

    if (n <= 0)
      break;
    got += (size_t)n;
  }

  buf[got] = 0;
  *m->sizep = got;
  lseek(m->fd, pos, SEEK_SET);
}

int emu_memstream_close(void* cookie) {
  struct memstream* m = cookie;
  int r;

  emu_memstream_sync(m);
  r = close(m->fd);
  free(m);
  return r;
}

FILE* open_memstream(char** bufp, size_t* sizep) {
  struct memstream* m = malloc(sizeof *m);
  const char* dir = getenv("TMPDIR");
  char* path;
  FILE* fp;

  if (!m)
    return 0;

  path = malloc((dir ? strlen(dir) : 0) + 32);

  if (!path) {
    free(m);
    return 0;
  }

  strcpy(path, dir && *dir ? dir : "/tmp");
  strcat(path, "/.emu-memstream-XXXXXX");
  m->fd = mkstemp(path);

  if (m->fd >= 0)
    unlink(path);

  free(path);

  if (m->fd < 0) {
    free(m);
    return 0;
  }

  m->bufp = bufp;
  m->sizep = sizep;
  *bufp = calloc(1, 1);
  *sizep = 0;

  if (!*bufp || !(fp = fdopen(m->fd, "w+"))) {
    free(*bufp);
    *bufp = 0;
    close(m->fd);
    free(m);
    return 0;
  }

  fp->_cookie = m;
  fp->_close = emu_memstream_close;
  return fp;
}

/* ---- Mach error strings ---- */
const char* mach_error_string(int error) {
  switch (error) {
    case 0: return "(os/kern) successful";
    case 1: return "(os/kern) invalid address";
    case 2: return "(os/kern) protection failure";
    case 3: return "(os/kern) no space available";
    case 4: return "(os/kern) invalid argument";
    case 5: return "(os/kern) failure";
    case 6: return "(os/kern) resource shortage";
    default: return "(os/?) unknown error code";
  }
}

/* ---- the dyld shared cache: there is none ---- */
const void* _dyld_get_shared_cache_range(size_t* length) {
  *length = 0;
  return 0;
}

void dyld_for_each_installed_shared_cache(void* block) {
  (void)block;
}

int dyld_shared_cache_for_each_file(void* cache, void* block) {
  (void)cache;
  (void)block;
  return 0;
}

/* ---- cc_clear, qsort_b ---- */
void cc_clear(size_t n, void* p) {
  volatile unsigned char* b = p;

  while (n--)
    *b++ = 0;
}

struct block_layout {
  void* isa;
  int flags;
  int reserved;
  int (*invoke)(void* block, const void* a, const void* b);
};

static int block_compare(void* block, const void* a, const void* b) {
  return ((struct block_layout*)block)->invoke(block, a, b);
}

/* A merge sort (stable, like Darwin's qsort_b is not required to be); falls back to insertion sort without memory. */
/* The SDK declares qsort_b with a block type; this file is not built with -fblocks. */
void emu_qsort_b(void* base, size_t n, size_t size, void* block) __asm__("_qsort_b");

void emu_qsort_b(void* base, size_t n, size_t size, void* block) {
  char* a = base;
  char* tmp;

  if (n < 2 || !size)
    return;

  tmp = malloc(n * size);

  if (!tmp) {
    char* t = malloc(size);

    if (!t)
      return;

    for (size_t i = 1; i < n; i++) {
      size_t j = i;

      memcpy(t, a + i * size, size);

      while (j > 0 && block_compare(block, a + (j - 1) * size, t) > 0) {
        memcpy(a + j * size, a + (j - 1) * size, size);
        j--;
      }

      memcpy(a + j * size, t, size);
    }

    free(t);
    return;
  }

  for (size_t width = 1; width < n; width *= 2) {
    for (size_t lo = 0; lo < n; lo += 2 * width) {
      size_t mid = lo + width < n ? lo + width : n, hi = lo + 2 * width < n ? lo + 2 * width : n;
      size_t i = lo, j = mid, k = lo;

      while (i < mid && j < hi) {
        if (block_compare(block, a + j * size, a + i * size) < 0)
          memcpy(tmp + k++ * size, a + j++ * size, size);
        else
          memcpy(tmp + k++ * size, a + i++ * size, size);
      }

      while (i < mid)
        memcpy(tmp + k++ * size, a + i++ * size, size);

      while (j < hi)
        memcpy(tmp + k++ * size, a + j++ * size, size);
    }

    memcpy(a, tmp, n * size);
  }

  free(tmp);
}

/* ---- libmacho: architecture table ---- */
struct NXArchInfo {
  const char* name;
  int cputype;
  int cpusubtype;
  int byteorder; /* 1 = NX_LittleEndian, 2 = NX_BigEndian */
  const char* description;
};

#define ARM 12
#define ARM64 0x0100000c
#define ARM64_32 0x0200000c
#define X86 7
#define X86_64 0x01000007
#define PPC 18
#define PPC64 0x01000012

static const struct NXArchInfo arch_table[] = {
    {"hppa", 11, 0, 2, "HP-PA"},
    {"i386", X86, 3, 1, "Intel 80x86"},
    {"x86_64", X86_64, 3, 1, "Intel x86-64"},
    {"x86_64h", X86_64, 8, 1, "Intel x86-64h Haswell"},
    {"arm", ARM, 0, 1, "arm"},
    {"armv4t", ARM, 5, 1, "arm v4t"},
    {"armv5", ARM, 7, 1, "arm v5"},
    {"xscale", ARM, 8, 1, "arm xscale"},
    {"armv6", ARM, 6, 1, "arm v6"},
    {"armv6m", ARM, 14, 1, "arm v6m"},
    {"armv7", ARM, 9, 1, "arm v7"},
    {"armv7f", ARM, 10, 1, "arm v7f"},
    {"armv7s", ARM, 11, 1, "arm v7s"},
    {"armv7k", ARM, 12, 1, "arm v7k"},
    {"armv7m", ARM, 15, 1, "arm v7m"},
    {"armv7em", ARM, 16, 1, "arm v7em"},
    {"arm64", ARM64, 0, 1, "arm64"},
    {"arm64v8", ARM64, 1, 1, "arm64v8"},
    {"arm64e", ARM64, 2, 1, "arm64e"},
    {"arm64_32", ARM64_32, 0, 1, "arm64_32"},
    {"ppc", PPC, 0, 2, "PowerPC"},
    {"ppc601", PPC, 1, 2, "PowerPC 601"},
    {"ppc603", PPC, 3, 2, "PowerPC 603"},
    {"ppc604", PPC, 6, 2, "PowerPC 604"},
    {"ppc750", PPC, 9, 2, "PowerPC 750"},
    {"ppc7400", PPC, 10, 2, "PowerPC 7400"},
    {"ppc7450", PPC, 11, 2, "PowerPC 7450"},
    {"ppc970", PPC, 100, 2, "PowerPC 970"},
    {"ppc64", PPC64, 0, 2, "PowerPC 64-bit"},
    {"ppc970-64", PPC64, 100, 2, "PowerPC 970 64-bit"},
    {0, 0, 0, 0, 0}};

const struct NXArchInfo* NXGetArchInfoFromName(const char* name) {
  for (const struct NXArchInfo* a = arch_table; a->name; a++)
    if (!strcmp(a->name, name))
      return a;
  return 0;
}

const struct NXArchInfo* NXGetArchInfoFromCpuType(int cputype, int cpusubtype) {
  const struct NXArchInfo* generic = 0;

  cpusubtype &= 0x00ffffff; /* the capability bits (CPU_SUBTYPE_MASK) */

  for (const struct NXArchInfo* a = arch_table; a->name; a++) {
    if (a->cputype != cputype)
      continue;

    if (a->cpusubtype == cpusubtype)
      return a;

    if (!generic && (a->cpusubtype == 0 || a->cputype == X86 || a->cputype == X86_64))
      generic = a;
  }

  return generic;
}

const struct NXArchInfo* NXGetLocalArchInfo(void) {
#if defined(__arm64__) || defined(__aarch64__)
  return NXGetArchInfoFromName("arm64");
#else
  return NXGetArchInfoFromName("x86_64");
#endif
}

const struct NXArchInfo* NXGetAllArchInfos(void) {
  return arch_table;
}
