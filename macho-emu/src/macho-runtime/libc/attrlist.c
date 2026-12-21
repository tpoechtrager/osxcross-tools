/* getattrlist, fgetattrlist, getattrlistat and getattrlistbulk for the attributes that stat, statfs and the directory
   hold; setattrlist for the times, the mode and the owner. The layout of the buffer is that of macOS 26 (packed to 4
   bytes, the length first, ATTR_CMN_RETURNED_ATTRS next, then the common, directory and file attributes in the order of
   their bits, the data of the names at the end). Declared here, not taken from <sys/attr.h>: the SDKs of old systems
   lack it. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

/* The SDKs declare the options as unsigned int or as unsigned long, so these are defined under other names. */
int emu_getattrlist(const char* path, void* al, void* buf, size_t size, unsigned int options) __asm("_getattrlist");
int emu_fgetattrlist(int fd, void* al, void* buf, size_t size, unsigned int options) __asm("_fgetattrlist");
int emu_setattrlist(const char* path, void* al, void* buf, size_t size, uint32_t options) __asm("_setattrlist");
int emu_fsetattrlist(int fd, void* al, void* buf, size_t size, uint32_t options) __asm("_fsetattrlist");

struct emu_attrlist {
  unsigned short bitmapcount, reserved;
  uint32_t commonattr, volattr, dirattr, fileattr, forkattr;
};

enum {
  CMN_NAME = 0x1, CMN_DEVID = 0x2, CMN_FSID = 0x4, CMN_OBJTYPE = 0x8, CMN_OBJTAG = 0x10, CMN_OBJID = 0x20,
  CMN_CRTIME = 0x200, CMN_MODTIME = 0x400, CMN_CHGTIME = 0x800, CMN_ACCTIME = 0x1000, CMN_BKUPTIME = 0x2000,
  CMN_OWNERID = 0x8000, CMN_GRPID = 0x10000, CMN_ACCESSMASK = 0x20000, CMN_FLAGS = 0x40000, CMN_FILEID = 0x2000000,
  CMN_FULLPATH = 0x8000000, CMN_ERROR = 0x20000000
};
#define CMN_RETURNED_ATTRS 0x80000000u
#define CMN_SUPPORTED (CMN_NAME | CMN_DEVID | CMN_FSID | CMN_OBJTYPE | CMN_OBJTAG | CMN_OBJID | CMN_CRTIME | CMN_MODTIME | \
                       CMN_CHGTIME | CMN_ACCTIME | CMN_BKUPTIME | CMN_OWNERID | CMN_GRPID | CMN_ACCESSMASK | CMN_FLAGS | \
                       CMN_FILEID | CMN_FULLPATH | CMN_ERROR)

enum { DIR_LINKCOUNT = 1, DIR_ENTRYCOUNT = 2, DIR_ALLOCSIZE = 8, DIR_IOBLOCKSIZE = 0x10, DIR_DATALENGTH = 0x20 };
#define DIR_SUPPORTED (DIR_LINKCOUNT | DIR_ENTRYCOUNT | DIR_ALLOCSIZE | DIR_IOBLOCKSIZE | DIR_DATALENGTH)
enum { FILE_LINKCOUNT = 1, FILE_TOTALSIZE = 2, FILE_ALLOCSIZE = 4, FILE_IOBLOCKSIZE = 8, FILE_DATALENGTH = 0x200,
       FILE_DATAALLOCSIZE = 0x400 };
#define FILE_SUPPORTED (FILE_LINKCOUNT | FILE_TOTALSIZE | FILE_ALLOCSIZE | FILE_IOBLOCKSIZE | FILE_DATALENGTH | FILE_DATAALLOCSIZE)

enum { OPT_NOFOLLOW = 1, OPT_REPORT_FULLSIZE = 4, OPT_PACK_INVAL_ATTRS = 8 };
enum { VNON, VREG, VDIR, VBLK, VCHR, VLNK, VSOCK, VFIFO };

