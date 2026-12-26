/* Small groups of libc and libSystem calls. */
//--- libc-getcap.c
/* The cgetent(3) family on a capability file that the test writes. The exit code is the line of the first failed
   check. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(c)           \
  do {                     \
    if (!(c))              \
      exit(__LINE__ % 100 + 1); \
  } while (0)

static const char text[] =
    "# comment\n"
    "base:\\\n"
    "\t:co#80:li#24:cl=\\E[H:am:\n"
    "vt|video terminal:\\\n"
    "\t:co#132:xx@:tc=base:\n";

int main(void) {
  char path[] = "/tmp/mrun-getcapXXXXXX";
  int fd = mkstemp(path);
  CHECK(fd >= 0 && write(fd, text, sizeof text - 1) == sizeof text - 1 && !close(fd));
  char* db[] = {path, NULL};
  char *buf, *s;
  long n;

  CHECK(cgetent(&buf, db, "none") == -1);
  CHECK(cgetent(&buf, db, "vt") == 0);
  CHECK(cgetmatch(buf, "video terminal") == 0 && cgetmatch(buf, "base") == -1);
  CHECK(cgetnum(buf, "co", &n) == 0 && n == 132);
  CHECK(cgetnum(buf, "li", &n) == 0 && n == 24);
  CHECK(cgetnum(buf, "zz", &n) == -1);
  CHECK(cgetstr(buf, "cl", &s) == 3 && !strcmp(s, "\033[H"));
  free(s);
  CHECK(cgetustr(buf, "cl", &s) == 4 && !strcmp(s, "\\E[H"));
  free(s);
  CHECK(cgetcap(buf, "am", ':') && !cgetcap(buf, "xx", ':'));
  free(buf);

  CHECK(cgetset("extra|one:co#1:") == 0);
  CHECK(cgetent(&buf, db, "extra") == 0 && cgetnum(buf, "co", &n) == 0 && n == 1);
  free(buf);
  CHECK(cgetset(NULL) == 0);

  int entries = 0, r;
  for (r = cgetfirst(&buf, db); r > 0; r = cgetnext(&buf, db)) {
    entries++;
    free(buf);
  }
  CHECK(r == 0 && entries == 2);
  CHECK(cgetclose() == 0);
  unlink(path);
  return 0;
}
//--- libc-passwd-zone.c
// getpwuid, getpwnam and their _r variants (the entry of root and of the current user, an unknown name, a buffer that
// is too small), and malloc zones created by the program (SQLite's allocator). The exit code is the number of the
// first failed check.
#include <errno.h>
#include <malloc/malloc.h>
#include <pwd.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(n, c) do { if (!(c)) return n; } while (0)

int main(void) {
  struct passwd* r = getpwuid(0);
  struct passwd pw, *out;
  char buf[1024];

  CHECK(1, r && !strcmp(r->pw_name, "root") && r->pw_uid == 0 && r->pw_gid == 0);
  CHECK(2, r->pw_dir && r->pw_dir[0] == '/' && r->pw_shell && r->pw_gecos && r->pw_class);
  r = getpwnam("root");
  CHECK(3, r && r->pw_uid == 0);
  r = getpwuid(getuid());
  CHECK(4, r && r->pw_uid == getuid());
  char name[256];
  strncpy(name, r->pw_name, sizeof name - 1);
  name[sizeof name - 1] = 0;
  r = getpwnam(name);
  CHECK(5, r && r->pw_uid == getuid());

  CHECK(6, getpwuid_r(0, &pw, buf, sizeof buf, &out) == 0 && out == &pw && !strcmp(pw.pw_name, "root"));
  CHECK(7, getpwnam_r("root", &pw, buf, sizeof buf, &out) == 0 && out == &pw && pw.pw_uid == 0);
  CHECK(8, getpwnam_r("no-such-user-xyz", &pw, buf, sizeof buf, &out) == 0 && out == NULL);
  CHECK(9, getpwnam("no-such-user-xyz") == NULL);
  CHECK(10, getpwnam_r("root", &pw, buf, 4, &out) == ERANGE);

  malloc_zone_t* z = malloc_create_zone(4096, 0);
  CHECK(11, z != NULL);
  malloc_set_zone_name(z, "test zone");
  void* p = malloc_zone_malloc(z, 100);
  CHECK(12, p && malloc_size(p) >= 100);
  p = malloc_zone_realloc(z, p, 1000);
  CHECK(13, p && malloc_size(p) >= 1000);
  malloc_zone_free(z, p);
  void* q = z->malloc(z, 64);
  CHECK(14, q && z->size(z, q) >= 64);
  z->free(z, q);
  malloc_zone_t* d = malloc_default_zone();
  q = d->malloc(d, 64);
  CHECK(15, q && d->size(d, q) >= 64);
  d->free(d, q);
  malloc_destroy_zone(z);
  return 0;
}
//--- libc-shell-calls.c
// Calls that shells import: setuid and setgid to the own ids, getdtablesize, ttyname and tcgetpgrp on a file,
// pselect with a timeout and a signal mask, and the end calls of the user, group and service databases. Exit code:
// the number of the first failed check.
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <netdb.h>
#include <pwd.h>
#include <signal.h>
#include <sys/select.h>
#include <time.h>
#include <unistd.h>

#define CHECK(n, c) do { if (!(c)) return n; } while (0)

int main(void) {
  CHECK(1, setuid(getuid()) == 0 && setgid(getgid()) == 0);
  CHECK(2, getdtablesize() >= 20);
  int fd = open("/dev/null", O_RDONLY);
  errno = 0;
  CHECK(3, ttyname(fd) == NULL && errno == ENOTTY);
  errno = 0;
  CHECK(4, tcgetpgrp(fd) == -1 && errno == ENOTTY);
  setpwent(); endpwent(); setgrent(); endgrent(); setservent(0); endservent();

  fd_set r;
  FD_ZERO(&r);
  FD_SET(fd, &r);
  struct timespec ts = {0, 1000000};
  sigset_t m;
  sigemptyset(&m);
  CHECK(5, pselect(fd + 1, &r, NULL, NULL, &ts, &m) == 1);
  int p[2];
  CHECK(6, pipe(p) == 0);
  FD_ZERO(&r);
  FD_SET(p[0], &r);
  CHECK(7, pselect(p[0] + 1, &r, NULL, NULL, &ts, &m) == 0);
  return 0;
}
//--- libc-more-membership.c
// The <membership.h> calls. The exit code is the number of the first check that fails.
#include <errno.h>
#include <grp.h>
#include <membership.h>
#include <pwd.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

// not declared by the iPhoneOS 4.2 SDK
int mbr_sid_to_string(const nt_sid_t* sid, char* string);
int mbr_string_to_sid(const char* string, nt_sid_t* sid);

static int n;
#define CHECK(c) do { n++; if (!(c)) { fprintf(stderr, "check %d failed (errno %d)\n", n, errno); return n; } } while (0)

int main(void) {
  static const unsigned char u501[16] = {0xff, 0xff, 0xee, 0xee, 0xdd, 0xdd, 0xcc, 0xcc,
                                         0xbb, 0xbb, 0xaa, 0xaa, 0, 0, 1, 0xf5};
  uuid_t u, g, x;
  id_t id;
  int type, is = -1;
  uid_t me = getuid();
  nt_sid_t sid, back;
  char s[200];

  CHECK(mbr_uid_to_uuid(501, u) == 0 && !memcmp(u, u501, 16));
  CHECK(mbr_uuid_to_id(u, &id, &type) == 0 && id == 501 && type == ID_TYPE_UID);
  CHECK(mbr_gid_to_uuid(20, g) == 0 && mbr_uuid_to_id(g, &id, &type) == 0 && id == 20 && type == ID_TYPE_GID);
  memset(x, 7, 16);
  CHECK(mbr_uuid_to_id(x, &id, &type) == ENOENT);

  CHECK(mbr_uid_to_uuid(me, u) == 0);
  CHECK(mbr_identifier_to_uuid(ID_TYPE_UID, &me, sizeof me, x) == 0 && !memcmp(x, u, 16));
  struct passwd* p = getpwuid(me);
  CHECK(p != 0);
  CHECK(mbr_identifier_to_uuid(ID_TYPE_USERNAME, p->pw_name, strlen(p->pw_name), x) == 0 && !memcmp(x, u, 16));
  CHECK(mbr_identifier_to_uuid(ID_TYPE_USERNAME, "no-such-user-here", 17, x) == ENOENT);

  CHECK(mbr_gid_to_uuid(p->pw_gid, g) == 0);
  CHECK(mbr_check_membership(u, g, &is) == 0 && is == 1);
  int groups[256], count = 256;
  CHECK(getgrouplist(p->pw_name, (int)p->pw_gid, groups, &count) == 0 && count >= 1);
  CHECK(mbr_gid_to_uuid((gid_t)groups[count - 1], g) == 0 && mbr_check_membership(u, g, &is) == 0 && is == 1);
  CHECK(mbr_gid_to_uuid(54321, g) == 0 && mbr_check_membership(u, g, &is) == 0 && is == 0);
  CHECK(mbr_check_membership(g, u, &is) == ENOENT);
  CHECK(mbr_check_service_membership(u, "no-such-service", &is) == ENOENT);

  CHECK(mbr_string_to_sid("S-1-5-21-4294967295-7", &sid) == 0);
  CHECK(sid.sid_kind == 1 && sid.sid_authcount == 3 && sid.sid_authority[5] == 5 &&
        sid.sid_authorities[1] == 4294967295u);
  CHECK(mbr_sid_to_string(&sid, s) == 0 && !strcmp(s, "S-1-5-21-4294967295-7"));
  CHECK(mbr_string_to_sid("S-1-", &back) == EINVAL && mbr_string_to_sid("S-1-5-4294967296", &back) == EINVAL &&
        mbr_string_to_sid("X-1-5", &back) == EINVAL);
  CHECK(mbr_sid_to_uuid(&sid, x) == ENOENT && mbr_uuid_to_sid(u, &back) == ENOENT);
  return 0;
}
//--- libc-more-intel.c
// finite, drem, gamma, significand and nlist, which macOS has on Intel only. On other targets the program does
// nothing. The exit code is the number of the first check that fails.
#include <TargetConditionals.h>
#include <math.h>
#include <stdio.h>
#if TARGET_OS_OSX && (defined(__x86_64__) || defined(__i386__))
#include <nlist.h>
#include <string.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) { fprintf(stderr, "check %d failed\n", n); return n; } } while (0)

__attribute__((used)) int nlist_data = 5;

int main(int argc, char** argv) {
  struct nlist names[4];

  (void)argc;
  CHECK(finite(1.0) && !finite(INFINITY) && !finite(NAN));
  CHECK(drem(5.0, 3.0) == -1 && drem(-5.0, 3.0) == 1 && isnan(drem(1, 0)));
  CHECK(gamma(5.0) == 24 && isinf(gamma(0.0)) && isnan(gamma(-3.0)));
  CHECK(significand(8.0) == 1 && significand(-10.0) == -1.25 && significand(0.0) == 0);
  CHECK(isinf(significand(INFINITY)) && isnan(significand(NAN)) && significand(0x1p-1074) == 1);

  memset(names, 0, sizeof names);
  names[0].n_name = "_main";
  names[1].n_name = "_nothing";
  names[2].n_name = "_nlist_data";
  CHECK(nlist("/nonexistent", names) == -1);
  CHECK(nlist("/dev/null", names) == -1);
  CHECK(nlist(argv[0], names) == 1);
  CHECK((names[0].n_type & N_TYPE) == 0x0e && (names[0].n_type & N_EXT) && names[0].n_value != 0);
  CHECK(names[1].n_type == 0 && names[1].n_value == 0);
  CHECK((names[2].n_type & N_TYPE) == 0x0e && names[2].n_value != names[0].n_value);
  return 0;
}
#else
int main(void) {
  return 0;
}
#endif
//--- arc4random.c
extern unsigned arc4random(void);

int main(void) {
  // Clang takes one low nibble per hex digit in a temporary filename.
  // The old generator repeated those nibbles every 16 calls.
  unsigned digits[16];
  for (int i = 0; i < 16; ++i) {
    digits[i] = arc4random() & 15;
  }

  for (int i = 0; i < 16; ++i) {
    if ((arc4random() & 15) != digits[i]) {
      return 0;
    }
  }

  return 1;
}
//--- stubs.c
// The functions that the C library has only as stubs: they fail the way a system without the feature does,
// with the errno values of Darwin (from the SDK headers). The numbers are checked here too. Sockets are in net.c.
#include <errno.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#define FAILS(call, err) do { errno = 0; if ((call) != -1 || errno != (err)) { printf("stubs: %s: errno %d\n", #call, errno); return line; } } while (0)

int main(void) {
  char name[16];
  int line = 1;
  struct termios t;
  if (ENOTSUP != 45 || ENOTTY != 25) return 100;
  FAILS(tcgetattr(0, &t), ENOTTY);
  line++;
  FAILS(tcsetattr(0, TCSANOW, &t), ENOTTY);
  line++;
  if (bcmp("abc", "abc", 3) != 0 || bcmp("abc", "abd", 3) == 0 || bcmp("x", "y", 0) != 0) return line;
  (void)name;
  puts("stubs: ok");
  return 0;
}
//--- qsort-order.c
// qsort leaves elements that compare equal in the order of Darwin's qsort (the FreeBSD algorithm), which Apple's tools
// show in their output (nm, strip, size). The hashes of the resulting orders come from macOS 26 (x86_64).
#include <stdio.h>
#include <stdlib.h>
struct e { int key, id; };
static int cmp(const void* a, const void* b) { return ((const struct e*)a)->key - ((const struct e*)b)->key; }
int main(void) {
  static const int sizes[] = {2, 5, 6, 7, 8, 20, 41, 100, 1000};
  static const unsigned long long want[] = {0x9a691200c548b748ull, 0x41afd389aa8b2581ull, 0x4dab9ba9545ba5caull,
    0x742359a07a0090daull, 0x4ff8120af70013c1ull, 0x2354cff66f3c6f0dull, 0x35c24be95ff7d0adull, 0x292d40fe99f97067ull,
    0xcbcb07e4a7a079b3ull};
  static struct e v[1000];
  for (unsigned s = 0; s < sizeof sizes / sizeof sizes[0]; s++) {
    int n = sizes[s];
    unsigned x = 12345 + n;
    for (int i = 0; i < n; i++) { x = x * 1103515245u + 12345u; v[i].key = (x >> 16) % 7; v[i].id = i; }
    qsort(v, n, sizeof v[0], cmp);
    unsigned long long h = 1469598103934665603ull;
    for (int i = 0; i < n; i++) h = (h ^ (unsigned)v[i].id) * 1099511628211ull;
    for (int i = 1; i < n; i++) if (v[i - 1].key > v[i].key) return 1;
    if (h != want[s]) { printf("n=%d: %016llx, want %016llx\n", n, h, want[s]); return 2 + s; }
  }
  puts("qsort-order: ok");
  return 0;
}
//--- libsystem-tsan.c
// Calls of libSystem that only the ThreadSanitizer runtime imports: fileno_unlocked, os_lock_trylock, sigblock,
// sigsetmask and vm_region_64 (its two XPC calls are in xpc-reply.c). Exit code 0 when all checks pass, else 1 (the
// line is on stderr).
#include <mach/mach.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>

#pragma clang diagnostic ignored "-Wdeprecated-declarations"

#define CHECK(c)                                                    \
  do {                                                              \
    if (!(c)) {                                                     \
      fprintf(stderr, "libsystem-tsan: line %d: %s\n", __LINE__, #c); \
      exit(1);                                                      \
    }                                                               \
  } while (0)

// Declared here: not every SDK has them in a header, and vm_region_64 is marked unavailable in some.
int unlocked_fileno(FILE*) __asm("_fileno_unlocked"); // a macro in <stdio.h>
int sigblock(int);
int sigsetmask(int);
extern char os_lock_type_unfair __asm("__os_lock_type_unfair");
_Bool os_lock_trylock(void*);
void os_lock_unlock(void*);
kern_return_t region_64(mach_port_t, vm_address_t*, vm_size_t*, int, int*, mach_msg_type_number_t*, mach_port_t*)
    __asm("_vm_region_64");

int main(void) {
  CHECK(unlocked_fileno(stdin) == 0 && unlocked_fileno(stderr) == 2);

  int before = sigblock(sigmask(SIGUSR1));
  CHECK(sigblock(sigmask(SIGUSR2)) == (before | sigmask(SIGUSR1)));
  CHECK(sigsetmask(before) == (before | sigmask(SIGUSR1) | sigmask(SIGUSR2)));
  CHECK(sigblock(0) == before);

  struct {
    void* type;
    int word;
  } lock = {&os_lock_type_unfair, 0};
  CHECK(os_lock_trylock(&lock));
  CHECK(!os_lock_trylock(&lock));
  os_lock_unlock(&lock);
  CHECK(os_lock_trylock(&lock));
  os_lock_unlock(&lock);

  int local = 0, info[VM_REGION_BASIC_INFO_COUNT_64];
  vm_address_t a = (vm_address_t)&local;
  vm_size_t size = 0;
  mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
  mach_port_t object = 0;
  CHECK(region_64(mach_task_self(), &a, &size, VM_REGION_BASIC_INFO_64, info, &count, &object) == KERN_SUCCESS);
  CHECK(a <= (vm_address_t)&local && (vm_address_t)&local < a + size);
  CHECK((info[0] & (VM_PROT_READ | VM_PROT_WRITE)) == (VM_PROT_READ | VM_PROT_WRITE));

  return 0;
}
