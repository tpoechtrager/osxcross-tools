//--- libsystem-extra.c
// Calls of libSystem that AddressSanitizer wraps and that a program rarely uses: tsearch, waitid, sigwait,
// times, ftime, tempnam, ttyname, ctermid_r, the Ethernet address calls, utmpx, gethostent, if_indextoname, mlockall,
// realpath without $DARWIN_EXTSN.
// The expected output, libsystem-extra.expected, is from macOS 26 (x86_64).
#include <errno.h>
#include <fcntl.h>
#include <net/ethernet.h>
#include <net/if.h>
#include <netdb.h>
#include <search.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/timeb.h>
#include <sys/times.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <utmpx.h>
#include "watchos-processes.h"

#pragma clang diagnostic ignored "-Wdeprecated-declarations"

char* realpath_plain(const char*, char*) __asm("_realpath");

static int cmp(const void* a, const void* b) {
  return strcmp(a, b);
}

static void walk(const void* node, VISIT v, int level) {
  if (v == postorder || v == leaf)
    printf(" %s/%d", *(char* const*)node, level);
}

int main(void) {
  /* tsearch */
  void* root = NULL;
  const char* keys[] = {"m", "c", "x", "a", "e", "c"};

  for (int i = 0; i < 6; i++) {
    void* n = tsearch(keys[i], &root, cmp);
    printf("tsearch %s: same key %d\n", keys[i], n && *(const char**)n == keys[i]);
  }
  printf("tfind e %d, tfind q %d\n", tfind("e", &root, cmp) != NULL, tfind("q", &root, cmp) == NULL);
  printf("twalk:");
  twalk(root, walk);
  printf("\n");
  printf("tdelete c %d, tdelete q %d\n", tdelete("c", &root, cmp) != NULL, tdelete("q", &root, cmp) == NULL);
  printf("twalk:");
  twalk(root, walk);
  printf("\n");

  /* waitid */
  /* posix_spawn, not fork: --native has no fork */
  char* argv[] = {"sh", "-c", "exit 7", NULL};
  pid_t pid;

  posix_spawn(&pid, "/bin/sh", NULL, NULL, argv, NULL);
  siginfo_t si;

  memset(&si, 0, sizeof si);
  int r = waitid(P_PID, pid, &si, WEXITED);
  printf("waitid %d: signo %d code %d status %d pid ok %d\n", r, si.si_signo, si.si_code, si.si_status, si.si_pid == pid);
  errno = 0;
  r = waitid(P_ALL, 0, &si, WEXITED | WNOHANG);
  printf("waitid no child %d errno %d\n", r, errno);
  errno = 0;
  r = waitid(P_ALL, 0, &si, 0);
  printf("waitid no options %d errno %d\n", r, errno);

  /* sigwait */
  sigset_t set;
  int sig = 0;

  sigemptyset(&set);
  sigaddset(&set, SIGUSR1);
  sigprocmask(SIG_BLOCK, &set, NULL);
  raise(SIGUSR1);
  r = sigwait(&set, &sig);
  printf("sigwait %d sig %d\n", r, sig == SIGUSR1);
  sigset_t pending;
  sigpending(&pending);
  printf("still pending %d\n", sigismember(&pending, SIGUSR1));

  /* times, ftime */
  struct tms t;
  clock_t c = times(&t);
  printf("times %d, child times 0 %d\n", c != (clock_t)-1, t.tms_cutime >= 0 && t.tms_cstime >= 0);
  struct timeb tb;
  time_t now = time(NULL);
  r = ftime(&tb);
  printf("ftime %d, time close %d, millitm %d\n", r, tb.time - now <= 1 && tb.time >= now, tb.millitm < 1000);

  /* tempnam, ttyname, ctermid_r */
  unsetenv("TMPDIR");
  char* name = tempnam("/tmp", "abcdefgh");
  printf("tempnam: in /tmp %d, prefix %d, length %zu\n", name && !strncmp(name, "/tmp/", 5),
         name && !strncmp(name + 5, "abcdefgh", 8), name ? strlen(name) : 0);
  free(name);
  name = tempnam("/no/such/dir", NULL);
  printf("tempnam of no directory: %.13s, length %zu\n", name ? name : "-", name ? strlen(name) : 0);
  free(name);
  int fds[2];

  pipe(fds);
  errno = 0;
  printf("ttyname of a pipe %d errno %d\n", ttyname(fds[0]) == NULL, errno);
  char tb2[64];
  printf("ttyname_r of a pipe %d\n", ttyname_r(fds[0], tb2, sizeof tb2));
  printf("ttyname_r of no fd %d\n", ttyname_r(999, tb2, sizeof tb2));
  char ct[L_ctermid];
  printf("ctermid_r %s, NULL %d\n", ctermid_r(ct), ctermid_r(NULL) == NULL);

  /* Ethernet addresses */
  struct ether_addr* e = ether_aton("0:1a:2B:ff:4:50");
  printf("ether_aton %d ntoa %s\n", e != NULL, e ? ether_ntoa(e) : "-");
  printf("ether_aton short %d\n", ether_aton("0:1:2:3:4") == NULL);
  e = ether_aton(" 0:1:2:3:4:100x");
  printf("ether_aton lenient %s\n", e ? ether_ntoa(e) : "-");
  struct ether_addr ea;
  char host[256] = "";
  r = ether_line("08:00:20:1:2:3 somehost", &ea, host);
  printf("ether_line %d host %s ntoa %s\n", r, host, ether_ntoa(&ea));
  printf("ether_line bad %d %d %d\n", ether_line("junk", &ea, host), ether_line("08:00:20:1:2:3", &ea, host),
         ether_line("", &ea, host));
  printf("ether_hostton none %d\n", ether_hostton("no-such-host-x", &ea));

  /* utmpx, hosts, interfaces */
  struct utmpx u;

  memset(&u, 0, sizeof u);
  u.ut_type = USER_PROCESS;
  strcpy(u.ut_line, "no-such-line");
  setutxent();
  printf("getutxline none %d\n", getutxline(&u) == NULL);
  endutxent();
  errno = 0;
  printf("if_indextoname 9999 %d errno %d\n", if_indextoname(9999, tb2) == NULL, errno);
  errno = 0;
  r = mlockall(MCL_CURRENT);
  printf("mlockall %d errno %d\n", r, errno);
  errno = 0;
  r = munlockall();
  printf("munlockall %d errno %d\n", r, errno);
  char path[1024];

  printf("realpath without $DARWIN_EXTSN %s\n", realpath_plain("/usr/../usr/bin", path));
  return 0;
}
//--- libsystem-extra.expected
tsearch m: same key 1
tsearch c: same key 1
tsearch x: same key 1
tsearch a: same key 1
tsearch e: same key 1
tsearch c: same key 1
tfind e 1, tfind q 1
twalk: a/2 c/1 e/2 m/0 x/1
tdelete c 1, tdelete q 1
twalk: a/2 e/1 m/0 x/1
waitid 0: signo 20 code 1 status 7 pid ok 1
waitid no child -1 errno 10
waitid no options -1 errno 22
sigwait 0 sig 1
still pending 0
times 1, child times 0 1
ftime 0, time close 1, millitm 1
tempnam: in /tmp 1, prefix 1, length 19
tempnam of no directory: /var/tmp/tmp., length 19
ttyname of a pipe 1 errno 25
ttyname_r of a pipe 25
ttyname_r of no fd 9
ctermid_r /dev/tty, NULL 1
ether_aton 1 ntoa 0:1a:2b:ff:4:50
ether_aton short 1
ether_aton lenient 0:1:2:3:4:0
ether_line 0 host somehost ntoa 8:0:20:1:2:3
ether_line bad 7 1 8
ether_hostton none -1
getutxline none 1
if_indextoname 9999 1 errno 6
mlockall -1 errno 78
munlockall -1 errno 78
realpath without $DARWIN_EXTSN /usr/bin