struct out {
  unsigned char buf[8192];
  size_t len;
};

static void put(struct out* o, const void* p, size_t n) {
  if (o->len + n <= sizeof o->buf)
    memcpy(o->buf + o->len, p, n);
  o->len += n;
}

static void put32(struct out* o, uint32_t v) {
  put(o, &v, 4);
}

static void put64(struct out* o, uint64_t v) {
  put(o, &v, 8);
}

static void put_time(struct out* o, struct timespec t) {
  put(o, &t, sizeof t);
}

static int objtype(mode_t m) {
  switch (m & S_IFMT) {
    case S_IFREG: return VREG;
    case S_IFDIR: return VDIR;
    case S_IFBLK: return VBLK;
    case S_IFCHR: return VCHR;
    case S_IFLNK: return VLNK;
    case S_IFSOCK: return VSOCK;
    case S_IFIFO: return VFIFO;
    default: return VNON;
  }
}

static uint32_t entry_count(const char* path, int fd) {
  DIR* d = fd >= 0 ? fdopendir(dup(fd)) : opendir(path);
  uint32_t n = 0;

  if (!d)
    return 0;

  for (struct dirent* e; (e = readdir(d));)
    if (strcmp(e->d_name, ".") && strcmp(e->d_name, ".."))
      n++;

  closedir(d);
  return n;
}

