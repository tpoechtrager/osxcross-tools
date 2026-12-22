// getsectdatafromFramework, getsectbynamefromheaderwithswap(_64) and NXCombineCpuSubtypes. Built twice: with -DPROBE as
// Probe.framework/Probe and without as the program that links it. The exit code is the number of the first check that
// fails.
#ifdef PROBE
__attribute__((used, section("__DATA,__probe"))) static const char probe[] = "from the framework";
void probe_load(void) {}
#else
#include <mach-o/arch.h>
#include <mach-o/getsect.h>
#include <mach-o/loader.h>
#include <mach/machine.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

void probe_load(void);

// not declared by the iPhoneOS 4.2 SDK
const struct section* getsectbynamefromheaderwithswap(struct mach_header*, const char*, const char*, int);
const struct section* getsectbynamefromheaderwithswap_64(struct mach_header_64*, const char*, const char*, int);

static int n;
#define CHECK(c) do { n++; if (!(c)) { fprintf(stderr, "check %d failed\n", n); return n; } } while (0)

#define B32(x) __builtin_bswap32(x)
#define B64(x) __builtin_bswap64(x)

static struct {
  struct mach_header h;
  struct load_command other;
  struct segment_command seg;
  struct section sec[2];
} m32;

static struct {
  struct mach_header_64 h;
  struct segment_command_64 seg;
  struct section_64 sec[1];
} m64;

int main(void) {
  unsigned long size = 99;
  char* data;

  probe_load();
  data = getsectdatafromFramework("Probe", "__DATA", "__probe", &size);
  CHECK(data && size == sizeof "from the framework" && !strcmp(data, "from the framework"));
  CHECK(!getsectdatafromFramework("Probe", "__DATA", "__none", &size) && size == 0);
  CHECK(!getsectdatafromFramework("NoSuch", "__DATA", "__probe", &size) && size == 0);

  m32.h.magic = B32(MH_MAGIC);
  m32.h.ncmds = B32(2);
  m32.other.cmd = B32(LC_UUID);
  m32.other.cmdsize = B32(sizeof m32.other);
  m32.seg.cmd = B32(LC_SEGMENT);
  m32.seg.cmdsize = B32(sizeof m32.seg + sizeof m32.sec);
  m32.seg.nsects = B32(2);
  strcpy(m32.sec[1].segname, "__DATA");
  strcpy(m32.sec[1].sectname, "__x");
  m32.sec[1].addr = B32(0x1234);
  m32.sec[1].size = B32(56);
  const struct section* s = getsectbynamefromheaderwithswap(&m32.h, "__DATA", "__x", 1);
  CHECK(s == &m32.sec[1] && s->addr == 0x1234 && s->size == 56 && m32.seg.nsects == 2);
  CHECK(m32.other.cmd == B32(LC_UUID) && m32.h.ncmds == B32(2));
  m32.h.magic = MH_MAGIC;
  m32.h.ncmds = 2;
  m32.other.cmd = LC_UUID;
  m32.other.cmdsize = sizeof m32.other;
  CHECK(getsectbynamefromheaderwithswap(&m32.h, "__DATA", "__x", 0) == &m32.sec[1]);
  CHECK(!getsectbynamefromheaderwithswap(&m32.h, "__DATA", "__y", 0));

#if __ARM_ARCH != 6 // the iOS 4.2 SDK to link against has no _64 call
  m64.h.magic = B32(MH_MAGIC_64);
  m64.h.ncmds = B32(1);
  m64.seg.cmd = B32(LC_SEGMENT_64);
  m64.seg.cmdsize = B32(sizeof m64.seg + sizeof m64.sec);
  m64.seg.nsects = B32(1);
  strcpy(m64.sec[0].segname, "__TEXT");
  strcpy(m64.sec[0].sectname, "__y");
  m64.sec[0].addr = B64(0x123456789aULL);
  const struct section_64* t = (const void*)getsectbynamefromheaderwithswap_64(&m64.h, "__TEXT", "__y", 1);
  CHECK(t == &m64.sec[0] && t->addr == 0x123456789aULL);
#endif

  CHECK(NXCombineCpuSubtypes(CPU_TYPE_ARM, 9, 9) == 9 && NXCombineCpuSubtypes(CPU_TYPE_ARM, 6, 9) == 9);
  CHECK(NXCombineCpuSubtypes(CPU_TYPE_ARM, 11, 0) == 11 && NXCombineCpuSubtypes(CPU_TYPE_ARM, 10, 11) == -1);
  CHECK(NXCombineCpuSubtypes(CPU_TYPE_X86_64, 3, 8) == 8 && NXCombineCpuSubtypes(CPU_TYPE_I386, 3, 3) == 3);
  CHECK(NXCombineCpuSubtypes(0x0100000c, 0, 1) == 1 && NXCombineCpuSubtypes(0x0100000c, 1, 2) == -1); // ARM64
  CHECK(NXCombineCpuSubtypes(12345, 1, 2) == -1);
  return 0;
}
#endif
