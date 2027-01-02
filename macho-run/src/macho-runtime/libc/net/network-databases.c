/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Ethernet addresses (with /etc/ethers of the host), the services and protocols of /etc/services, /etc/protocols and
   /etc/networks of the host, the lists of gethostent and getservent, which are empty. The parsing follows the BSD libc of
   Darwin, as measured on macOS 26: ether_aton takes six
   hexadecimal numbers separated by ':' and keeps the low byte of each, after leading blanks and before anything else;
   ether_line returns 0 or 7 minus the number of fields it read. */
#include <arpa/inet.h>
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

/* A line of /etc/services or /etc/protocols: "name value alias... # comment". */
struct netdb_line {
  char text[512];
  char* name;
  char* value;
  char* aliases[16];
};

/* The next line of F with a name and a value; 0 at the end of the file. */
static int netdb_next(FILE* f, struct netdb_line* l) {
  while (fgets(l->text, sizeof l->text, f)) {
    char* save = NULL;

    l->text[strcspn(l->text, "#\n")] = 0;
    l->name = strtok_r(l->text, " \t", &save);
    l->value = l->name ? strtok_r(NULL, " \t", &save) : NULL;

    if (l->value) {
      int n = 0;

      while (n < 15 && (l->aliases[n] = strtok_r(NULL, " \t", &save)))
        n++;
      l->aliases[n] = NULL;
      return 1;
    }
  }

  return 0;
}

static int netdb_named(const struct netdb_line* l, const char* name) {
  if (!strcmp(l->name, name))
    return 1;
  for (int i = 0; l->aliases[i]; i++)
    if (!strcmp(l->aliases[i], name))
      return 1;
  return 0;
}

/* NAME, or with NAME 0 the port PORT (network byte order), for the protocol PROTO (0: any). */
static struct servent* find_service(const char* name, int port, const char* proto) {
  static struct netdb_line l;
  static struct servent e;
  FILE* f = fopen("/etc/services", "r");
  struct servent* found = NULL;

  if (!f)
    return NULL;

  while (!found && netdb_next(f, &l)) {
    char* slash = strchr(l.value, '/');

    if (!slash)
      continue;
    *slash = 0;

    int p = atoi(l.value);

    if ((proto && strcmp(slash + 1, proto)) || (name ? !netdb_named(&l, name) : htons((uint16_t)p) != port))
      continue;
    e.s_name = l.name;
    e.s_aliases = l.aliases;
    e.s_port = htons((uint16_t)p);
    e.s_proto = slash + 1;
    found = &e;
  }

  fclose(f);
  return found;
}

struct servent* getservbyname(const char* name, const char* proto) {
  return find_service(name, 0, proto);
}

struct servent* getservbyport(int port, const char* proto) {
  return find_service(NULL, port, proto);
}

/* NAME, or with NAME 0 the protocol NUMBER. */
static struct protoent* find_protocol(const char* name, int number) {
  static struct netdb_line l;
  static struct protoent e;
  FILE* f = fopen("/etc/protocols", "r");
  struct protoent* found = NULL;

  if (!f)
    return NULL;

  while (!found && netdb_next(f, &l)) {
    if (name ? !netdb_named(&l, name) : atoi(l.value) != number)
      continue;
    e.p_name = l.name;
    e.p_aliases = l.aliases;
    e.p_proto = atoi(l.value);
    found = &e;
  }

  fclose(f);
  return found;
}

/* The enumeration keeps its own FILE, so that a lookup by name does not move it. */
static FILE* protocols;

void setprotoent(int stayopen) {
  (void)stayopen;
  if (protocols)
    rewind(protocols);
  else
    protocols = fopen("/etc/protocols", "r");
}

void endprotoent(void) {
  if (protocols)
    fclose(protocols);
  protocols = NULL;
}

struct protoent* getprotoent(void) {
  static struct netdb_line l;
  static struct protoent e;

  if (!protocols)
    setprotoent(0);
  if (!protocols || !netdb_next(protocols, &l))
    return NULL;
  e.p_name = l.name;
  e.p_aliases = l.aliases;
  e.p_proto = atoi(l.value);
  return &e;
}

struct protoent* getprotobyname(const char* name) {
  return find_protocol(name, 0);
}

struct protoent* getprotobynumber(int number) {
  return find_protocol(NULL, number);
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

/* A network number such as "127" or "192.168.1": the parts are bytes, the last one the lowest. */
static uint32_t network_number(const char* s) {
  uint32_t net = 0;

  while (*s) {
    char* end;

    net = net << 8 | (strtoul(s, &end, 0) & 0xff);
    if (*end != '.')
      break;
    s = end + 1;
  }

  return net;
}

static struct netent* next_network(FILE* f, struct netdb_line* l, struct netent* e) {
  if (!netdb_next(f, l))
    return NULL;
  e->n_name = l->name;
  e->n_aliases = l->aliases;
  e->n_addrtype = AF_INET;
  e->n_net = network_number(l->value);
  return e;
}

static FILE* networks;

void setnetent(int stayopen) {
  (void)stayopen;
  if (networks)
    rewind(networks);
  else
    networks = fopen("/etc/networks", "r");
}

void endnetent(void) {
  if (networks)
    fclose(networks);
  networks = NULL;
}

struct netent* getnetent(void) {
  static struct netdb_line l;
  static struct netent e;

  if (!networks)
    setnetent(0);
  return networks ? next_network(networks, &l, &e) : NULL;
}

/* NAME, or with NAME 0 the network number NET of the address family TYPE. */
static struct netent* find_network(const char* name, uint32_t net, int type) {
  static struct netdb_line l;
  static struct netent e;
  FILE* f = fopen("/etc/networks", "r");
  struct netent* found = NULL;

  if (!f)
    return NULL;
  while (!found && next_network(f, &l, &e))
    if (name ? netdb_named(&l, name) : type == e.n_addrtype && e.n_net == net)
      found = &e;
  fclose(f);
  return found;
}

struct netent* getnetbyname(const char* name) {
  return find_network(name, 0, AF_INET);
}

struct netent* getnetbyaddr(uint32_t net, int type) {
  return find_network(NULL, net, type);
}