/* Builds the record of one object after the length word. NAME is for ATTR_CMN_NAME, FULL for ATTR_CMN_FULLPATH. */
static int build(struct out* o, const struct emu_attrlist* al, const struct stat* st, const struct statfs* fs, const char* name,
                 const char* full, const char* path, int fd, unsigned options, int bulk) {
  uint32_t cmn = al->commonattr, dir = al->dirattr, file = al->fileattr;
  int isdir = S_ISDIR(st->st_mode);
  uint32_t ret_cmn = 0, ret_dir = 0, ret_file = 0;
  size_t name_at = 0, full_at = 0, ret_at = 0;

  if ((al->volattr || al->forkattr) && !(options & OPT_PACK_INVAL_ATTRS)) {
    errno = EINVAL;
    return -1;
  }

  /* what is returned */
  ret_cmn = cmn & (CMN_SUPPORTED | CMN_RETURNED_ATTRS);
  ret_dir = isdir ? dir & DIR_SUPPORTED : 0;
  ret_file = !isdir ? file & FILE_SUPPORTED : 0;

  if (!(cmn & CMN_RETURNED_ATTRS) && ((cmn & ~(uint32_t)CMN_SUPPORTED) || (isdir && (dir & ~(uint32_t)DIR_SUPPORTED)) ||
                                       (!isdir && (file & ~(uint32_t)FILE_SUPPORTED)))) {
    errno = EINVAL;
    return -1;
  }

  o->len = 0;
  put32(o, 0); /* the length */

  if (cmn & CMN_RETURNED_ATTRS) {
    ret_at = o->len;
    put32(o, ret_cmn);
    put32(o, 0);
    put32(o, ret_dir);
    put32(o, ret_file);
    put32(o, 0);
  }

  if (ret_cmn & CMN_NAME) {
    name_at = o->len;
    put32(o, 0);
    put32(o, 0);
  }
  if (ret_cmn & CMN_DEVID)
    put32(o, (uint32_t)st->st_dev);
  if (ret_cmn & CMN_FSID) {
    put32(o, (uint32_t)fs->f_fsid.val[0]);
    put32(o, (uint32_t)fs->f_fsid.val[1]);
  }
  if (ret_cmn & CMN_OBJTYPE)
    put32(o, (uint32_t)objtype(st->st_mode));
  if (ret_cmn & CMN_OBJTAG)
    put32(o, 0);
  if (ret_cmn & CMN_OBJID) {
    put32(o, (uint32_t)st->st_ino);
    put32(o, (uint32_t)st->st_gen);
  }
  if (ret_cmn & CMN_CRTIME)
    put_time(o, st->st_birthtimespec);
  if (ret_cmn & CMN_MODTIME)
    put_time(o, st->st_mtimespec);
  if (ret_cmn & CMN_CHGTIME)
    put_time(o, st->st_ctimespec);
  if (ret_cmn & CMN_ACCTIME)
    put_time(o, st->st_atimespec);
  if (ret_cmn & CMN_BKUPTIME) {
    struct timespec zero = {0, 0};

    put_time(o, zero);
  }
  if (ret_cmn & CMN_OWNERID)
    put32(o, (uint32_t)st->st_uid);
  if (ret_cmn & CMN_GRPID)
    put32(o, (uint32_t)st->st_gid);
  if (ret_cmn & CMN_ACCESSMASK)
    put32(o, (uint32_t)st->st_mode);
  if (ret_cmn & CMN_FLAGS)
    put32(o, (uint32_t)st->st_flags);
  if (ret_cmn & CMN_FILEID)
    put64(o, (uint64_t)st->st_ino);
  if (ret_cmn & CMN_FULLPATH) {
    full_at = o->len;
    put32(o, 0);
    put32(o, 0);
  }
  if (ret_cmn & CMN_ERROR)
    put32(o, 0);

  if (isdir) {
    if (ret_dir & DIR_LINKCOUNT)
      put32(o, (uint32_t)st->st_nlink);
    if (ret_dir & DIR_ENTRYCOUNT)
      put32(o, entry_count(path, fd));
    if (ret_dir & DIR_ALLOCSIZE)
      put64(o, (uint64_t)st->st_blocks * 512);
    if (ret_dir & DIR_IOBLOCKSIZE)
      put32(o, (uint32_t)st->st_blksize);
    if (ret_dir & DIR_DATALENGTH)
      put64(o, (uint64_t)st->st_size);
  } else {
    if (ret_file & FILE_LINKCOUNT)
      put32(o, (uint32_t)st->st_nlink);
    if (ret_file & FILE_TOTALSIZE)
      put64(o, (uint64_t)st->st_size);
    if (ret_file & FILE_ALLOCSIZE)
      put64(o, (uint64_t)st->st_blocks * 512);
    if (ret_file & FILE_IOBLOCKSIZE)
      put32(o, (uint32_t)st->st_blksize);
    if (ret_file & FILE_DATALENGTH)
      put64(o, (uint64_t)st->st_size);
    if (ret_file & FILE_DATAALLOCSIZE)
      put64(o, (uint64_t)st->st_blocks * 512);
  }

  /* the data of the references, each with its NUL, then the padding to 4 bytes */
  struct { size_t at; const char* s; } refs[2] = {{name_at, name}, {full_at, full}};

  for (int i = 0; i < 2; i++) {
    if (!refs[i].at)
      continue;

    uint32_t ref[2], n = (uint32_t)strlen(refs[i].s) + 1;

    ref[0] = (uint32_t)(o->len - refs[i].at);
    ref[1] = n;
    if (refs[i].at + 8 <= sizeof o->buf)
      memcpy(o->buf + refs[i].at, ref, 8);
    put(o, refs[i].s, n);
    while (o->len & 3)
      put(o, "", 1);
  }

  (void)ret_at;

  if (bulk) /* the records of getattrlistbulk are a multiple of 8 bytes */
    while (o->len & 7)
      put(o, "", 1);

  if (o->len > sizeof o->buf) {
    errno = ENOMEM;
    return -1;
  }

  memcpy(o->buf, &(uint32_t){(uint32_t)o->len}, 4);
  return 0;
}

static int deliver(struct out* o, void* buf, size_t size) {
  memcpy(buf, o->buf, o->len < size ? o->len : size);
  return 0;
}

