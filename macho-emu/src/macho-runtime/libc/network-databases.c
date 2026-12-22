/* Ethernet addresses (with /etc/ethers of the host), the lists of gethostent and getservent, which are empty, and
   if_indextoname. The parsing follows the BSD libc of Darwin, as measured on macOS 26: ether_aton takes six
   hexadecimal numbers separated by ':' and keeps the low byte of each, after leading blanks and before anything else;
   ether_line returns 0 or 7 minus the number of fields it read. */
#include <errno.h>
#include <fcntl.h>
#include <net/ethernet.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct ether_addr* ether_aton(const char* s) {
  static struct ether_addr e;
  unsigned o[6];

  if (sscanf(s, "%x:%x:%x:%x:%x:%x", &o[0], &o[1], &o[2], &o[3], &o[4], &o[5]) != 6)
    return NULL;
  for (int i = 0; i < 6; i++)
    e.octet[i] = (unsigned char)o[i];
  return &e;
}

char* ether_ntoa(const struct ether_addr* e) {
  static char buf[18];

  snprintf(buf, sizeof buf, "%x:%x:%x:%x:%x:%x", e->octet[0], e->octet[1], e->octet[2], e->octet[3], e->octet[4],
           e->octet[5]);
  return buf;
}

int ether_line(const char* line, struct ether_addr* e, char* host) {
  unsigned o[6];
  int n = sscanf(line, "%x:%x:%x:%x:%x:%x %s", &o[0], &o[1], &o[2], &o[3], &o[4], &o[5], host);

  if (n != 7)
    return 7 - n;
  for (int i = 0; i < 6; i++)
    e->octet[i] = (unsigned char)o[i];
  return 0;
}

/* Calls found(e, host) for each entry of /etc/ethers until it returns nonzero; 0 if one did, else -1. */
static int ethers(int (*found)(const struct ether_addr*, const char*, void*), void* arg) {
  FILE* f = fopen("/etc/ethers", "r");
  char line[512], host[256];
  struct ether_addr e;
  int r = -1;

  if (!f)
    return -1;
  while (r && fgets(line, sizeof line, f))
    if (line[0] != '#' && !ether_line(line, &e, host) && found(&e, host, arg))
      r = 0;
  fclose(f);
  return r;
}

struct lookup {
  const char* name;
  struct ether_addr* e;
  char* host;
};

static int by_name(const struct ether_addr* e, const char* host, void* arg) {
  struct lookup* l = arg;

  if (strcmp(host, l->name))
    return 0;
  *l->e = *e;
  return 1;
}

static int by_addr(const struct ether_addr* e, const char* host, void* arg) {
  struct lookup* l = arg;

  if (memcmp(e, l->e, sizeof *e))
    return 0;
  strcpy(l->host, host);
  return 1;
}

int ether_hostton(const char* name, struct ether_addr* e) {
  struct lookup l = {name, e, NULL};

  return ethers(by_name, &l);
}

int ether_ntohost(char* host, const struct ether_addr* e) {
  struct lookup l = {NULL, (struct ether_addr*)e, host};

  return ethers(by_addr, &l);
}

/* gethostbyname and the others ask the host; a list of all hosts is not offered. */
void sethostent(int stayopen) {
  (void)stayopen;
}

void endhostent(void) {
}

struct hostent* gethostent(void) {
  return NULL;
}

/* There is no list of services either. */
void setservent(int stayopen) {
  (void)stayopen;
}

void endservent(void) {
}

struct servent* getservent(void) {
  return NULL;
}

/* No interfaces, as if_nametoindex and getifaddrs report. */
char* if_indextoname(unsigned index, char* name) {
  (void)index;
  (void)name;
  errno = ENXIO;
  return NULL;
}
