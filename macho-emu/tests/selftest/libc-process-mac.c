// The macOS functions of the process part: the clock service of Mach, the quality of service classes, getsect*, the
// typed allocations, Block_size, NXFindBestFatArch and pthread_from_mach_thread_np. The exit code is the number of the
// first check that fails.
#include <errno.h>
#include <mach-o/arch.h>
#include <mach-o/ldsyms.h>
#include <mach-o/dyld.h>
#include <mach-o/fat.h>
#include <mach-o/getsect.h>
#include <mach-o/loader.h>
#include <mach/clock.h>
#include <mach/mach.h>
#include <malloc/malloc.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if __has_include(<sys/qos.h>) // not in the iPhoneOS 4.2 SDK
#include <sys/qos.h>
#define HAVE_QOS 1
#endif
#include <time.h>
#include <unistd.h>

extern size_t Block_size(const void*);
typedef unsigned long long type_id;
extern void* typed_malloc(size_t, type_id) __asm("_malloc_type_malloc");
extern void* typed_calloc(size_t, size_t, type_id) __asm("_malloc_type_calloc");
extern void* typed_realloc(void*, size_t, type_id) __asm("_malloc_type_realloc");
extern void* typed_aligned(size_t, size_t, type_id) __asm("_malloc_type_aligned_alloc");
extern int typed_memalign(void**, size_t, size_t, type_id) __asm("_malloc_type_posix_memalign");
extern void typed_free(void*, type_id) __asm("_malloc_type_free");
extern void* typed_zone_malloc(malloc_zone_t*, size_t, type_id) __asm("_malloc_type_zone_malloc");
extern void typed_zone_free(malloc_zone_t*, void*, type_id) __asm("_malloc_type_zone_free");

static int n;
#define CHECK(c) do { n++; if (!(c)) { fprintf(stderr, "check %d failed\n", n); return n; } } while (0)

__attribute__((used, section("__DATA,__preflight"))) static const char marker[] = "marker";

static int check_clock(void) {
  clock_serv_t up, cal;
  mach_timespec_t a, b;

  CHECK(host_get_clock_service(mach_host_self(), SYSTEM_CLOCK, &up) == KERN_SUCCESS);
  CHECK(host_get_clock_service(mach_host_self(), CALENDAR_CLOCK, &cal) == KERN_SUCCESS && up != cal);
  CHECK(host_get_clock_service(mach_host_self(), 9, &cal) == KERN_INVALID_ARGUMENT);
  CHECK(host_get_clock_service(mach_host_self(), CALENDAR_CLOCK, &cal) == KERN_SUCCESS);
  CHECK(clock_get_time(up, &a) == KERN_SUCCESS && a.tv_nsec >= 0 && a.tv_nsec < 1000000000);
  usleep(20000);
  CHECK(clock_get_time(up, &b) == KERN_SUCCESS);
  CHECK((b.tv_sec - a.tv_sec) * 1000000000LL + (b.tv_nsec - a.tv_nsec) >= 10000000);
  CHECK(clock_get_time(cal, &a) == KERN_SUCCESS && llabs((long long)a.tv_sec - (long long)time(0)) < 5);
  CHECK(clock_get_time(mach_task_self(), &a) != KERN_SUCCESS);
  CHECK(mach_port_deallocate(mach_task_self(), cal) == KERN_SUCCESS);
  CHECK(mach_port_deallocate(mach_task_self(), up) == KERN_SUCCESS);
  CHECK(clock_get_time(cal, &a) == KERN_SUCCESS);
  return 0;
}

#ifdef HAVE_QOS
static void* qos_thread(void* out) {
  qos_class_t c;
  int rel;

  pthread_get_qos_class_np(pthread_self(), &c, &rel);
  ((int*)out)[0] = (int)qos_class_self();
  ((int*)out)[1] = (int)c;
  ((int*)out)[2] = rel;
  ((int*)out)[3] = pthread_from_mach_thread_np(mach_thread_self()) == pthread_self();
  return 0;
}

static int check_qos(void) {
  pthread_attr_t a;
  pthread_t t;
  qos_class_t c = 99;
  int out[4], rel = 99;

  CHECK(qos_class_self() == QOS_CLASS_DEFAULT && qos_class_main() == QOS_CLASS_DEFAULT);
  CHECK(pthread_attr_init(&a) == 0);
  CHECK(pthread_attr_get_qos_class_np(&a, &c, &rel) == 0 && c == QOS_CLASS_UNSPECIFIED && rel == 0);
  CHECK(pthread_attr_set_qos_class_np(&a, QOS_CLASS_UTILITY, 1) == EINVAL);
  CHECK(pthread_attr_set_qos_class_np(&a, (qos_class_t)3, 0) == EINVAL);
  CHECK(pthread_attr_set_qos_class_np(&a, QOS_CLASS_UTILITY, -3) == 0);
  CHECK(pthread_attr_get_qos_class_np(&a, &c, &rel) == 0 && c == QOS_CLASS_UTILITY && rel == -3);
  CHECK(pthread_create(&t, &a, qos_thread, out) == 0 && pthread_join(t, 0) == 0);
  CHECK(out[0] == QOS_CLASS_UTILITY && out[1] == QOS_CLASS_UTILITY && out[2] == -3 && out[3]);
  CHECK(pthread_create(&t, 0, qos_thread, out) == 0 && pthread_join(t, 0) == 0);
  CHECK(out[0] == QOS_CLASS_DEFAULT && out[2] == 0 && out[3]);
  CHECK(pthread_set_qos_class_self_np(QOS_CLASS_BACKGROUND, -1) == 0 && qos_class_self() == QOS_CLASS_BACKGROUND);
  CHECK(qos_class_main() == QOS_CLASS_DEFAULT);
  CHECK(pthread_set_qos_class_self_np(QOS_CLASS_UNSPECIFIED, 0) == EINVAL);
  pthread_override_t o = pthread_override_qos_class_start_np(pthread_self(), QOS_CLASS_USER_INTERACTIVE, 0);
  CHECK(o && qos_class_self() == QOS_CLASS_BACKGROUND && pthread_override_qos_class_end_np(o) == 0);
  CHECK(pthread_from_mach_thread_np(4000) == 0);
  CHECK(pthread_from_mach_thread_np(mach_thread_self()) == pthread_self());
  return 0;
}

