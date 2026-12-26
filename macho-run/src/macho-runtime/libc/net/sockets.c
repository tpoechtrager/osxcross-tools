/* Sockets and descriptor readiness. The descriptors are host descriptors; the loader converts the structures and
   constants (src/loader/syscalls/net.cpp). A result of -errno becomes errno and -1. */
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <unistd.h>
#include <emunet.h>

extern int emu_clock_ns(int id, uint64_t* ns);

static long finish(long r) {
  if (r < 0) {
    errno = (int)-r;
    return -1;
  }

  return r;
}

int socket(int domain, int type, int protocol) {
  uint64_t a[8] = {(uint64_t)domain, (uint64_t)type, (uint64_t)protocol};

  return (int)finish(emu_net_call(NET_SOCKET, a));
}

int socketpair(int domain, int type, int protocol, int sv[2]) {
  uint64_t a[8] = {(uint64_t)domain, (uint64_t)type, (uint64_t)protocol, NETARG(sv)};

  return (int)finish(emu_net_call(NET_SOCKETPAIR, a));
}

int bind(int fd, const struct sockaddr* addr, socklen_t len) {
  uint64_t a[8] = {(uint64_t)fd, NETARG(addr), len};

  return (int)finish(emu_net_call(NET_BIND, a));
}

int listen(int fd, int backlog) {
  uint64_t a[8] = {(uint64_t)fd, (uint64_t)backlog};

  return (int)finish(emu_net_call(NET_LISTEN, a));
}

int accept(int fd, struct sockaddr* addr, socklen_t* len) {
  uint64_t a[8] = {(uint64_t)fd, NETARG(addr), NETARG(len)};

  return (int)finish(emu_net_call(NET_ACCEPT, a));
}

int connect(int fd, const struct sockaddr* addr, socklen_t len) {
  uint64_t a[8] = {(uint64_t)fd, NETARG(addr), len};

  return (int)finish(emu_net_call(NET_CONNECT, a));
}

#ifdef CONNECT_DATA_IDEMPOTENT /* not in the headers that the armv6 runtime is built with */
/* Darwin's connect with endpoints (curl's TCP Fast Open). The data of iov is sent once the socket is connected;
   on a non-blocking socket the call fails with EINPROGRESS and *len stays 0, so none of it counts as sent. The
   source interface of the endpoints is not applied. */
int connectx(int fd, const sa_endpoints_t* ep, sae_associd_t associd, unsigned flags, const struct iovec* iov,
             unsigned count, size_t* len, sae_connid_t* connid) {
  (void)associd;
  (void)flags;
  if (len)
    *len = 0;
  if (!ep || !ep->sae_dstaddr) {
    errno = EINVAL;
    return -1;
  }
  if (ep->sae_srcaddr && bind(fd, ep->sae_srcaddr, ep->sae_srcaddrlen) != 0)
    return -1;
  if (connect(fd, ep->sae_dstaddr, ep->sae_dstaddrlen) != 0)
    return -1;
  if (connid)
    *connid = 1;
  if (count) {
    ssize_t n = writev(fd, iov, (int)count);
    if (n < 0)
      return -1;
    if (len)
      *len = (size_t)n;
  }
  return 0;
}
#endif

ssize_t sendto(int fd, const void* buf, size_t len, int flags, const struct sockaddr* addr, socklen_t alen) {
  uint64_t a[8] = {(uint64_t)fd, NETARG(buf), len, (uint64_t)flags, NETARG(addr), alen};

  return finish(emu_net_call(NET_SENDTO, a));
}

ssize_t send(int fd, const void* buf, size_t len, int flags) {
  return sendto(fd, buf, len, flags, 0, 0);
}

ssize_t recvfrom(int fd, void* buf, size_t len, int flags, struct sockaddr* addr, socklen_t* alen) {
  uint64_t a[8] = {(uint64_t)fd, NETARG(buf), len, (uint64_t)flags, NETARG(addr), NETARG(alen)};

  return finish(emu_net_call(NET_RECVFROM, a));
}

ssize_t recv(int fd, void* buf, size_t len, int flags) {
  return recvfrom(fd, buf, len, flags, 0, 0);
}

ssize_t sendmsg(int fd, const struct msghdr* msg, int flags) {
  uint64_t a[8] = {(uint64_t)fd, NETARG(msg), (uint64_t)flags};

  return finish(emu_net_call(NET_SENDMSG, a));
}

