//--- sock-darwin.c
// Socket behavior that differs between Darwin and Linux: shutdown of a side that is shut already, SO_ACCEPTCONN,
// O_NONBLOCK of an accepted socket and select on descriptors beyond the descriptor table. The expected output,
// sock-darwin.expected, is from macOS 26.
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

// Waits until the end of the stream has arrived: the socket is readable.
static void eof(int fd)
{
  struct pollfd p = {fd, POLLIN, 0};

  poll(&p, 1, 2000);
}

static void pr(const char* what, int fd, int how)
{
  int r = shutdown(fd, how);
  printf("%s: %d errno %d\n", what, r, r < 0 ? errno : 0);
}

static void pair(int* c, int* s, int* l)
{
  struct sockaddr_in a;
  socklen_t n = sizeof a;
  int ls = socket(AF_INET, SOCK_STREAM, 0);

  memset(&a, 0, sizeof a);
  a.sin_len = sizeof a;
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  bind(ls, (struct sockaddr*)&a, sizeof a);
  getsockname(ls, (struct sockaddr*)&a, &n);
  listen(ls, 5);
  *c = socket(AF_INET, SOCK_STREAM, 0);
  connect(*c, (struct sockaddr*)&a, sizeof a);
  *s = accept(ls, 0, 0);
  *l = ls;
}

static void sel(const char* what, int fd, int nfds)
{
  fd_set rs;
  struct timeval tv = {0, 1000};

  FD_ZERO(&rs);
  FD_SET(fd, &rs);

  int r = select(nfds, &rs, 0, 0, &tv);

  printf("select %s: %d errno %d\n", what, r, r < 0 ? errno : 0);
}

int main(void)
{
  int c, s, l, v = 5, r;
  socklen_t vl = sizeof v;

  pair(&c, &s, &l);
  puts("-- peer closed");
  close(s);
  eof(c);
  pr("RD", c, SHUT_RD);
  pr("WR", c, SHUT_WR);
  pr("RD again", c, SHUT_RD);
  pr("RDWR", c, SHUT_RDWR);
  close(c);
  close(l);

  pair(&c, &s, &l);
  puts("-- peer open");
  pr("WR", c, SHUT_WR);
  pr("WR again", c, SHUT_WR);
  pr("RD", c, SHUT_RD);
  pr("RD again", c, SHUT_RD);
  pr("RDWR", c, SHUT_RDWR);
  eof(s); // the end of the stream reaches the peer later on Darwin
  pr("peer RDWR", s, SHUT_RDWR);
  close(c);
  close(s);
  close(l);

  pair(&c, &s, &l);
  puts("-- peer closed, RDWR first");
  close(s);
  eof(c);
  pr("RDWR", c, SHUT_RDWR);
  pr("RDWR again", c, SHUT_RDWR);
  close(c);
  close(l);

  pair(&c, &s, &l);
  puts("-- own RDWR");
  pr("RDWR", c, SHUT_RDWR);
  pr("RDWR again", c, SHUT_RDWR);
  eof(s);
  pr("peer WR", s, SHUT_WR);
  close(c);
  close(s);
  close(l);

  c = socket(AF_INET, SOCK_STREAM, 0);
  puts("-- unconnected");
  pr("RDWR", c, SHUT_RDWR);
  r = getsockopt(c, SOL_SOCKET, SO_ACCEPTCONN, &v, &vl);
  printf("SO_ACCEPTCONN: %d errno %d\n", r, r < 0 ? errno : 0);
  close(c);

  puts("-- accept");
  {
    struct sockaddr_in a;
    socklen_t n = sizeof a;
    int ls = socket(AF_INET, SOCK_STREAM, 0), cs, as;

    memset(&a, 0, sizeof a);
    a.sin_len = sizeof a;
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bind(ls, (struct sockaddr*)&a, sizeof a);
    getsockname(ls, (struct sockaddr*)&a, &n);
    listen(ls, 5);
    cs = socket(AF_INET, SOCK_STREAM, 0);
    connect(cs, (struct sockaddr*)&a, sizeof a);
    as = accept(ls, 0, 0);
    printf("blocking listener, accepted O_NONBLOCK: %d\n", !!(fcntl(as, F_GETFL) & O_NONBLOCK));
    close(as);
    usleep(20000);
    fcntl(ls, F_SETFL, fcntl(ls, F_GETFL) | O_NONBLOCK);
    close(cs);
    cs = socket(AF_INET, SOCK_STREAM, 0);
    connect(cs, (struct sockaddr*)&a, sizeof a);
    as = accept(ls, 0, 0);
    printf("nonblocking listener, accepted O_NONBLOCK: %d\n", !!(fcntl(as, F_GETFL) & O_NONBLOCK));
    close(as);
    close(cs);
    close(ls);
  }

  puts("-- select");
  {
    int p[2], fd;

    pipe(p);

    // The descriptor table has 25 entries, then 50, 100, 200 and so on: select fails for a closed descriptor in the
    // table and ignores one beyond it.
    sel("closed fd 24", 24, 25);
    sel("closed fd 25", 25, 26);
    sel("closed fd 100", 100, 101);
    sel("closed fd 1023", 1023, 1024);
    sel("nfds 1025", p[0], 1025);
    sel("nfds 2000", p[0], 2000);

    for (fd = 0; fd < 60; fd++)
      dup(p[0]);

    sel("closed fd 80 with 65 open", 80, 81);
    sel("closed fd 200 with 65 open", 200, 201);
  }

  puts("-- dup2");
  {
    int p[2], on = 1, value = 0;
    socklen_t size = sizeof value;

    socketpair(AF_UNIX, SOCK_STREAM, 0, p);
    setsockopt(p[0], SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
    pr("WR", p[0], SHUT_WR);
    dup2(p[0], 100);
    getsockopt(100, SOL_SOCKET, SO_NOSIGPIPE, &value, &size);
    printf("SO_NOSIGPIPE of the copy: %d\n", !!value);
    pr("WR again on the copy", 100, SHUT_WR);
  }

  return 0;
}
//--- sock-darwin.expected
-- peer closed
RD: -1 errno 57
WR: 0 errno 0
RD again: -1 errno 57
RDWR: -1 errno 57
-- peer open
WR: 0 errno 0
WR again: -1 errno 57
RD: 0 errno 0
RD again: -1 errno 57
RDWR: -1 errno 57
peer RDWR: -1 errno 57
-- peer closed, RDWR first
RDWR: -1 errno 57
RDWR again: -1 errno 57
-- own RDWR
RDWR: 0 errno 0
RDWR again: -1 errno 57
peer WR: 0 errno 0
-- unconnected
RDWR: -1 errno 57
SO_ACCEPTCONN: -1 errno 42
-- accept
blocking listener, accepted O_NONBLOCK: 0
nonblocking listener, accepted O_NONBLOCK: 1
-- select
select closed fd 24: -1 errno 9
select closed fd 25: 0 errno 0
select closed fd 100: 0 errno 0
select closed fd 1023: 0 errno 0
select nfds 1025: -1 errno 22
select nfds 2000: -1 errno 22
select closed fd 80 with 65 open: -1 errno 9
select closed fd 200 with 65 open: 0 errno 0
-- dup2
WR: 0 errno 0
SO_NOSIGPIPE of the copy: 1
WR again on the copy: -1 errno 57
