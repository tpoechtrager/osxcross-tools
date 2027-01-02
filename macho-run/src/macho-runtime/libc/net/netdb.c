/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Name resolution and address text. getaddrinfo and getnameinfo run in the host (the loader, network/name-lookup.cpp)
   and return a flat list that this file turns into the structures of Darwin. */
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <mrunnet.h>

#define RESULT_BUFFER 16384

static uint32_t rd32(const unsigned char* p) {
  uint32_t v;

  memcpy(&v, p, 4);
  return v;
}

int getaddrinfo(const char* host, const char* service, const struct addrinfo* hints, struct addrinfo** res) {
  uint32_t h[4];
  unsigned char* buf;
  struct addrinfo *head = 0, **tail = &head;
  uint32_t count, i;
  const unsigned char* p;
  uint64_t a[8];
  long r;

  *res = 0;

  if (!host && !service)
    return EAI_NONAME;

  if (hints) {
    h[0] = (uint32_t)hints->ai_flags;
    h[1] = (uint32_t)hints->ai_family;
    h[2] = (uint32_t)hints->ai_socktype;
    h[3] = (uint32_t)hints->ai_protocol;
  }

  buf = malloc(RESULT_BUFFER);

  if (!buf)
    return EAI_MEMORY;

  a[0] = NETARG(host);
  a[1] = NETARG(service);
  a[2] = hints ? NETARG(h) : 0;
  a[3] = NETARG(buf);
  a[4] = RESULT_BUFFER;
  a[5] = a[6] = a[7] = 0;
  r = mrun_net_call(NET_GETADDRINFO, a);

  if (r != 0) {
    free(buf);
    return r < 0 ? EAI_FAIL : (int)r;
  }

  count = rd32(buf);
  p = buf + 4;

  for (i = 0; i < count; i++) {
    uint32_t family = rd32(p), socktype = rd32(p + 4), protocol = rd32(p + 8), alen = rd32(p + 12), nlen = rd32(p + 16);
    uint32_t apad = (alen + 3) & ~3u, npad = (nlen + 3) & ~3u;
    struct addrinfo* ai = calloc(1, sizeof(struct addrinfo) + alen + nlen);

    if (!ai) {
      freeaddrinfo(head);
      free(buf);
      return EAI_MEMORY;
    }

    ai->ai_family = (int)family;
    ai->ai_socktype = (int)socktype;
    ai->ai_protocol = (int)protocol;
    ai->ai_addrlen = alen;
    ai->ai_addr = (struct sockaddr*)(ai + 1);
    memcpy(ai->ai_addr, p + 20, alen);

    if (nlen) {
      ai->ai_canonname = (char*)(ai + 1) + alen;
      memcpy(ai->ai_canonname, p + 20 + apad, nlen);
    }

    *tail = ai;
    tail = &ai->ai_next;
    p += 20 + apad + npad;
  }

  free(buf);
  *res = head;
  return 0;
}

void freeaddrinfo(struct addrinfo* ai) {
  while (ai) {
    struct addrinfo* next = ai->ai_next;

    free(ai);
    ai = next;
  }
}

const char* gai_strerror(int code) {
  switch (code) {
    case EAI_ADDRFAMILY:
      return "Address family for nodename not supported";
    case EAI_AGAIN:
      return "Temporary failure in name resolution";
    case EAI_BADFLAGS:
      return "Invalid value for ai_flags";
    case EAI_FAIL:
      return "Non-recoverable failure in name resolution";
    case EAI_FAMILY:
      return "ai_family not supported";
    case EAI_MEMORY:
      return "Memory allocation failure";
    case EAI_NODATA:
      return "No address associated with nodename";
    case EAI_NONAME:
      return "nodename nor servname provided, or not known";
    case EAI_SERVICE:
      return "servname not supported for ai_socktype";
    case EAI_SOCKTYPE:
      return "ai_socktype not supported";
    case EAI_SYSTEM:
      return "System error";
    case EAI_BADHINTS:
      return "Bad hints";
    case EAI_PROTOCOL:
      return "ai_protocol not supported";
    case EAI_OVERFLOW:
      return "argument buffer overflow";
  }

  return "Unknown error";
}