ssize_t recvmsg(int fd, struct msghdr* msg, int flags) {
  uint64_t a[8] = {(uint64_t)fd, NETARG(msg), (uint64_t)flags};

  return finish(emu_net_call(NET_RECVMSG, a));
}

/* The private batch calls of macOS (libuv uses them for UDP): struct msghdr_x is a struct msghdr followed by the
   number of bytes of the message. They stop at the first message that fails and report that error only if no
   message was transferred. */
struct msghdr_x {
  struct msghdr hdr;
  size_t datalen;
};

ssize_t sendmsg_x(int fd, struct msghdr_x* m, u_int count, int flags) {
  u_int i;

  for (i = 0; i < count; i++) {
    ssize_t r = sendmsg(fd, &m[i].hdr, flags);

    if (r < 0)
      return i ? (ssize_t)i : -1;
    m[i].datalen = (size_t)r;
  }

  return (ssize_t)i;
}

ssize_t recvmsg_x(int fd, struct msghdr_x* m, u_int count, int flags) {
  u_int i;

  for (i = 0; i < count; i++) {
    /* Only the first message is waited for. */
    ssize_t r = recvmsg(fd, &m[i].hdr, i ? flags | MSG_DONTWAIT : flags);

    if (r < 0)
      return i ? (ssize_t)i : -1;
    m[i].datalen = (size_t)r;
  }

  return (ssize_t)i;
}

/* Send all of BUF, adding the sent bytes to *SENT. */
static int send_counted(int s, const char* buf, size_t len, off_t* sent) {
  while (len) {
    ssize_t r = send(s, buf, len, 0);

    if (r < 0)
      return -1;
    buf += r;
    len -= (size_t)r;
    *sent += r;
  }

  return 0;
}

static int send_iov(int s, const struct iovec* v, int n, off_t* sent) {
  for (int i = 0; i < n; i++)
    if (send_counted(s, v[i].iov_base, v[i].iov_len, sent))
      return -1;
  return 0;
}

/* sendfile of macOS: *LEN bytes of the file FD (0: up to its end) from OFFSET to the stream socket S, between the
   headers and trailers of HDTR. On return *LEN is the number of bytes sent, headers and trailers included, also after
   an error such as EAGAIN. */
int sendfile(int fd, int s, off_t offset, off_t* len, struct sf_hdtr* hdtr, int flags) {
  struct stat st;
  int type = 0;
  socklen_t tlen = sizeof(type);

  if (fstat(fd, &st))
    return -1;
  if (getsockopt(s, SOL_SOCKET, SO_TYPE, &type, &tlen))
    return -1;
  if (!S_ISREG(st.st_mode)) {
    errno = ENOTSUP;
    return -1;
  }
  if (type != SOCK_STREAM || offset < 0 || flags || !len) {
    errno = EINVAL;
    return -1;
  }

  struct sockaddr_storage peer;
  socklen_t plen = sizeof(peer);

  if (getpeername(s, (struct sockaddr*)&peer, &plen))
    return -1;

  off_t want = *len, done = 0, sent = 0;
  int result = 0;
  char buf[16384];

  if (hdtr && hdtr->headers)
    result = send_iov(s, hdtr->headers, hdtr->hdr_cnt, &sent);

  while (!result && (!want || done < want)) {
    size_t chunk = sizeof(buf);

    if (want && (off_t)chunk > want - done)
      chunk = (size_t)(want - done);

    ssize_t got = pread(fd, buf, chunk, offset + done);

    if (got <= 0) {
      result = got < 0 ? -1 : 0;
      break;
    }

    off_t before = sent;

    result = send_counted(s, buf, (size_t)got, &sent);
    done += sent - before;
  }

  if (!result && hdtr && hdtr->trailers)
    result = send_iov(s, hdtr->trailers, hdtr->trl_cnt, &sent);

  int e = errno;

  *len = sent;
  errno = e;
  return result;
}

int shutdown(int fd, int how) {
  uint64_t a[8] = {(uint64_t)fd, (uint64_t)how};

  return (int)finish(emu_net_call(NET_SHUTDOWN, a));
}

