/* BSD functions that the command-line tools of Apple's toolchains (ar, lipo, otool, strip, size, ...) import
   from libSystem and that the C library of the emulator did not have: err and warn, getopt, the program name,
   strmode, mach_error_string, the architecture table of libmacho, and stand-ins for the dyld shared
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
   string turns the error messages off. As on Darwin, the messages start with argv[0], those of getopt_long with the
   program name, and a missing argument advances optind past the end. */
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
      fprintf(stderr, "%s: illegal option -- %c\n", argv[0], optopt);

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
      optind++;

      if (*optstring == ':')
        return ':';

      if (opterr)
        fprintf(stderr, "%s: option requires an argument -- %c\n", argv[0], optopt);

      return '?';
    } else
      optarg = argv[optind];

    place = "";
    optind++;
  }

  return optopt;
}

/* getopt_long and getopt_long_only as in Darwin's libc (FreeBSD's getopt_long.c): the arguments are permuted so that
   the options come first, unless the option string starts with '+' or POSIXLY_CORRECT is set; a leading '-' returns
   every non-option as the option 1. A long option may be abbreviated if that is unambiguous. */
struct option {
  const char* name;
  int has_arg;
  int* flag;
  int val;
};

#define GL_PERMUTE 1
#define GL_ALLARGS 2
#define GL_LONGONLY 4
#define GL_PRINT_ERROR (opterr && *options != ':')

static void gl_permute(int start, int end, int opt_end, char* const* argv) {
  int nnon = end - start, nopt = opt_end - end, a = nnon, b = nopt, ncycle, cyclelen, i, j, pos, cstart;
  char** av = (char**)argv;

  while (b) {
    int t = a % b;

    a = b;
    b = t;
  }

  ncycle = a;
  cyclelen = (opt_end - start) / ncycle;

  for (i = 0; i < ncycle; i++) {
    cstart = end + i;
    pos = cstart;

    for (j = 0; j < cyclelen; j++) {
      char* swap;

      pos = pos >= end ? pos - nnon : pos + nopt;
      swap = av[pos];
      av[pos] = av[cstart];
      av[cstart] = swap;
    }
  }
}

/* dash is what the messages put before the name: "--", "-" or "-W ". */
static int gl_long(char* const* argv, const char* options, const struct option* lo, int* idx, int short_too,
                   const char* place, const char* dash) {
  const char* cur = place;
  const char* has_equal = strchr(cur, '=');
  size_t len = has_equal ? (size_t)(has_equal++ - cur) : strlen(cur);
  int match = -1, i;

  optind++;

  for (i = 0; lo[i].name; i++) {
    if (strncmp(cur, lo[i].name, len))
      continue;

    if (strlen(lo[i].name) == len) {
      match = i;
      break;
    }

    if (short_too && len == 1)
      continue;

    if (match == -1) {
      match = i;
    } else if (lo[match].has_arg != lo[i].has_arg || lo[match].flag != lo[i].flag || lo[match].val != lo[i].val) {
      if (GL_PRINT_ERROR)
        fprintf(stderr, "%s: option `%s%.*s' is ambiguous\n", __progname, dash, (int)len, cur);

      optopt = 0;
      return '?';
    }
  }

  if (match == -1) {
    if (short_too) {
      --optind;
      return -1;
    }

    if (GL_PRINT_ERROR)
      fprintf(stderr, "%s: unrecognized option `%s%s'\n", __progname, dash, cur);

    optopt = 0;
    return '?';
  }

  if (lo[match].has_arg == 0 && has_equal) {
    if (GL_PRINT_ERROR)
      fprintf(stderr, "%s: option `%s%.*s' doesn't allow an argument\n", __progname, dash, (int)len, cur);

    optopt = lo[match].flag ? 0 : lo[match].val;
    return *options == ':' ? ':' : '?';
  }

  if (lo[match].has_arg == 1 || lo[match].has_arg == 2) {
    if (has_equal)
      optarg = (char*)has_equal;
    else if (lo[match].has_arg == 1)
      optarg = argv[optind++];
  }

  if (lo[match].has_arg == 1 && !optarg) {
    if (GL_PRINT_ERROR)
      fprintf(stderr, "%s: option `%s%s' requires an argument\n", __progname, dash, cur);

    optopt = lo[match].flag ? 0 : lo[match].val;
    --optind;
    return *options == ':' ? ':' : '?';
  }

  if (idx)
    *idx = match;

  if (lo[match].flag) {
    *lo[match].flag = lo[match].val;
    return 0;
  }

  return lo[match].val;
}

