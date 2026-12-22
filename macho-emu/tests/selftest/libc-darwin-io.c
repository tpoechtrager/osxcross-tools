// The calls of macOS that libuv imports: select$DARWIN_EXTSN, close$NOCANCEL, sendfile, lutimes, setgroups,
// sendmsg_x and recvmsg_x. The exit code is the number of the first check that fails.
#define _DARWIN_UNLIMITED_SELECT 1
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <unistd.h>

extern int close_nocancel(int) __asm("_close$NOCANCEL");
extern int setgroups(int, const gid_t*);

struct msghdr_x {
  struct msghdr hdr;
  size_t datalen;
};
extern ssize_t sendmsg_x(int, struct msghdr_x*, u_int, int);
extern ssize_t recvmsg_x(int, struct msghdr_x*, u_int, int);

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

int main(void) {
  // A set that is longer than fd_set: the descriptors above FD_SETSIZE are not open.
  static int32_t set[64];
  int p[2];
  CHECK(pipe(p) == 0 && write(p[1], "x", 1) == 1);
  set[p[0] / 32] |= 1 << (p[0] % 32);
  struct timeval tv = {5, 0};
  CHECK(select(1500, (fd_set*)set, 0, 0, &tv) == 1);
  CHECK(set[p[0] / 32] == 1 << (p[0] % 32));
  CHECK(close_nocancel(p[0]) == 0 && close_nocancel(p[1]) == 0);
  CHECK(close_nocancel(p[0]) == -1 && errno == EBADF);

  const char* tmp = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";
  char dir[512], file[600], link[600];
  strlcpy(dir, tmp, sizeof(dir));
  strlcat(dir, "/darwin-io-XXXXXX", sizeof(dir));
  CHECK(mkdtemp(dir) != 0);
  strlcpy(file, dir, sizeof(file));
  strlcat(file, "/file", sizeof(file));
  strlcpy(link, dir, sizeof(link));
  strlcat(link, "/link", sizeof(link));

  int fd = open(file, O_RDWR | O_CREAT, 0600);
  CHECK(fd >= 0 && write(fd, "0123456789", 10) == 10);

  // lutimes changes the link, not the file.
  struct timeval times[2] = {{1000000, 0}, {2000000, 0}};
  struct stat st;
  CHECK(symlink(file, link) == 0 && lutimes(link, times) == 0);
  CHECK(lstat(link, &st) == 0 && st.st_mtimespec.tv_sec == 2000000);
  CHECK(stat(file, &st) == 0 && st.st_mtimespec.tv_sec != 2000000);

  int s[2];
  char buf[64];
  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, s) == 0);

  off_t len = 4;
  CHECK(sendfile(fd, s[0], 2, &len, 0, 0) == 0 && len == 4);
  CHECK(read(s[1], buf, sizeof(buf)) == 4 && memcmp(buf, "2345", 4) == 0);

  struct iovec head = {(void*)"<", 1}, tail = {(void*)">", 1};
  struct sf_hdtr hdtr = {&head, 1, &tail, 1};
  len = 0;  // up to the end of the file
  CHECK(sendfile(fd, s[0], 7, &len, &hdtr, 0) == 0 && len == 5);
  CHECK(read(s[1], buf, sizeof(buf)) == 5 && memcmp(buf, "<789>", 5) == 0);

  len = 1;
  CHECK(sendfile(fd, fd, 0, &len, 0, 0) == -1 && errno == ENOTSOCK);
  close(s[0]);
  close(s[1]);

  if (geteuid() != 0) {
    gid_t g = getgid();
    CHECK(setgroups(1, &g) == -1 && errno == EPERM);
  }

  int a = socket(AF_INET, SOCK_DGRAM, 0), b = socket(AF_INET, SOCK_DGRAM, 0);
  struct sockaddr_in to = {0};
  socklen_t tolen = sizeof(to);
  to.sin_family = AF_INET;
  to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  CHECK(a >= 0 && b >= 0 && bind(b, (struct sockaddr*)&to, sizeof(to)) == 0);
  CHECK(getsockname(b, (struct sockaddr*)&to, &tolen) == 0 && connect(a, (struct sockaddr*)&to, sizeof(to)) == 0);

  struct iovec out[2] = {{(void*)"one", 3}, {(void*)"three", 5}};
  struct msghdr_x m[3];
  memset(m, 0, sizeof(m));
  m[0].hdr.msg_iov = &out[0];
  m[1].hdr.msg_iov = &out[1];
  m[0].hdr.msg_iovlen = m[1].hdr.msg_iovlen = 1;
  CHECK(sendmsg_x(a, m, 2, MSG_DONTWAIT) == 2);

  fd_set r;
  FD_ZERO(&r);
  FD_SET(b, &r);
  CHECK(select(b + 1, &r, 0, 0, &tv) == 1);
  usleep(100000);  // both datagrams are there

  char in[3][16];
  struct iovec iov[3];
  memset(m, 0, sizeof(m));
  for (int i = 0; i < 3; i++) {
    iov[i].iov_base = in[i];
    iov[i].iov_len = sizeof(in[i]);
    m[i].hdr.msg_iov = &iov[i];
    m[i].hdr.msg_iovlen = 1;
  }
  CHECK(recvmsg_x(b, m, 3, MSG_DONTWAIT) == 2);
  CHECK(m[0].datalen == 3 && m[1].datalen == 5 && memcmp(in[1], "three", 5) == 0);
  CHECK(recvmsg_x(b, m, 3, MSG_DONTWAIT) == -1 && errno == EAGAIN);

  unlink(link);
  unlink(file);
  rmdir(dir);
  return 0;
}