int getnameinfo(const struct sockaddr* sa, socklen_t salen, char* host, socklen_t hostlen, char* serv,
                socklen_t servlen, int flags) {
  uint64_t a[8] = {NETARG(sa), salen, NETARG(host), host ? hostlen : 0, NETARG(serv), serv ? servlen : 0,
                   (uint64_t)flags};
  long r = mrun_net_call(NET_GETNAMEINFO, a);

  if (r < 0)
    return r == -EFAULT ? EAI_SYSTEM : EAI_FAIL;

  return (int)r;
}

const struct in6_addr in6addr_any = IN6ADDR_ANY_INIT;
const struct in6_addr in6addr_loopback = IN6ADDR_LOOPBACK_INIT;

/* ---- gethostbyname and friends: one static result, as in the original ---- */

/* The SDK headers declare the variable; __h_errno is what glibc-style code and older binaries call. */
int h_errno;

int* __h_errno(void) {
  return &h_errno;
}

const char* hstrerror(int error) {
  static const char* const text[] = {"Resolver Error 0 (no error)", "Unknown host", "Host name lookup failure",
                                     "Unknown server error", "No address associated with name"};

  if (error < 0)
    return "Resolver internal error";
  return error < (int)(sizeof text / sizeof *text) ? text[error] : "Unknown resolver error";
}

static struct hostent he;
static char* he_aliases[1];
static char* he_addrs[2];
static char he_name[NI_MAXHOST];
static unsigned char he_addr[16];

static struct hostent* he_fail(int error) {
  h_errno = error;
  return 0;
}

struct hostent* gethostbyname2(const char* name, int af) {
  struct addrinfo hints, *res;
  int rc;

  if (af != AF_INET && af != AF_INET6) {
    errno = EAFNOSUPPORT;
    return he_fail(NO_RECOVERY);
  }

  memset(&hints, 0, sizeof hints);
  hints.ai_family = af;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_flags = AI_CANONNAME;
  rc = getaddrinfo(name, 0, &hints, &res);

  if (rc != 0)
    return he_fail(rc == EAI_AGAIN ? TRY_AGAIN : rc == EAI_NODATA ? NO_DATA : rc == EAI_NONAME ? HOST_NOT_FOUND : NO_RECOVERY);

  strlcpy(he_name, res->ai_canonname ? res->ai_canonname : name, sizeof he_name);

  if (af == AF_INET) {
    memcpy(he_addr, &((struct sockaddr_in*)res->ai_addr)->sin_addr, 4);
    he.h_length = 4;
  } else {
    memcpy(he_addr, &((struct sockaddr_in6*)res->ai_addr)->sin6_addr, 16);
    he.h_length = 16;
  }

  freeaddrinfo(res);
  he.h_name = he_name;
  he.h_aliases = he_aliases;
  he.h_addrtype = af;
  he_addrs[0] = (char*)he_addr;
  he_addrs[1] = 0;
  he.h_addr_list = he_addrs;
  return &he;
}

struct hostent* gethostbyname(const char* name) {
  return gethostbyname2(name, AF_INET);
}

struct hostent* gethostbyaddr(const void* addr, socklen_t len, int type) {
  struct sockaddr_in6 sa6;
  struct sockaddr_in sa4;
  const struct sockaddr* sa;
  socklen_t salen;

  if (type == AF_INET && len == 4) {
    memset(&sa4, 0, sizeof sa4);
    sa4.sin_len = sizeof sa4;
    sa4.sin_family = AF_INET;
    memcpy(&sa4.sin_addr, addr, 4);
    sa = (struct sockaddr*)&sa4;
    salen = sizeof sa4;
  } else if (type == AF_INET6 && len == 16) {
    memset(&sa6, 0, sizeof sa6);
    sa6.sin6_len = sizeof sa6;
    sa6.sin6_family = AF_INET6;
    memcpy(&sa6.sin6_addr, addr, 16);
    sa = (struct sockaddr*)&sa6;
    salen = sizeof sa6;
  } else {
    return he_fail(NO_RECOVERY);
  }

  if (getnameinfo(sa, salen, he_name, sizeof he_name, 0, 0, NI_NAMEREQD) != 0)
    return he_fail(HOST_NOT_FOUND);