static int gl_internal(int argc, char* const* argv, const char* options, const struct option* lo, int* idx,
                       int flags) {
  static const char* place = "";
  static int nonopt_start = -1, nonopt_end = -1;
  const char* oli;
  int optchar;

  if (!options)
    return -1;

  if (optind == 0)
    optind = optreset = 1;

  optarg = 0;

  if (optreset)
    nonopt_start = nonopt_end = -1;

  for (;;) {
    if (optreset || !*place) {
      optreset = 0;

      if (optind >= argc) {
        place = "";

        if (nonopt_end != -1) {
          gl_permute(nonopt_start, nonopt_end, optind, argv);
          optind -= nonopt_end - nonopt_start;
        } else if (nonopt_start != -1) {
          optind = nonopt_start;
        }

        nonopt_start = nonopt_end = -1;
        return -1;
      }

      if (*(place = argv[optind]) != '-' || (!place[1] && !strchr(options, '-'))) {
        place = "";

        if (flags & GL_ALLARGS) {
          optarg = argv[optind++];
          return 1;
        }

        if (!(flags & GL_PERMUTE))
          return -1;

        if (nonopt_start == -1) {
          nonopt_start = optind;
        } else if (nonopt_end != -1) {
          gl_permute(nonopt_start, nonopt_end, optind, argv);
          nonopt_start = optind - (nonopt_end - nonopt_start);
          nonopt_end = -1;
        }

        optind++;
        continue;
      }

      if (nonopt_start != -1 && nonopt_end == -1)
        nonopt_end = optind;

      if (place[1] && *++place == '-' && !place[1]) {
        optind++;
        place = "";

        if (nonopt_end != -1) {
          gl_permute(nonopt_start, nonopt_end, optind, argv);
          optind -= nonopt_end - nonopt_start;
        }

        nonopt_start = nonopt_end = -1;
        return -1;
      }
    }

    break;
  }

  if (lo && place != argv[optind] && (*place == '-' || (flags & GL_LONGONLY))) {
    const char* dash = "-";
    int short_too = 0;

    if (*place == '-')
      place++, dash = "--";
    else if (*place != ':' && strchr(options, *place))
      short_too = 1;

    optchar = gl_long(argv, options, lo, idx, short_too, place, dash);

    if (optchar != -1) {
      place = "";
      return optchar;
    }
  }

  optchar = (unsigned char)*place++;

  if (optchar == ':' || (optchar == '-' && *place) || !(oli = strchr(options, optchar))) {
    if (optchar == '-' && !*place)
      return -1;

    if (!*place)
      ++optind;

    if (GL_PRINT_ERROR)
      fprintf(stderr, "%s: invalid option -- %c\n", __progname, optchar);

    optopt = optchar;
    return '?';
  }

  /* "W;" in the option string: -W name is the long option name. */
  if (lo && optchar == 'W' && oli[1] == ';') {
    if (!*place) {
      if (++optind >= argc) {
        place = "";

        if (GL_PRINT_ERROR)
          fprintf(stderr, "%s: option requires an argument -- %c\n", __progname, optchar);

        optopt = optchar;
        return *options == ':' ? ':' : '?';
      }

      place = argv[optind];
    }

    optchar = gl_long(argv, options, lo, idx, 0, place, "-W ");
    place = "";
    return optchar;
  }

  if (*++oli != ':') {
    if (!*place)
      ++optind;
  } else {
    optarg = 0;

    if (*place) {
      optarg = (char*)place;
    } else if (oli[1] != ':') {
      if (++optind >= argc) {
        place = "";

        if (GL_PRINT_ERROR)
          fprintf(stderr, "%s: option requires an argument -- %c\n", __progname, optchar);

        optopt = optchar;
        return *options == ':' ? ':' : '?';
      }

      optarg = argv[optind];
    }

    place = "";
    ++optind;
  }

  return optchar;
}

static int gl_flags(const char** options) {
  int flags = GL_PERMUTE;

  if (getenv("POSIXLY_CORRECT"))
    flags &= ~GL_PERMUTE;

  if (**options == '-')
    flags |= GL_ALLARGS;
  else if (**options == '+')
    flags &= ~GL_PERMUTE;

  if (**options == '+' || **options == '-')
    ++*options;

  return flags;
}

int getopt_long(int argc, char* const* argv, const char* options, const struct option* lo, int* idx) {
  int flags = gl_flags(&options);

  return gl_internal(argc, argv, options, lo, idx, flags);
}

int getopt_long_only(int argc, char* const* argv, const char* options, const struct option* lo, int* idx) {
  int flags = gl_flags(&options) | GL_LONGONLY;

  return gl_internal(argc, argv, options, lo, idx, flags);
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

void mach_error(const char* str, int error) {
  fprintf(stderr, "%s %s (%x)\n", str, mach_error_string(error), error);
}

/* ---- the dyld shared cache: there is none ---- */
/* dyld_info calls DyldSharedCache::archName on the result of _dyld_get_shared_cache_range without a check: the
   header of a cache is its magic, "dyld_v1" padded with spaces and the architecture, and 0 for the rest, so that a
   program that walks the cache finds no mappings and no images in it. The length must not be 0: AddressSanitizer
   checks [start, start + length - 1] against the ranges it maps and fails a CHECK on an empty range. */
static const union {
  char magic[16];
  char header[1024]; /* room for the fields of dyld_cache_header that a reader may look at, all 0 */
} fake_cache = {
#if defined(__x86_64__)
    "dyld_v1  x86_64"
#else
    "dyld_v1   arm64"
#endif
};

const void* _dyld_get_shared_cache_range(size_t* length) {
  *length = sizeof fake_cache;
  return &fake_cache;
}

void dyld_for_each_installed_shared_cache(void* block) {
  (void)block;
}

int dyld_shared_cache_for_each_file(void* cache, void* block) {
  (void)cache;
  (void)block;
  return 0;
}

/* ---- cc_clear ---- */
void cc_clear(size_t n, void* p) {
  volatile unsigned char* b = p;

  while (n--)
    *b++ = 0;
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
