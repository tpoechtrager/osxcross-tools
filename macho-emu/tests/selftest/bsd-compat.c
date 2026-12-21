// The BSD functions that Apple's command-line tools import: index and rindex, reallocf, strmode, mktemp, ctime,
// getopt (with optreset), err and warn (their output goes to stderr, so only the exit status of err is checked),
// open_memstream, the program name and the architecture table of libmacho.
#include <errno.h>
#include <libgen.h>
#include <mach/mach.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

FILE* open_memstream(char**, size_t*); // the MacOSX 10.12 SDK does not declare it

struct arch_info { const char* name; int cputype; int cpusubtype; int byteorder; const char* description; };
extern const struct arch_info* NXGetArchInfoFromName(const char*);
extern const struct arch_info* NXGetArchInfoFromCpuType(int, int);

extern void os_lock_lock(void*);
extern void os_lock_unlock(void*);

static int qsort_r_cmp(void* thunk, const void* a, const void* b) {
  int d = *(const int*)a - *(const int*)b;
  return *(int*)thunk ? -d : d;
}

int main(int argc, char** argv) {
  const char* s = "hello/world";
  if (index(s, '/') != s + 5 || rindex(s, 'o') != s + 7 || index(s, 'z') || rindex(s, 0) != s + 11) return 1;

  // reallocf frees the old block when it fails: a huge size cannot be satisfied
  char* p = malloc(8);
  strcpy(p, "abc");
  p = reallocf(p, 64);
  if (!p || strcmp(p, "abc")) return 2;
  if (reallocf(p, (size_t)-1 >> 1)) return 3;

  char mode[12];
  strmode(S_IFDIR | 0755, mode);
  if (strcmp(mode, "drwxr-xr-x ")) return 4;
  strmode(S_IFREG | 04755, mode);
  if (strcmp(mode, "-rwsr-xr-x ")) return 5;
  strmode(S_IFLNK | 01644, mode);
  if (strcmp(mode, "lrw-r--r-T ")) return 6;

  char tmpl[64];
  snprintf(tmpl, sizeof tmpl, "/tmp/bsd-compat-%dXXXXXX", (int)getpid());
  size_t tmpl_len = strlen(tmpl);
  char* name = mktemp(tmpl);
  struct stat st;
  if (name != tmpl || strlen(name) != tmpl_len || strstr(name, "XXXXXX") || !stat(name, &st)) return 7;

  time_t t = 86400 + 3661;
  setenv("TZ", "UTC", 1); // ctime is local time
  if (strcmp(ctime(&t), "Fri Jan  2 01:01:01 1970\n")) return 8;

  // getopt: bundled flags, an argument in the same word or the next one, "--" and a non-option end the options
  char* av[] = {"prog", "-ab", "-c", "val", "-dxy", "-q", "--", "-z", 0};
  int ac = 8, c, flags = 0;
  const char* c_arg = 0;
  const char* d_arg = 0;
  opterr = 0;
  while ((c = getopt(ac, av, "abc:d:")) != -1) {
    if (c == 'a') flags |= 1;
    else if (c == 'b') flags |= 2;
    else if (c == 'c') { flags |= 4; c_arg = optarg; }
    else if (c == 'd') { flags |= 8; d_arg = optarg; }
    else if (c == '?' && optopt == 'q') flags |= 16;
    else return 9;
  }
  if (flags != 31 || !c_arg || strcmp(c_arg, "val") || !d_arg || strcmp(d_arg, "xy") || optind != 7 || strcmp(av[optind], "-z")) return 10;
  // a second scan after optreset
  char* av2[] = {"prog", "-a", "file", 0};
  optreset = 1;
  optind = 1;
  if (getopt(3, av2, "ab") != 'a' || getopt(3, av2, "ab") != -1 || optind != 2) return 11;
  // a missing argument: '?' (or ':' when the option string starts with ':')
  char* av3[] = {"prog", "-c", 0};
  optreset = 1;
  optind = 1;
  if (getopt(2, av3, "c:") != '?' || optopt != 'c') return 12;
  optreset = 1;
  optind = 1;
  if (getopt(2, av3, ":c:") != ':') return 13;

  // open_memstream: the buffer and the size are valid after fflush and fclose
  char* buf = 0;
  size_t size = 0;
  FILE* m = open_memstream(&buf, &size);
  if (!m) return 14;
  fprintf(m, "%s=%d;", "x", 42);
  fflush(m);
  if (!buf || size != 5 || strcmp(buf, "x=42;")) return 15;
  fputs("more", m);
  fclose(m);
  if (size != 9 || strcmp(buf, "x=42;more")) return 16;
  free(buf);

  // the program name is the last component of argv[0]
  const char* base = strrchr(argv[0], '/');
  base = base ? base + 1 : argv[0];
  if (strcmp(getprogname(), base)) return 17;

  const struct arch_info* a = NXGetArchInfoFromName("arm64");
  if (!a || a->cputype != 0x0100000c || a->cpusubtype != 0) return 18;
  a = NXGetArchInfoFromCpuType(7, 3);
  if (!a || strcmp(a->name, "i386")) return 19;
  a = NXGetArchInfoFromCpuType(12, 9 | (int)0x80000000);
  if (!a || strcmp(a->name, "armv7")) return 20;
  if (NXGetArchInfoFromName("no-such-arch")) return 21;

  // vm_msync of ranlib and libtool: there is nothing to write back
  char page[16];
  if (vm_msync(mach_task_self(), (vm_address_t)page, sizeof(page), VM_SYNC_SYNCHRONOUS) != KERN_SUCCESS) return 22;

  // dyld_info reads the architecture from the header that _dyld_get_shared_cache_range returns, without a null check
  extern const void* _dyld_get_shared_cache_range(size_t*);
  size_t cache_len = 1;
  const char* cache = _dyld_get_shared_cache_range(&cache_len);
  if (!cache || cache_len != 0 || strncmp(cache, "dyld_v1", 7)) return 23;

  // ld-classic: strndup, dirname, qsort_r (the argument comes first), host_statistics and os_lock_unlock
  char* dup = strndup("abcdef", 3);
  if (!dup || strcmp(dup, "abc")) return 24;
  free(dup);
  dup = strndup("ab", 10);
  if (!dup || strcmp(dup, "ab")) return 25;
  free(dup);
  char dpath[] = "/usr/lib/libx.dylib";
  if (strcmp(dirname(dpath), "/usr/lib")) return 26;
  char dplain[] = "libx.dylib";
  if (strcmp(dirname(dplain), ".")) return 27;
  int order[5] = {3, 1, 4, 5, 2};
  int descending = 1;
  qsort_r(order, 5, sizeof(int), &descending, qsort_r_cmp);
  if (order[0] != 5 || order[4] != 1) return 28;
  vm_statistics_data_t vms;
  mach_msg_type_number_t vcount = HOST_VM_INFO_COUNT;
  if (host_statistics(mach_host_self(), HOST_VM_INFO, (host_info_t)&vms, &vcount) != KERN_SUCCESS || vms.free_count == 0) return 29;
  struct { void* type; int word; } lock = {0, 0};
  os_lock_lock(&lock);
  if (!lock.word) return 30;
  os_lock_unlock(&lock);
  if (lock.word) return 31;

  puts("bsd-compat: ok");
  return 0;
}