static int check(const struct emu_attrlist* al) {
  if (!al || al->bitmapcount != 5) {
    errno = EINVAL;
    return -1;
  }

  return 0;
}

static const char* base_name(const char* path) {
  const char* s = strrchr(path, '/');

  return s && s[1] ? s + 1 : path;
}

static int attrs_of(int fd, const char* path, unsigned options, struct stat* st, struct statfs* fs) {
  if (fd >= 0)
    return fstat(fd, st) < 0 || fstatfs(fd, fs) < 0 ? -1 : 0;
  if (options & OPT_NOFOLLOW)
    return lstat(path, st) < 0 || statfs(path, fs) < 0 ? -1 : 0;
  return stat(path, st) < 0 || statfs(path, fs) < 0 ? -1 : 0;
}

static int one(int fd, const char* path, const char* name, void* al, void* buf, size_t size, unsigned long options) {
  struct stat st;
  struct statfs fs;
  struct out* o;
  char full[1024];
  int r;

  if (check(al) < 0 || (!buf && size))
    return -1;
  if (attrs_of(fd, path, (unsigned)options, &st, &fs) < 0)
    return -1;

  o = malloc(sizeof *o);

  if (!o)
    return -1;

  if (fd < 0 && path[0] == '/')
    strncpy(full, path, sizeof full - 1), full[sizeof full - 1] = 0;
  else if (fd < 0 && getcwd(full, sizeof full - 2)) {
    size_t n = strlen(full);

    full[n] = '/';
    strncpy(full + n + 1, path, sizeof full - n - 2);
  } else
    strcpy(full, path ? path : "");

  r = build(o, al, &st, &fs, name, full, path, fd, (unsigned)options, 0);

  if (r == 0)
    deliver(o, buf, size);
  free(o);
  return r;
}

int emu_getattrlist(const char* path, void* al, void* buf, size_t size, unsigned int options) {
  return one(-1, path, base_name(path), al, buf, size, options);
}

int emu_fgetattrlist(int fd, void* al, void* buf, size_t size, unsigned int options) {
  return one(fd, NULL, "", al, buf, size, options);
}

int getattrlistat(int dirfd, const char* path, void* al, void* buf, size_t size, unsigned long options) {
  if (path[0] == '/' || dirfd == -2) /* AT_FDCWD */
    return one(-1, path, base_name(path), al, buf, size, options);

  int fd = openat(dirfd, path, O_RDONLY | O_NONBLOCK | ((options & OPT_NOFOLLOW) ? O_NOFOLLOW : 0));

  if (fd < 0)
    return -1;

  int r = one(fd, NULL, base_name(path), al, buf, size, options);
  int saved = errno;

  close(fd);
  errno = saved;
  return r;
}

/* Records for the entries of the directory FD that fit into the buffer; the number of records, 0 at the end. The
   position is that of a DIR that stays open as long as FD does (one slot per descriptor, as the descriptor of Darwin
   keeps its own offset). */
static struct { int fd; DIR* dir; } bulk_state[16];

