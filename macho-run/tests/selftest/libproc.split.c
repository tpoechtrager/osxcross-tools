//--- libproc.c
/* proc_pidinfo, proc_pidpath, proc_name and proc_listpids for the program itself. The expected output is what macOS 26
   prints. Needs the macOS SDK (<libproc.h>). */
#include <libproc.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/proc_info.h>
#include <unistd.h>

static int bad[4];

/* Lists from several threads at once: each one has the program once and no process twice. */
static void* list_pids(void* arg) {
  int* wrong = arg;
  pid_t me = getpid(), p[8192];

  for (int k = 0; k < 300; k++) {
    int n = proc_listpids(PROC_ALL_PIDS, 0, p, sizeof p) / (int)sizeof(pid_t), found = 0, twice = 0;

    for (int i = 0; i < n; i++) {
      found += p[i] == me;
      twice += i && p[i] == p[i - 1];
    }
    *wrong += found != 1 || twice;
  }
  return 0;
}

int main(int argc, char** argv) {
  pid_t me = getpid();
  const char* base = strrchr(argv[0], '/') ? strrchr(argv[0], '/') + 1 : argv[0];
  char buf[4096];
  int n;

  (void)argc;
  n = proc_pidpath(me, buf, sizeof buf);
  printf("proc_pidpath: %s\n", n > 0 && (size_t)n == strlen(buf) && strstr(buf, base) ? "ok" : "BAD");
  n = proc_pidpath(me, buf, 3);
  printf("proc_pidpath small buffer: %d\n", n);
  n = proc_name(me, buf, sizeof buf);
  printf("proc_name: %s\n", n > 0 && strncmp(buf, base, 15) == 0 ? "ok" : "BAD");

  struct proc_taskinfo ti;

  n = proc_pidinfo(me, PROC_PIDTASKINFO, 0, &ti, sizeof ti);
  printf("taskinfo: %d, threads %d, resident %d, virtual %d\n", n, ti.pti_threadnum >= 1, ti.pti_resident_size > 0,
         ti.pti_virtual_size > 0);

  struct proc_bsdinfo bi;

  n = proc_pidinfo(me, PROC_PIDTBSDINFO, 0, &bi, sizeof bi);
  printf("bsdinfo: %d, pid %s, ppid %s, uid %s, gid %s, pgid %s, nfiles %s, name %s\n", n, bi.pbi_pid == (uint32_t)me ? "same" : "DIFFERENT",
         bi.pbi_ppid == (uint32_t)getppid() ? "same" : "DIFFERENT", bi.pbi_uid == getuid() ? "same" : "DIFFERENT",
         bi.pbi_gid == getgid() ? "same" : "DIFFERENT", bi.pbi_pgid == (uint32_t)getpgrp() ? "same" : "DIFFERENT",
         bi.pbi_nfiles >= 3 ? "at least 3" : "FEW", strncmp(bi.pbi_name, base, 15) == 0 ? "same" : "DIFFERENT");

  struct proc_vnodepathinfo vp;
  char cwd[PATH_MAX];

  n = proc_pidinfo(me, PROC_PIDVNODEPATHINFO, 0, &vp, sizeof vp);
  getcwd(cwd, sizeof cwd);
  printf("vnodepathinfo: %d, cwd %s, root %s\n", n, strcmp(vp.pvi_cdir.vip_path, cwd) == 0 ? "same" : "DIFFERENT",
         vp.pvi_rdir.vip_path[0] ? "set" : "empty");

  n = proc_pidinfo(999999999, PROC_PIDTBSDINFO, 0, &bi, sizeof bi);
  printf("no such process: %d\n", n);

  n = proc_listpids(PROC_ALL_PIDS, 0, NULL, 0);
  printf("proc_listpids size: %d\n", n > 0);

  static pid_t pids[8192];
  int found = 0;

  n = proc_listpids(PROC_ALL_PIDS, 0, pids, sizeof pids);
  for (int i = 0; i < n / (int)sizeof(pid_t); i++)
    if (pids[i] == me)
      found = 1;
  printf("proc_listpids contains this process: %d\n", found);

  n = proc_listpids(PROC_PPID_ONLY, (uint32_t)getppid(), pids, sizeof pids);
  found = 0;
  for (int i = 0; i < n / (int)sizeof(pid_t); i++)
    if (pids[i] == me)
      found = 1;
  printf("children of the parent contain this process: %d\n", found);

  pthread_t t[4];

  for (int i = 0; i < 4; i++)
    pthread_create(&t[i], 0, list_pids, &bad[i]);
  for (int i = 0; i < 4; i++)
    pthread_join(t[i], 0);
  printf("lists from four threads at once: %d bad\n", bad[0] + bad[1] + bad[2] + bad[3]);

  struct proc_fdinfo fds[256];
  int std = 0;

  n = proc_pidinfo(me, PROC_PIDLISTFDS, 0, fds, sizeof fds);
  for (int i = 0; i < n / (int)sizeof fds[0]; i++)
    if (fds[i].proc_fd <= 2)
      std++;
  printf("fd list: standard descriptors %d\n", std);
  return 0;
}
//--- libproc.expected
proc_pidpath: ok
proc_pidpath small buffer: 0
proc_name: ok
taskinfo: 96, threads 1, resident 1, virtual 1
bsdinfo: 136, pid same, ppid same, uid same, gid same, pgid same, nfiles at least 3, name same
vnodepathinfo: 2352, cwd same, root empty
no such process: 0
proc_listpids size: 1
proc_listpids contains this process: 1
children of the parent contain this process: 1
lists from four threads at once: 0 bad
fd list: standard descriptors 3