  memcpy(he_addr, addr, len);
  he.h_name = he_name;
  he.h_aliases = he_aliases;
  he.h_addrtype = type;
  he.h_length = (int)len;
  he_addrs[0] = (char*)he_addr;
  he_addrs[1] = 0;
  he.h_addr_list = he_addrs;
  return &he;
}

/* ---- address text ---- */

static int pton4(const char* src, unsigned char* d) {
  int i;

  for (i = 0; i < 4; i++) {
    unsigned v = 0;
    int digits = 0;

    while (*src >= '0' && *src <= '9') {
      v = v * 10 + (unsigned)(*src++ - '0');

      if (++digits > 3 || v > 255)
        return 0;
    }

    if (!digits || (i < 3 && *src++ != '.'))
      return 0;

    d[i] = (unsigned char)v;
  }

  return *src ? 0 : 1;
}

static int hexval(int c) {
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;
  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;
  return -1;
}

static int pton6(const char* src, unsigned char* dst) {
  unsigned char tmp[16], *tp = tmp, *endp = tmp + 16, *colonp = 0;
  const char* curtok;
  int ch, xdigits = 0;
  unsigned val = 0;

  memset(tmp, 0, sizeof tmp);

  if (*src == ':' && *++src != ':')
    return 0;

  curtok = src;

  while ((ch = *src++) != 0) {
    int h = hexval(ch);

    if (h >= 0) {
      if (xdigits >= 4)
        return 0;

      val = val << 4 | (unsigned)h;
      xdigits++;
      continue;
    }

    if (ch == ':') {
      curtok = src;

      if (!xdigits) {
        if (colonp)
          return 0;

        colonp = tp;
        continue;
      }

      if (!*src || tp + 2 > endp)
        return 0;

      *tp++ = (unsigned char)(val >> 8);
      *tp++ = (unsigned char)val;
      xdigits = 0;
      val = 0;
      continue;
    }

    if (ch == '.' && tp + 4 <= endp && pton4(curtok, tp)) { /* an IPv4 address ends it */
      tp += 4;
      xdigits = 0;
      break;
    }

    return 0;
  }

  if (xdigits) {
    if (tp + 2 > endp)
      return 0;

    *tp++ = (unsigned char)(val >> 8);
    *tp++ = (unsigned char)val;
  }

  if (colonp) {
    size_t n = (size_t)(tp - colonp);

    if (tp == endp)
      return 0;

    memmove(endp - n, colonp, n);
    memset(colonp, 0, (size_t)(endp - n - colonp));
    tp = endp;
  }

  if (tp != endp)
    return 0;

  memcpy(dst, tmp, 16);
  return 1;
}

int inet_pton(int af, const char* src, void* dst) {
  if (af == AF_INET) {
    unsigned char tmp[4];

    if (!pton4(src, tmp))
      return 0;

    memcpy(dst, tmp, 4);
    return 1;
  }

  if (af == AF_INET6)
    return pton6(src, dst);

  errno = EAFNOSUPPORT;
  return -1;
}

static size_t ntop4(const unsigned char* s, char* tmp) {
  size_t n = 0;
  int i;

  for (i = 0; i < 4; i++) {
    if (s[i] >= 100)
      tmp[n++] = (char)('0' + s[i] / 100);
    if (s[i] >= 10)
      tmp[n++] = (char)('0' + s[i] / 10 % 10);
    tmp[n++] = (char)('0' + s[i] % 10);
    if (i < 3)
      tmp[n++] = '.';
  }

  tmp[n] = 0;
  return n;
}

/* RFC 5952: the longest run of zero groups (at least two) becomes "::", IPv4-mapped and compatible addresses end in
   dotted decimal. */