int getsockname(int fd, struct sockaddr* addr, socklen_t* len) {
  uint64_t a[8] = {(uint64_t)fd, NETARG(addr), NETARG(len)};

  return (int)finish(emu_net_call(NET_GETSOCKNAME, a));
}

int getpeername(int fd, struct sockaddr* addr, socklen_t* len) {
  uint64_t a[8] = {(uint64_t)fd, NETARG(addr), NETARG(len)};

  return (int)finish(emu_net_call(NET_GETPEERNAME, a));
}

int setsockopt(int fd, int level, int name, const void* value, socklen_t len) {
  uint64_t a[8] = {(uint64_t)fd, (uint64_t)level, (uint64_t)name, NETARG(value), len};

  return (int)finish(emu_net_call(NET_SETSOCKOPT, a));
}

int getsockopt(int fd, int level, int name, void* value, socklen_t* len) {
  uint64_t a[8] = {(uint64_t)fd, (uint64_t)level, (uint64_t)name, NETARG(value), NETARG(len)};

  return (int)finish(emu_net_call(NET_GETSOCKOPT, a));
}

/* The loader waits for the descriptors in slices of a millisecond while other threads run (-EMU_NET_RETRY), so the
   time that is left is computed here, from the monotonic clock. */
static int masked_poll(struct pollfd* fds, nfds_t nfds, int timeout, const sigset_t* mask, int selecting) {
  uint64_t start = 0, now = 0;

  if (timeout > 0) {
    emu_clock_ns(1, &start);
  }

  for (;;) {
    int left = timeout;

    if (timeout > 0) {
      emu_clock_ns(1, &now);

      uint64_t used = (now - start) / 1000000;

      left = used >= (uint64_t)timeout ? 0 : (int)((uint64_t)timeout - used);
    }

    uint64_t a[8] = {NETARG(fds), nfds, (uint64_t)(int64_t)left, mask != NULL, mask ? *mask : 0, selecting};
    long r = emu_net(NET_POLL, a);

    if (r != -EMU_NET_RETRY) {
      return (int)finish(r);
    }
  }
}

int poll(struct pollfd* fds, nfds_t nfds, int timeout) {
  return masked_poll(fds, nfds, timeout, NULL, 0);
}

/* The bit of FD in a descriptor set. The sets of select$DARWIN_EXTSN can be longer than fd_set, so FD_SET and
   FD_ISSET, which stop at FD_SETSIZE, are not used. */
static int fd_bit(const fd_set* set, int fd) {
  return (int)(((uint32_t)set->fds_bits[fd / 32] >> (fd % 32)) & 1);
}

static void fd_bit_set(fd_set* set, int fd) {
  set->fds_bits[fd / 32] |= (__int32_t)(1u << (fd % 32));
}

/* The sets that the events of poll put the descriptor into: 1 read, 2 write, 4 exception. */
static int select_bits(const struct pollfd* p) {
  int bits = 0;

  if ((p->events & POLLIN) && (p->revents & (POLLIN | POLLHUP | POLLERR)))
    bits |= 1;
  if ((p->events & POLLOUT) && (p->revents & (POLLOUT | POLLERR)))
    bits |= 2;
  if ((p->events & POLLPRI) && (p->revents & POLLPRI))
    bits |= 4;
  return bits;
}

