//--- attrlist.c
/* getattrlist, fgetattrlist, getattrlistat, getattrlistbulk and setattrlist. The expected output is what macOS 26 prints;
   the program prints the layout of the buffer and compares the values with stat. 64-bit programs only (the sizes of the
   times). */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/attr.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

static unsigned char buf[4096];

static void report(const char* what, int r) {
  if (r < 0)
    printf("%s: -1 errno %d\n", what, errno);
  else
    printf("%s: %d\n", what, r);
}

static int cmp(const void* a, const void* b) {
  return strcmp(*(char* const*)a, *(char* const*)b);
}

int main(void) {
  char parent[] = "/tmp/mrun-attrlist.XXXXXX", dir[64], file[96], sub[96];
  struct attrlist al;
  struct stat st;
  int fd;

  /* The length of a record depends on the name of the directory: only its parent differs between runs. */
  if (!mkdtemp(parent)) {
    perror(parent);
    return 1;
  }
  snprintf(dir, sizeof dir, "%s/mrun-attrlist-test", parent);
  snprintf(file, sizeof file, "%s/file", dir);
  snprintf(sub, sizeof sub, "%s/sub", dir);
  mkdir(dir, 0755);
  mkdir(sub, 0755);
  fd = open(file, O_RDWR | O_CREAT, 0640);
  write(fd, "hello", 5);
  stat(file, &st);

  memset(&al, 0, sizeof al);
  al.bitmapcount = ATTR_BIT_MAP_COUNT;
  al.commonattr = ATTR_CMN_RETURNED_ATTRS | ATTR_CMN_NAME | ATTR_CMN_OBJTYPE | ATTR_CMN_MODTIME | ATTR_CMN_OWNERID |
                  ATTR_CMN_ACCESSMASK | ATTR_CMN_FILEID;
  al.fileattr = ATTR_FILE_LINKCOUNT | ATTR_FILE_TOTALSIZE | ATTR_FILE_DATALENGTH | ATTR_FILE_IOBLOCKSIZE;
  al.dirattr = ATTR_DIR_ENTRYCOUNT;

  report("getattrlist file", getattrlist(file, &al, buf, sizeof buf, 0));

  {
    unsigned char* p = buf;
    uint32_t len = *(uint32_t*)p, c, v, d, f, k;
    attrreference_t name;
    struct timespec mod;
    uint32_t objtype, owner, mask, link, ioblock;
    uint64_t fileid, total, datalen;

    p += 4;
    memcpy(&c, p, 4);
    memcpy(&v, p + 4, 4);
    memcpy(&d, p + 8, 4);
    memcpy(&f, p + 12, 4);
    memcpy(&k, p + 16, 4);
    p += 20;
    printf("length %u, returned %x %x %x %x %x\n", len, c, v, d, f, k);
    memcpy(&name, p, 8);
    printf("name at %d length %u: %s\n", name.attr_dataoffset, name.attr_length, (char*)p + name.attr_dataoffset);
    p += 8;
    memcpy(&objtype, p, 4);
    p += 4;
    memcpy(&mod, p, sizeof mod);
    p += sizeof mod;
    memcpy(&owner, p, 4);
    p += 4;
    memcpy(&mask, p, 4);
    p += 4;
    memcpy(&fileid, p, 8);
    p += 8;
    memcpy(&link, p, 4);
    p += 4;
    memcpy(&total, p, 8);
    p += 8;
    memcpy(&ioblock, p, 4);
    p += 4;
    memcpy(&datalen, p, 8);
    p += 8;
    printf("objtype %u, mtime %s, owner %s, mask %s, fileid %s\n", objtype, mod.tv_sec == st.st_mtimespec.tv_sec &&
           mod.tv_nsec == st.st_mtimespec.tv_nsec ? "same" : "DIFFERENT", owner == st.st_uid ? "same" : "DIFFERENT",
           mask == st.st_mode ? "same" : "DIFFERENT", fileid == st.st_ino ? "same" : "DIFFERENT");
    printf("link %u, total %llu, ioblock %s, datalength %llu, data ends at name: %d\n", link, (unsigned long long)total,
           ioblock == (uint32_t)st.st_blksize ? "same" : "DIFFERENT", (unsigned long long)datalen, (size_t)(p - buf) + name.attr_length <= len);
  }

  report("getattrlist directory", getattrlist(dir, &al, buf, sizeof buf, 0));

  {
    uint32_t c, d, f;

    memcpy(&c, buf + 4, 4);
    memcpy(&d, buf + 12, 4);
    memcpy(&f, buf + 16, 4);
    printf("directory returned %x %x %x, length %u\n", c, d, f, *(uint32_t*)buf);
  }

  /* without ATTR_CMN_RETURNED_ATTRS */
  al.commonattr = ATTR_CMN_NAME | ATTR_CMN_OBJTYPE;
  al.fileattr = al.dirattr = 0;
  report("plain", getattrlist(file, &al, buf, sizeof buf, 0));
  printf("plain length %u, type %u\n", *(uint32_t*)buf, *(uint32_t*)(buf + 12));

  /* through a descriptor and relative to one */
  report("fgetattrlist", fgetattrlist(fd, &al, buf, sizeof buf, 0));
  {
    int dfd = open(dir, O_RDONLY);

    report("getattrlistat", getattrlistat(dfd, "file", &al, buf, sizeof buf, 0));
    printf("name %s\n", (char*)buf + 4 + *(int32_t*)(buf + 4));
    close(dfd);
  }

  /* bulk */
  {
    int dfd = open(dir, O_RDONLY | O_DIRECTORY);
    char* names[8];
    int count = 0, n;

    al.commonattr = ATTR_CMN_RETURNED_ATTRS | ATTR_CMN_NAME | ATTR_CMN_OBJTYPE;
    while ((n = getattrlistbulk(dfd, &al, buf, sizeof buf, 0)) > 0) {
      unsigned char* p = buf;

      for (int i = 0; i < n; i++) {
        uint32_t len = *(uint32_t*)p;
        int32_t off = *(int32_t*)(p + 4 + 20);

        names[count++] = strdup((char*)p + 4 + 20 + off);
        printf("record length %u type %u\n", len, *(uint32_t*)(p + 4 + 20 + 8));
        p += len;
      }
    }

    qsort(names, (size_t)count, sizeof names[0], cmp);
    printf("bulk: %d entries:", count);
    for (int i = 0; i < count; i++)
      printf(" %s", names[i]);
    printf("\n");
    close(dfd);
  }

  /* setattrlist */
  {
    struct { struct timespec mod; uint32_t mode; } set;
    struct attrlist sl;

    memset(&sl, 0, sizeof sl);
    sl.bitmapcount = ATTR_BIT_MAP_COUNT;
    sl.commonattr = ATTR_CMN_MODTIME | ATTR_CMN_ACCESSMASK;
    set.mod.tv_sec = 1000000000;
    set.mod.tv_nsec = 5000;
    set.mode = 0600;
    report("setattrlist", setattrlist(file, &sl, &set, sizeof set, 0));
    stat(file, &st);
    printf("mtime %ld mode %o\n", (long)st.st_mtimespec.tv_sec, st.st_mode & 07777);
  }

  /* errors */
  al.bitmapcount = 3;
  report("bad bitmapcount", getattrlist(file, &al, buf, sizeof buf, 0));
  al.bitmapcount = ATTR_BIT_MAP_COUNT;
  report("missing file", getattrlist("/tmp/mrun-attrlist-missing", &al, buf, sizeof buf, 0));

  close(fd);
  unlink(file);
  rmdir(sub);
  rmdir(dir);
  rmdir(parent);
  return 0;
}
//--- attrlist.expected
getattrlist file: 0
length 100, returned 82028409 0 0 20b 0
name at 68 length 5: file
objtype 1, mtime same, owner same, mask same, fileid same
link 1, total 5, ioblock same, datalength 5, data ends at name: 1
getattrlist directory: 0
directory returned 82028409 2 0, length 92
plain: 0
plain length 24, type 1
fgetattrlist: 0
getattrlistat: 0
name file
record length 48 type 1
record length 40 type 2
bulk: 2 entries: file sub
setattrlist: 0
mtime 1000000000 mode 600
bad bitmapcount: -1 errno 22
missing file: -1 errno 2