static size_t ntop6(const unsigned char* s, char* tmp) {
  unsigned w[8];
  int i, best = -1, bestLen = 0, cur = -1, curLen = 0;
  size_t n = 0;
  static const char digits[] = "0123456789abcdef";

  for (i = 0; i < 8; i++)
    w[i] = (unsigned)s[i * 2] << 8 | s[i * 2 + 1];

  for (i = 0; i < 8; i++) {
    if (w[i] == 0) {
      if (cur < 0) {
        cur = i;
        curLen = 0;
      }

      curLen++;

      if (curLen > bestLen) {
        best = cur;
        bestLen = curLen;
      }
    } else {
      cur = -1;
    }
  }

  if (bestLen < 2)
    best = -1;

  for (i = 0; i < 8; i++) {
    if (best >= 0 && i >= best && i < best + bestLen) {
      if (i == best)
        tmp[n++] = ':';

      continue;
    }

    if (i != 0)
      tmp[n++] = ':';

    if (i == 6 && best == 0 && (bestLen == 6 || (bestLen == 5 && w[5] == 0xffff))) {
      n += ntop4(s + 12, tmp + n);
      return n;
    }

    {
      int started = 0, shift;

      for (shift = 12; shift >= 0; shift -= 4) {
        unsigned nib = (w[i] >> shift) & 15;

        if (nib || started || shift == 0) {
          tmp[n++] = digits[nib];
          started = 1;
        }
      }
    }
  }

  if (best >= 0 && best + bestLen == 8)
    tmp[n++] = ':';

  tmp[n] = 0;
  return n;
}

const char* inet_ntop(int af, const void* src, char* dst, socklen_t size) {
  char tmp[48];
  size_t n;

  if (af == AF_INET) {
    n = ntop4(src, tmp);
  } else if (af == AF_INET6) {
    n = ntop6(src, tmp);
  } else {
    errno = EAFNOSUPPORT;
    return 0;
  }

  if (n + 1 > size) {
    errno = ENOSPC;
    return 0;
  }

  memcpy(dst, tmp, n + 1);
  return dst;
}

int inet_aton(const char* cp, struct in_addr* addr) {
  uint32_t parts[4], value;
  int n = 0;
  const char* p = cp;

  for (;;) {
    uint32_t v = 0;
    int base = 10, digits = 0;

    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
      base = 16;
      p += 2;
    } else if (p[0] == '0' && p[1]) {
      base = 8;
      p++;
    }

    while (hexval(*p) >= 0 && hexval(*p) < base) {
      uint64_t nv = (uint64_t)v * (unsigned)base + (unsigned)hexval(*p++);

      if (nv > 0xffffffffu)
        return 0;

      v = (uint32_t)nv;
      digits++;
    }

    if (!digits && !(base == 8))
      return 0;

    if (n >= 4)
      return 0;

    parts[n++] = v;

    if (*p == '.') {
      p++;
      continue;
    }

    break;
  }

  if (*p && *p != ' ' && *p != '\t' && *p != '\n')
    return 0;

  switch (n) {
    case 1:
      value = parts[0];
      break;
    case 2:
      if (parts[0] > 0xff || parts[1] > 0xffffff)
        return 0;
      value = parts[0] << 24 | parts[1];
      break;
    case 3:
      if (parts[0] > 0xff || parts[1] > 0xff || parts[2] > 0xffff)
        return 0;
      value = parts[0] << 24 | parts[1] << 16 | parts[2];
      break;
    default:
      if (parts[0] > 0xff || parts[1] > 0xff || parts[2] > 0xff || parts[3] > 0xff)
        return 0;
      value = parts[0] << 24 | parts[1] << 16 | parts[2] << 8 | parts[3];
      break;
  }

  if (addr) {
    unsigned char* b = (unsigned char*)&addr->s_addr;

    b[0] = (unsigned char)(value >> 24);
    b[1] = (unsigned char)(value >> 16);
    b[2] = (unsigned char)(value >> 8);
    b[3] = (unsigned char)value;
  }

  return 1;
}

in_addr_t inet_addr(const char* cp) {
  struct in_addr a;

  return inet_aton(cp, &a) ? a.s_addr : (in_addr_t)-1;
}

char* inet_ntoa(struct in_addr in) {
  static char text[16];

  ntop4((const unsigned char*)&in.s_addr, text);
  return text;
}

/* There are no netgroups on the host side, so nothing is in one. */
int innetgr(const char* group, const char* host, const char* user, const char* domain) {
  (void)group;
  (void)host;
  (void)user;
  (void)domain;
  return 0;
}