static int do_select(int nfds, fd_set* rd, fd_set* wr, fd_set* ex, struct timeval* tv, struct pollfd* p,
                     const sigset_t* mask) {
  int n = 0, i, timeout = -1;

  for (i = 0; i < nfds; i++) {
    short ev = 0;

    if (rd && fd_bit(rd, i))
      ev |= POLLIN;
    if (wr && fd_bit(wr, i))
      ev |= POLLOUT;
    if (ex && fd_bit(ex, i))
      ev |= POLLPRI;

    if (ev) {
      p[n].fd = i;
      p[n].events = ev;
      p[n].revents = 0;
      n++;
    }
  }

  if (tv) {
    if (tv->tv_sec < 0 || tv->tv_usec < 0 || tv->tv_usec >= 1000000) {
      errno = EINVAL;
      return -1;
    }

    /* Round up: a timeout of 1 microsecond must not become a poll without waiting. */
    timeout = tv->tv_sec > 2000000 ? 2000000000 : (int)(tv->tv_sec * 1000 + (tv->tv_usec + 999) / 1000);
  }

  /* Darwin ignores a descriptor that is not open and lies beyond the descriptor table (25 entries, then 50, 100, ...).
     Below the end of the table it fails with EBADF. poll returns at once for such a descriptor, so it is dropped and
     the wait repeated. poll also reports a hang-up or an error that no set asks for, as for a descriptor in the
     exception set only: Darwin waits on, so it is dropped too. */
  long table = -1;
  int r, again;
  uint64_t start = 0, now = 0;
  int left = timeout;

  if (timeout > 0)
    emu_clock_ns(1, &start);

  do {
    if (timeout > 0) {
      emu_clock_ns(1, &now);

      uint64_t used = (now - start) / 1000000;

      left = used >= (uint64_t)timeout ? 0 : (int)((uint64_t)timeout - used);
    }

    r = masked_poll(p, (nfds_t)n, left, mask, 1);

    if (r < 0)
      return -1;

    again = 0;

    for (i = 0; i < n; i++) {
      if (p[i].fd >= 0 && (p[i].revents & POLLNVAL)) {
        if (table < 0) {
          uint64_t a[8] = {0};

          table = emu_net(NET_FDTABLESIZE, a);
        }

        if (p[i].fd >= table) {
          p[i].fd = -1;
          again = 1;
        }
      }
    }

    if (!again && r > 0) {
      int counts = 0;

      for (i = 0; i < n; i++) {
        counts |= p[i].fd >= 0 && ((p[i].revents & POLLNVAL) || select_bits(&p[i]));
      }

      for (i = 0; !counts && i < n; i++) {
        if (p[i].fd >= 0 && p[i].revents) {
          p[i].fd = -1;
          again = 1;
        }
      }
    }
  } while (again);

  size_t bytes = (size_t)(nfds + 31) / 32 * 4;

  if (rd)
    memset(rd, 0, bytes);
  if (wr)
    memset(wr, 0, bytes);
  if (ex)
    memset(ex, 0, bytes);

  int count = 0;

  for (i = 0; i < n; i++) {
    if (p[i].fd < 0)
      continue;

    if (p[i].revents & POLLNVAL) {
      errno = EBADF;
      return -1;
    }

    int bits = select_bits(&p[i]);

    if (bits & 1) {
      fd_bit_set(rd, p[i].fd);
      count++;
    }

    if (bits & 2) {
      fd_bit_set(wr, p[i].fd);
      count++;
    }

    if (bits & 4) {
      fd_bit_set(ex, p[i].fd);
      count++;
    }
  }

  return count;
}

int select(int nfds, fd_set* rd, fd_set* wr, fd_set* ex, struct timeval* tv) {
  struct pollfd p[FD_SETSIZE];

  if (nfds < 0 || nfds > FD_SETSIZE) {
    errno = EINVAL;
    return -1;
  }

  return do_select(nfds, rd, wr, ex, tv, p, NULL);
}

/* select without the limit of FD_SETSIZE descriptors (_DARWIN_UNLIMITED_SELECT). */
int select_extsn(int nfds, fd_set* rd, fd_set* wr, fd_set* ex, struct timeval* tv) __asm("_select$DARWIN_EXTSN");
int select_extsn(int nfds, fd_set* rd, fd_set* wr, fd_set* ex, struct timeval* tv) {
  if (nfds < 0) {
    errno = EINVAL;
    return -1;
  }

  struct pollfd* p = malloc((size_t)(nfds ? nfds : 1) * sizeof(*p));

  if (!p) {
    errno = ENOMEM;
    return -1;
  }

  int r = do_select(nfds, rd, wr, ex, tv, p, NULL);
  int e = errno;

  free(p);
  errno = e;
  return r;
}

/* The loader sets the mask for the wait itself, so that a signal that is pending when the call starts ends it. */
int pselect(int n, fd_set* r, fd_set* w, fd_set* e, const struct timespec* ts, const sigset_t* mask) {
  struct pollfd p[FD_SETSIZE];
  struct timeval tv, *tvp = NULL;

  if (n < 0 || n > FD_SETSIZE) {
    errno = EINVAL;
    return -1;
  }

  if (ts) {
    tv.tv_sec = ts->tv_sec;
    tv.tv_usec = (int)(ts->tv_nsec / 1000);
    tvp = &tv;
  }

  return do_select(n, r, w, e, tvp, p, mask);
}
