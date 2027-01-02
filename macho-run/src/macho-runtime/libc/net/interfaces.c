/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The network interfaces of the host: getifaddrs, and the if_* functions from the same list. The loader gives the
   addresses in Darwin's layouts (src/loader/syscalls/network/interfaces.cpp). */
#include <errno.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <mrunnet.h>

/* Keep in sync with Record in network/interfaces.cpp. */
struct record {
  char name[16];
  uint32_t flags, index;
  uint8_t addr[40], mask[28], dst[28], data[96];
  uint32_t has_data, unused;
};

/* The result of getifaddrs is one block: the entries, then the records, which they point into. */
static struct record* read_records(size_t* count, size_t reserve, void** block) {
  uint64_t a[8] = {0};
  long need = mrun_net_call(NET_INTERFACES, a), got;

  for (;;) {
    if (need < 0) {
      errno = (int)-need;
      return 0;
    }

    size_t n = (size_t)need / sizeof(struct record);
    char* m = malloc(n * reserve + (size_t)need + 1);

    if (!m) {
      errno = ENOMEM;
      return 0;
    }

    a[0] = NETARG(m + n * reserve);
    a[1] = (uint64_t)need;
    got = mrun_net_call(NET_INTERFACES, a);

    if (got >= 0 && got <= need) {
      *count = (size_t)got / sizeof(struct record);
      *block = m;
      return (struct record*)(m + n * reserve);
    }

    free(m); /* the list has grown in between */
    need = got;
  }
}

static struct sockaddr* address(uint8_t* sa) {
  return sa[0] ? (struct sockaddr*)sa : 0;
}

int getifaddrs(struct ifaddrs** list) {
  size_t n;
  void* block;
  struct record* r = read_records(&n, sizeof(struct ifaddrs), &block);
  struct ifaddrs* e = block;

  if (!r)
    return -1;

  for (size_t i = 0; i < n; i++) {
    e[i].ifa_next = i + 1 < n ? &e[i + 1] : 0;
    e[i].ifa_name = r[i].name;
    e[i].ifa_flags = r[i].flags;
    e[i].ifa_addr = address(r[i].addr);
    e[i].ifa_netmask = address(r[i].mask);
    e[i].ifa_dstaddr = address(r[i].dst);
    e[i].ifa_data = r[i].has_data ? r[i].data : 0;
  }

  if (!n) {
    free(block);
    e = 0;
  }

  *list = e;
  return 0;
}

void freeifaddrs(struct ifaddrs* list) {
  free(list);
}

unsigned if_nametoindex(const char* name) {
  size_t n;
  void* block;
  struct record* r = read_records(&n, 0, &block);
  unsigned index = 0;

  if (!r)
    return 0;

  for (size_t i = 0; i < n && !index; i++)
    if (!strcmp(r[i].name, name))
      index = r[i].index;

  free(block);

  if (!index)
    errno = ENXIO;

  return index;
}

char* if_indextoname(unsigned index, char* name) {
  size_t n;
  void* block;
  struct record* r = read_records(&n, 0, &block);
  char* found = 0;

  if (!r)
    return 0;

  for (size_t i = 0; i < n && !found; i++)
    if (r[i].index == index)
      found = strcpy(name, r[i].name);

  free(block);

  if (!found)
    errno = ENXIO;

  return found;
}

/* One block: the entries, a zero entry, then the names. */
struct if_nameindex* if_nameindex(void) {
  size_t n, count = 0;
  void* block;
  struct record* r = read_records(&n, 0, &block);

  if (!r)
    return 0;

  struct if_nameindex* out = malloc((n + 1) * sizeof *out + n * sizeof r->name);
  char* names = (char*)(out + n + 1);

  if (!out) {
    free(block);
    errno = ENOMEM;
    return 0;
  }

  for (size_t i = 0; i < n; i++) {
    if (i && r[i].index == r[i - 1].index)
      continue;

    out[count].if_index = r[i].index;
    out[count].if_name = strcpy(names + count * sizeof r->name, r[i].name);
    count++;
  }

  out[count].if_index = 0;
  out[count].if_name = 0;
  free(block);
  return out;
}

void if_freenameindex(struct if_nameindex* list) {
  free(list);
}
