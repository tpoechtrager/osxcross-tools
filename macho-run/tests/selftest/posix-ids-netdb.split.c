//--- posix-ids-netdb.c
/* Calls that Perl imports: ids, the login name, chroot, syscall, crypt, the protocol and network lists and h_errno.
   The values are those of macOS 26. The lists are those of the host, so only their consistency is checked. */
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pwd.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

/* The watchOS headers forbid syscall(). */
int sys(int, ...) __asm("_syscall");

static void check(const char* what, int r) {
  printf("%s: %d errno %d\n", what, r, r == -1 ? errno : 0);
}

int main(void) {
  check("chroot missing", chroot("/nonexistent"));
  check("chroot /tmp", chroot("/tmp"));
  check("setruid self", setruid(getuid()));
  check("setruid root", setruid(0));
  check("setrgid self", setrgid(getgid()));
  check("setrgid root", setrgid(0));

  char name[256];
  struct passwd* pw = getpwuid(getuid());
  int r = getlogin_r(name, sizeof name);

  printf("getlogin_r %d %d\n", r, pw && !strcmp(name, pw->pw_name));
  printf("getlogin_r short %d\n", getlogin_r(name, 1));
  printf("getlogin %d\n", getlogin() && pw && !strcmp(getlogin(), pw->pw_name));

  printf("syscall getpid %d\n", sys(SYS_getpid) == (int)getpid());
  fflush(stdout);
  check("syscall write", sys(SYS_write, 1, "written\n", (size_t)8));
  check("syscall close -1", sys(SYS_close, -1));

  static const char* const k[][2] = {{"password", "ab"}, {"password", "abcd"}, {"", "ab"}, {"longpassword123", "zz"},
                                     {"x", "a"}, {"x", "::"}, {"secret", "_J9..rasm"}, {"foo", "$1$abcdefgh"},
                                     {"foo", "a*"}, {"\xe4\xf6", "./"}};

  for (unsigned i = 0; i < sizeof k / sizeof *k; i++) {
    char* c = crypt(k[i][0], k[i][1]);

    printf("crypt %u %s\n", i, c ? c : "(null)");
  }

  struct protoent* p;

  setprotoent(0);
  p = getprotoent();
  char first[64];

  strlcpy(first, p ? p->p_name : "-", sizeof first);
  printf("proto first %d\n", p ? p->p_proto : -1);
  p = getprotoent();

  char second[64];

  strlcpy(second, p ? p->p_name : "-", sizeof second);
  setprotoent(1);
  getprotoent();
  printf("proto udp %d\n", getprotobyname("udp")->p_proto);
  p = getprotoent();
  printf("proto lookup keeps the position %d\n", p && !strcmp(p->p_name, second));
  while (getprotoent())
    ;
  printf("proto after the last %d\n", getprotoent() == NULL);
  endprotoent();
  p = getprotoent();
  printf("proto restarts after endprotoent %d\n", p && !strcmp(p->p_name, first));
  endprotoent();

  setnetent(0);

  struct netent* n = getnetent();
  int ok = 1;

  if (n) {
    uint32_t net = n->n_net;

    strlcpy(first, n->n_name, sizeof first);
    n = getnetbyname(first);
    ok = n && n->n_net == net && n->n_addrtype == AF_INET;
    n = getnetbyaddr(net, AF_INET);
    ok = ok && n && n->n_net == net;
  }
  endnetent();
  printf("net consistent %d, unknown %d\n", ok, getnetbyname("no-such-network") == NULL);

  printf("gethostbyname2 %d h_errno %d\n", gethostbyname2("localhost", 99) == NULL, h_errno != 0);
  return 0;
}
//--- posix-ids-netdb.expected
chroot missing: -1 errno 1
chroot /tmp: -1 errno 1
setruid self: 0 errno 0
setruid root: -1 errno 1
setrgid self: 0 errno 0
setrgid root: -1 errno 1
getlogin_r 0 1
getlogin_r short 34
getlogin 1
syscall getpid 1
written
syscall write: 8 errno 0
syscall close -1: -1 errno 9
crypt 0 abJnggxhB/yWI
crypt 1 abJnggxhB/yWI
crypt 2 abmF1QH4PEr.E
crypt 3 zzSu2QW7SNyD2
crypt 4 a.7rPw84BSeBs
crypt 5 ::RnkxVxZKSmo
crypt 6 _J9..rasmz0.F/jqjWck
crypt 7 $1ijcBs1tr2sw
crypt 8 a*LQ7UHWiMo1U
crypt 9 ./YigJJj2thIY
proto first 0
proto udp 17
proto lookup keeps the position 1
proto after the last 1
proto restarts after endprotoent 1
net consistent 1, unknown 1
gethostbyname2 1 h_errno 1
