/* Sockets and descriptor readiness. The descriptors are host descriptors; the loader converts the structures and
   constants (src/loader/syscalls/net.cpp). A result of -errno becomes errno and -1. */
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/uio.h>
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
int poll(struct pollfd* fds, nfds_t nfds, int timeout) {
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

    uint64_t a[8] = {NETARG(fds), nfds, (uint64_t)(int64_t)left};
    long r = emu_net(NET_POLL, a);

    if (r != -EMU_NET_RETRY) {
      return (int)finish(r);
    }
  }
}

int select(int nfds, fd_set* rd, fd_set* wr, fd_set* ex, struct timeval* tv) {
  struct pollfd p[FD_SETSIZE];
  int n = 0, i, timeout = -1;

  if (nfds < 0 || nfds > FD_SETSIZE) {
    errno = EINVAL;
    return -1;
  }

  for (i = 0; i < nfds; i++) {
    short ev = 0;

    if (rd && FD_ISSET(i, rd))
      ev |= POLLIN;
    if (wr && FD_ISSET(i, wr))
      ev |= POLLOUT;
    if (ex && FD_ISSET(i, ex))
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
     the wait repeated. */
  long table = -1;
  int r, again;

  do {
    r = poll(p, (nfds_t)n, timeout);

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
  } while (again);

  if (rd)
    FD_ZERO(rd);
  if (wr)
    FD_ZERO(wr);
  if (ex)
    FD_ZERO(ex);

  int count = 0;

  for (i = 0; i < n; i++) {
    if (p[i].fd < 0)
      continue;

    if (p[i].revents & POLLNVAL) {
      errno = EBADF;
      return -1;
    }

    if (rd && (p[i].revents & (POLLIN | POLLHUP | POLLERR))) {
      if (p[i].events & POLLIN) {
        FD_SET(p[i].fd, rd);
        count++;
      }
    }

    if (wr && (p[i].revents & (POLLOUT | POLLERR)) && (p[i].events & POLLOUT)) {
      FD_SET(p[i].fd, wr);
      count++;
    }

    if (ex && (p[i].revents & POLLPRI) && (p[i].events & POLLPRI)) {
      FD_SET(p[i].fd, ex);
      count++;
    }
  }

  return count;
}

/* The mask is set around select, not atomically with it. */
int pselect(int n, fd_set* r, fd_set* w, fd_set* e, const struct timespec* ts, const sigset_t* mask) {
  struct timeval tv, *tvp = NULL;
  sigset_t old;
  int rc, saved;

  if (ts) {
    tv.tv_sec = ts->tv_sec;
    tv.tv_usec = (int)(ts->tv_nsec / 1000);
    tvp = &tv;
  }
  if (mask)
    sigprocmask(SIG_SETMASK, mask, &old);
  rc = select(n, r, w, e, tvp);
  saved = errno;
  if (mask)
    sigprocmask(SIG_SETMASK, &old, NULL);
  errno = saved;
  return rc;
}
