//--- proc-sysctl.c
/* sysctl KERN_PROC_PID, KERN_PROC_ALL and KERN_PROCARGS2 of the program itself. The expected output is what macOS 26
   prints; the program compares with getpid, getppid and its arguments. */
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <unistd.h>

int main(int argc, char** argv) {
  pid_t me = getpid();
  struct kinfo_proc kp;
  size_t len = sizeof kp;
  int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, me};
  const char* base = strrchr(argv[0], '/') ? strrchr(argv[0], '/') + 1 : argv[0];
  int n;

  n = sysctl(mib, 4, &kp, &len, NULL, 0);
  printf("KERN_PROC_PID: %d, size %s, pid %s, ppid %s, uid %s, comm %s\n", n, len == sizeof kp ? "ok" : "bad",
         kp.kp_proc.p_pid == me ? "same" : "DIFFERENT", kp.kp_eproc.e_ppid == getppid() ? "same" : "DIFFERENT",
         kp.kp_eproc.e_ucred.cr_uid == getuid() ? "same" : "DIFFERENT",
         strncmp(kp.kp_proc.p_comm, base, 16 - 1) == 0 ? "same" : kp.kp_proc.p_comm);

  mib[3] = 999999999;
  len = sizeof kp;
  n = sysctl(mib, 4, &kp, &len, NULL, 0);
  printf("no such process: %d, size %zu\n", n, len);

  int all[3] = {CTL_KERN, KERN_PROC, KERN_PROC_ALL};

  len = 0;
  n = sysctl(all, 3, NULL, &len, NULL, 0);
  printf("KERN_PROC_ALL size: %d, at least one: %d\n", n, len >= sizeof kp);

  struct kinfo_proc* list = malloc(len * 2);
  size_t l2 = len * 2;
  int found = 0;

  n = sysctl(all, 3, list, &l2, NULL, 0);
  for (size_t i = 0; i < l2 / sizeof kp; i++)
    if (list[i].kp_proc.p_pid == me)
      found = 1;
  printf("KERN_PROC_ALL: %d, contains this process: %d\n", n, found);

  int uid[4] = {CTL_KERN, KERN_PROC, KERN_PROC_UID, (int)getuid()};

  l2 = len * 2;
  n = sysctl(uid, 4, list, &l2, NULL, 0);
  found = 0;
  for (size_t i = 0; i < l2 / sizeof kp; i++)
    if (list[i].kp_proc.p_pid == me)
      found = 1;
  printf("KERN_PROC_UID: %d, contains this process: %d\n", n, found);

  int args[3] = {CTL_KERN, KERN_PROCARGS2, me};

  len = 0;
  n = sysctl(args, 3, NULL, &len, NULL, 0);
  printf("KERN_PROCARGS2 size: %d, non-empty: %d\n", n, len > 0);

  char* a = malloc(len + 1);
  int ac = 0;

  n = sysctl(args, 3, a, &len, NULL, 0);
  memcpy(&ac, a, 4);
  printf("KERN_PROCARGS2: %d, argc %d (%s)\n", n, ac, ac == argc ? "same" : "DIFFERENT");

  char* p = a + 4;

  printf("path of the program: %s\n", strlen(p) >= strlen(base) && strcmp(p + strlen(p) - strlen(base), base) == 0 ? "ends with the name" : "DIFFERENT");
  p += strlen(p);
  while (p < a + len && *p == 0)
    p++;
  printf("argv[0]: %s\n", strcmp(p, argv[0]) == 0 ? "same" : "DIFFERENT");
  p += strlen(p) + 1;
  printf("argv[1]: %s\n", p);

  int bad[3] = {CTL_KERN, KERN_PROCARGS2, 999999999};

  len = 0;
  n = sysctl(bad, 3, NULL, &len, NULL, 0);
  printf("KERN_PROCARGS2 of no process: %d\n", n);
  return 0;
}
//--- proc-sysctl.expected
KERN_PROC_PID: 0, size ok, pid same, ppid same, uid same, comm same
no such process: 0, size 0
KERN_PROC_ALL size: 0, at least one: 1
KERN_PROC_ALL: 0, contains this process: 1
KERN_PROC_UID: 0, contains this process: 1
KERN_PROCARGS2 size: 0, non-empty: 1
KERN_PROCARGS2: 0, argc 2 (same)
path of the program: ends with the name
argv[0]: same
argv[1]: arg1
KERN_PROCARGS2 of no process: -1