#else
static int check_qos(void) { return 0; }
#endif

#ifdef __LP64__
typedef struct section_64 sect_t;
typedef struct segment_command_64 seg_t;
typedef struct mach_header_64 header_t;
#define byheader getsectbynamefromheader_64
#else
typedef struct section sect_t;
typedef struct segment_command seg_t;
typedef struct mach_header header_t;
#define byheader getsectbynamefromheader
#endif

static int check_getsect(void) {
  const header_t* mh = (const header_t*)&_mh_execute_header; // a static program
  intptr_t slide = _dyld_get_image_vmaddr_slide(0);
  unsigned long size = 1;

  const sect_t* s = (const sect_t*)getsectbyname("__DATA", "__preflight");
  CHECK(s && s->size == sizeof marker && (const char*)(uintptr_t)s->addr + slide == marker);
  CHECK(byheader(mh, "__DATA", "__preflight") == s);
  CHECK(!getsectbyname("__DATA", "__none") && !getsectbyname("__NONE", "__preflight"));
  char* d = getsectdata("__DATA", "__preflight", &size);
  CHECK(d == (char*)(uintptr_t)s->addr && size == sizeof marker);
  CHECK(!getsectdata("__DATA", "__none", &size) && size == 0);
  const seg_t* g = (const seg_t*)getsegbyname("__TEXT");
  CHECK(g && !strcmp(g->segname, "__TEXT") && (uintptr_t)g->vmaddr + slide == (uintptr_t)mh);
  CHECK(!getsegbyname("__NONE"));
  return 0;
}

static int check_malloc(void) {
  char* p = typed_malloc(10, 1);
  CHECK(p);
  strcpy(p, "123456789");
  p = typed_realloc(p, 5000, 1);
  CHECK(p && !strcmp(p, "123456789") && malloc_size(p) >= 5000);
  typed_free(p, 1);
  unsigned char* z = typed_calloc(100, 7, 1);
  CHECK(z && !z[0] && !z[699]);
  typed_free(z, 1);
  void* q = typed_aligned(64, 128, 1);
  CHECK(q && !((uintptr_t)q % 64));
  typed_free(q, 1);
  errno = 0;
  CHECK(!typed_aligned(2, 8, 1) && errno == EINVAL);
  CHECK(typed_memalign(&q, 4096, 10, 1) == 0 && !((uintptr_t)q % 4096));
  typed_free(q, 1);
  q = typed_zone_malloc(malloc_default_zone(), 33, 1);
  CHECK(q && malloc_size(q) >= 33);
  typed_zone_free(malloc_default_zone(), q, 1);
  return 0;
}

static int check_blocks(void) {
  int x = 1;
  struct { int v[20]; } big = {{0}};

  CHECK(Block_size(^{ return x; }) >= sizeof(void*) * 3 + sizeof x);
  CHECK(Block_size(^{ return big.v[x]; }) >= sizeof big);
  return 0;
}

extern void NXFreeArchInfo(const NXArchInfo*); // not in old SDKs

static int check_fatarch(void) {
  struct fat_arch a[] = {{12, 6}, {12, 9}, {12, 11}, {0x0100000c, 0}, {0x0100000c, 2}, {0x01000007, 3}, {0x01000007, 8},
                         {7, 3}};
#ifdef FAT_MAGIC_64
  struct fat_arch_64 w[] = {{0x0100000c, 0}};
#endif
  uint32_t n8 = sizeof a / sizeof a[0];

  CHECK(NXFindBestFatArch(12, 11, a, n8) == &a[2]);
  CHECK(NXFindBestFatArch(12, 9, a, n8) == &a[1]);
  CHECK(NXFindBestFatArch(12, 7, a, n8) == 0); // armv5 runs none of them
  CHECK(NXFindBestFatArch(12, 10, a, n8) == &a[1]);
  CHECK(NXFindBestFatArch(12, 12, a, n8) == 0); // armv7k
  CHECK(NXFindBestFatArch(0x0100000c, 0x80000002, a, n8) == &a[4]);
  CHECK(NXFindBestFatArch(0x0100000c, 1, a, n8) == &a[3]);
  CHECK(NXFindBestFatArch(0x01000007, 3, a, n8) == &a[5]);
  CHECK(NXFindBestFatArch(0x01000007, 8, a, n8) == &a[6]);
  CHECK(NXFindBestFatArch(7, 4, a, n8) == &a[7]);
  CHECK(NXFindBestFatArch(18, 0, a, n8) == 0);
#ifdef FAT_MAGIC_64
  CHECK(NXFindBestFatArch_64(0x0100000c, 1, w, 1) == &w[0]);
#endif
  NXFreeArchInfo(NXGetArchInfoFromName("arm64"));
  return 0;
}

int main(void) {
  int (*const parts[])(void) = {check_clock, check_qos, check_getsect, check_malloc, check_blocks, check_fatarch};

  for (size_t i = 0; i < sizeof parts / sizeof parts[0]; i++) {
    n = (int)i * 40;
    int r = parts[i]();

    if (r)
      return r;
  }

  return 0;
}
