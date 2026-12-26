//--- attrlist-volume.c
/* getattrlist with volume attributes. The expected output is what macOS 26 prints; the values are compared with statfs
   of the same path (the names of the volumes and the capabilities differ between systems). */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/attr.h>
#include <sys/mount.h>
#include <unistd.h>

static unsigned char buf[2048];

static const char* ref(unsigned char* at) {
  return (const char*)at + *(int32_t*)at;
}

int main(void) {
  struct attrlist al;
  struct statfs fs;
  int r;

  statfs("/tmp", &fs);
  memset(&al, 0, sizeof al);
  al.bitmapcount = ATTR_BIT_MAP_COUNT;
  al.volattr = ATTR_VOL_INFO | ATTR_VOL_FSTYPE | ATTR_VOL_SIZE | ATTR_VOL_SPACEFREE | ATTR_VOL_SPACEAVAIL | ATTR_VOL_IOBLOCKSIZE;
  r = getattrlist("/tmp", &al, buf, sizeof buf, 0);
  printf("numbers: %d, length %u\n", r, *(uint32_t*)buf);

  uint32_t fstype = *(uint32_t*)(buf + 4), ioblock = *(uint32_t*)(buf + 32);
  uint64_t size, avail;

  memcpy(&size, buf + 8, 8);
  memcpy(&avail, buf + 24, 8);
  printf("fstype %s, size %s, space available %s, ioblocksize %s\n", fstype == fs.f_type ? "same" : "DIFFERENT",
         size == (uint64_t)fs.f_blocks * fs.f_bsize ? "same" : "DIFFERENT", avail > 0 && avail <= size ? "plausible" : "BAD",
         ioblock == (uint32_t)fs.f_iosize || ioblock == fs.f_bsize ? "plausible" : "BAD");

  al.volattr = ATTR_VOL_INFO | ATTR_VOL_NAME | ATTR_VOL_MOUNTPOINT | ATTR_VOL_MOUNTEDDEVICE;
  r = getattrlist("/tmp", &al, buf, sizeof buf, 0);
  printf("strings: %d, mount point %s, name %s, device %s\n", r, strcmp(ref(buf + 4), fs.f_mntonname) == 0 ? "same" : "DIFFERENT",
         *ref(buf + 12) ? "set" : "EMPTY", strcmp(ref(buf + 20), fs.f_mntfromname) == 0 ? "same" : "DIFFERENT");

  al.volattr = ATTR_VOL_INFO | ATTR_VOL_CAPABILITIES;
  r = getattrlist("/tmp", &al, buf, sizeof buf, 0);
  printf("capabilities: %d, length %u\n", r, *(uint32_t*)buf);

  al.volattr = ATTR_VOL_INFO | ATTR_VOL_MINALLOCATION | ATTR_VOL_MOUNTFLAGS;
  r = getattrlist("/tmp", &al, buf, sizeof buf, 0);
  printf("min allocation: %d, length %u, %llu\n", r, *(uint32_t*)buf, (unsigned long long)*(uint64_t*)(buf + 4));

  al.volattr = ATTR_VOL_INFO;
  al.commonattr = ATTR_CMN_RETURNED_ATTRS | ATTR_CMN_NAME;
  r = getattrlist("/tmp", &al, buf, sizeof buf, 0);
  printf("with common: %d, returned common %x vol %x\n", r, *(uint32_t*)(buf + 4), *(uint32_t*)(buf + 8));
  return 0;
}
//--- attrlist-volume.expected
numbers: 0, length 36
fstype same, size same, space available plausible, ioblocksize plausible
strings: 0, mount point same, name set, device same
capabilities: 0, length 36
min allocation: 0, length 16, 4096
with common: 0, returned common 80000001 vol 0
