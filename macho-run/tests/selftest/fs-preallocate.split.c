//--- fs-preallocate.c
/* fcntl(F_PREALLOCATE), which linkers use, ioctl(FIOCLEX), fchflags, and the paths below /private. The expected output is
   what macOS 27 prints. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

static void try(const char* what, int fd, unsigned flags, int mode, off_t offset, off_t length) {
  fstore_t s = {flags, mode, offset, length, -1};
  struct stat st = {0};
  int r;

  errno = 0;
  r = fcntl(fd, F_PREALLOCATE, &s);
  fstat(fd, &st);
  printf("%s: %d %d allocated %lld size %lld\n", what, r, errno, r ? 0LL : (long long)s.fst_bytesalloc,
         S_ISREG(st.st_mode) ? (long long)st.st_size : -1LL);
}

int main(void) {
  char path[] = "/private/tmp/preallocate.XXXXXX", c = 0;
  int fd = mkstemp(path), ro, p[2], r;
  struct stat st;

  printf("file in /private/tmp: %d, the same in /tmp: %d\n", fd >= 0, access(path + 8, F_OK));
  printf("/private/etc/passwd: %d\n", access("/private/etc/passwd", R_OK));
  try("allocate", fd, F_ALLOCATECONTIG | F_ALLOCATEALL, F_PEOFPOSMODE, 0, 1 << 20);
  fstat(fd, &st);
  printf("blocks: %d\n", st.st_blocks * 512 >= 1 << 20);
  try("nothing", fd, 0, F_PEOFPOSMODE, 0, 0);
  try("offset", fd, 0, F_PEOFPOSMODE, 4096, 4096);
  try("from the volume", fd, 0, F_VOLPOSMODE, 0, 4096);
  try("negative", fd, 0, F_PEOFPOSMODE, 0, -1);
  write(fd, "text", 4);
  try("with data", fd, F_ALLOCATEALL, F_PEOFPOSMODE, 0, 8192);
  pread(fd, &c, 1, 3);
  printf("data kept: %d\n", c == 't');
  ro = open(path, O_RDONLY);
  try("read only", ro, F_ALLOCATEALL, F_PEOFPOSMODE, 0, 8192);
  pipe(p);
  try("pipe", p[1], F_ALLOCATEALL, F_PEOFPOSMODE, 0, 8192);

  r = ioctl(fd, FIOCLEX);
  printf("FIOCLEX: %d %d\n", r, fcntl(fd, F_GETFD));
  r = ioctl(fd, FIONCLEX);
  printf("FIONCLEX: %d %d\n", r, fcntl(fd, F_GETFD));
  close(p[0]);
  errno = 0;
  r = ioctl(p[0], FIOCLEX);
  printf("closed: %d %d\n", r, errno);
  printf("fchflags: %d\n", fchflags(fd, 0));
  unlink(path);
  return 0;
}
//--- fs-preallocate.expected
file in /private/tmp: 1, the same in /tmp: 0
/private/etc/passwd: 0
allocate: 0 0 allocated 1048576 size 0
blocks: 1
nothing: 0 0 allocated 0 size 0
offset: -1 22 allocated 0 size 0
from the volume: -1 22 allocated 0 size 0
negative: -1 22 allocated 0 size 0
with data: 0 0 allocated 8192 size 4
data kept: 1
read only: -1 9 allocated 0 size 4
pipe: -1 9 allocated 0 size -1
FIOCLEX: 0 1
FIONCLEX: 0 0
closed: -1 9
fchflags: 0