int getattrlistbulk(int dirfd, void* al, void* buf, size_t size, uint64_t options) {
  DIR* d = NULL;
  int slot = -1;

  if (check(al) < 0)
    return -1;

  for (int i = 0; i < 16; i++)
    if (bulk_state[i].dir && bulk_state[i].fd == dirfd)
      slot = i;

  if (slot < 0) {
    for (int i = 0; i < 16 && slot < 0; i++)
      if (!bulk_state[i].dir)
        slot = i;
    if (slot < 0) {
      errno = EMFILE;
      return -1;
    }

    int dup_fd = dup(dirfd);

    if (dup_fd < 0 || !(d = fdopendir(dup_fd))) {
      if (dup_fd >= 0)
        close(dup_fd);
      errno = ENOTDIR;
      return -1;
    }

    bulk_state[slot].fd = dirfd;
    bulk_state[slot].dir = d;
  }

  d = bulk_state[slot].dir;

  struct out* o = malloc(sizeof *o);
  size_t used = 0;
  int count = 0;

  if (!o)
    return -1;

  for (;;) {
    long pos = telldir(d);
    struct dirent* e = readdir(d);
    struct stat st;
    struct statfs fs;

    if (!e)
      break;
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
      continue;
    if (fstatat(dirfd, e->d_name, &st, AT_SYMLINK_NOFOLLOW) < 0 || fstatfs(dirfd, &fs) < 0)
      continue;
    if (build(o, al, &st, &fs, e->d_name, e->d_name, e->d_name, -1, (unsigned)options, 1) < 0) {
      free(o);
      return -1;
    }

    if (used + o->len > size) {
      seekdir(d, pos);
      if (!count) {
        free(o);
        errno = ERANGE;
        return -1;
      }

      break;
    }

    memcpy((unsigned char*)buf + used, o->buf, o->len);
    used += o->len;
    count++;
  }

  free(o);

  if (!count) {
    closedir(d);
    bulk_state[slot].dir = NULL;
  }

  return count;
}

/* setattrlist: the times, the mode and the owner. */
static int set_one(int fd, const char* path, struct emu_attrlist* al, void* buf, size_t size, unsigned long options) {
  const unsigned char* p = buf;
  struct timespec times[2] = {{0, UTIME_OMIT}, {0, UTIME_OMIT}};
  uid_t uid = (uid_t)-1;
  gid_t gid = (gid_t)-1;
  mode_t mode = (mode_t)-1;
  uint32_t cmn = al->commonattr;
  size_t at = 0;

  (void)size;

  if (check(al) < 0)
    return -1;
  if ((cmn & ~(uint32_t)(CMN_MODTIME | CMN_ACCTIME | CMN_OWNERID | CMN_GRPID | CMN_ACCESSMASK)) || al->volattr ||
      al->dirattr || al->fileattr || al->forkattr) {
    errno = EINVAL;
    return -1;
  }

  /* the order of the bits: modification time, access time (the creation time is not settable here), owner, group, mode */
  if (cmn & CMN_MODTIME) {
    memcpy(&times[1], p + at, sizeof(struct timespec));
    at += sizeof(struct timespec);
  }
  if (cmn & CMN_ACCTIME) {
    memcpy(&times[0], p + at, sizeof(struct timespec));
    at += sizeof(struct timespec);
  }
  if (cmn & CMN_OWNERID) {
    uint32_t v;
    memcpy(&v, p + at, 4);
    uid = v;
    at += 4;
  }
  if (cmn & CMN_GRPID) {
    uint32_t v;
    memcpy(&v, p + at, 4);
    gid = v;
    at += 4;
  }
  if (cmn & CMN_ACCESSMASK) {
    uint32_t v;
    memcpy(&v, p + at, 4);
    mode = (mode_t)v;
  }

  int nofollow = (options & OPT_NOFOLLOW) ? AT_SYMLINK_NOFOLLOW : 0;

  if ((cmn & (CMN_MODTIME | CMN_ACCTIME)) &&
      (fd >= 0 ? futimens(fd, times) : utimensat(AT_FDCWD, path, times, nofollow)) < 0)
    return -1;
  if ((uid != (uid_t)-1 || gid != (gid_t)-1) && (fd >= 0 ? fchown(fd, uid, gid) : lchown(path, uid, gid)) < 0)
    return -1;
  if (mode != (mode_t)-1 && (fd >= 0 ? fchmod(fd, mode & 07777) : chmod(path, mode & 07777)) < 0)
    return -1;
  return 0;
}

int emu_setattrlist(const char* path, void* al, void* buf, size_t size, uint32_t options) {
  return set_one(-1, path, al, buf, size, options);
}

int emu_fsetattrlist(int fd, void* al, void* buf, size_t size, uint32_t options) {
  return set_one(fd, NULL, al, buf, size, options);
}
