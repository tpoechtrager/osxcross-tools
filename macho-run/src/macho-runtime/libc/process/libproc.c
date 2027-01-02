/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Process information of the host: sysctl KERN_PROC (ALL, PGRP, UID, RUID) and KERN_PROCARGS2 (sysctl.c calls
   mrun_proc_sysctl first), and, where the SDK has <libproc.h>, proc_pidinfo, proc_pidpath, proc_name and proc_listpids.
   The data comes from /proc of the host and from the loader (mrun-sysinfo.h). For the program itself the arguments and
   the path are its own, not those of the loader. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <unistd.h>
#include <mrun-extras.h>
#include <mrun-sysinfo.h>

extern int mrun_fill_kinfo_proc(int pid, struct kinfo_proc* k);
extern long mrun_sysinfo(long what, void* buf, unsigned long size, long arg);

#define MAXPIDS 8192

/* All process numbers of the host, in increasing order; the count, at most MAX. */
static int host_pids(int* pids, int max) {
  DIR* d = opendir("/proc");
  int n = 0;

  if (!d)
    return 0;

  for (struct dirent* e; (e = readdir(d));) {
    char* end;
    long v = strtol(e->d_name, &end, 10);

    if (*e->d_name >= '0' && *e->d_name <= '9' && !*end && n < max)
      pids[n++] = (int)v;
  }

  closedir(d);

  for (int i = 1; i < n; i++) /* /proc lists them in increasing order, but nothing promises it */
    for (int j = i; j > 0 && pids[j - 1] > pids[j]; j--) {
      int t = pids[j];

      pids[j] = pids[j - 1];
      pids[j - 1] = t;
    }

  return n;
}

/* The fields after the command name in /proc/<pid>/stat: state, ppid, pgrp, session. */
static int stat_fields(int pid, int* ppid, int* pgrp) {
  char path[64], line[1024];
  int fd;
  ssize_t n;

  snprintf(path, sizeof path, "/proc/%d/stat", pid);
  fd = open(path, O_RDONLY);

  if (fd < 0)
    return -1;

  n = read(fd, line, sizeof line - 1);
  close(fd);

  if (n <= 0)
    return -1;

  line[n] = 0;

  char* p = strrchr(line, ')');
  char state;

  if (!p || sscanf(p + 1, " %c %d %d", &state, ppid, pgrp) != 3)
    return -1;
  return 0;
}

static int proc_owner(int pid, unsigned* uid) {
  char path[64];
  struct stat st;

  snprintf(path, sizeof path, "/proc/%d", pid);

  if (stat(path, &st) < 0)
    return -1;

  *uid = st.st_uid;
  return 0;
}

static ssize_t read_file(const char* path, char* buf, size_t size) {
  int fd = open(path, O_RDONLY);
  ssize_t n, total = 0;

  if (fd < 0)
    return -1;

  while (total < (ssize_t)size && (n = read(fd, buf + total, size - (size_t)total)) > 0)
    total += n;

  close(fd);
  return total;
}

/* KERN_PROCARGS2 of another process: its argc, the path of its program and its arguments and environment. */
static int other_args(int pid, unsigned char* out, size_t cap, size_t* len) {
  char path[64], cmd[16384], env[16384], exe[PATH_MAX];
  ssize_t nc, ne, ne2;
  int argc = 0;
  size_t total;

  snprintf(path, sizeof path, "/proc/%d/cmdline", pid);
  nc = read_file(path, cmd, sizeof cmd);

  if (nc < 0)
    return -1;

  snprintf(path, sizeof path, "/proc/%d/environ", pid);
  ne = read_file(path, env, sizeof env);
  ne2 = ne < 0 ? 0 : ne;

  snprintf(path, sizeof path, "/proc/%d/exe", pid);

  ssize_t el = readlink(path, exe, sizeof exe - 1);

  exe[el < 0 ? 0 : el] = 0;

  for (ssize_t i = 0; i < nc; i++)
    if (cmd[i] == 0)
      argc++;

  total = 4 + strlen(exe) + 1 + (size_t)nc + (size_t)ne2;
  *len = total;

  if (out && cap >= total) {
    memcpy(out, &argc, 4);
    memcpy(out + 4, exe, strlen(exe) + 1);
    memcpy(out + 4 + strlen(exe) + 1, cmd, (size_t)nc);
    memcpy(out + 4 + strlen(exe) + 1 + nc, env, (size_t)ne2);
  }

  return 0;
}

int mrun_proc_sysctl(int* mib, u_int n, void* oldp, size_t* oldlenp, const void* newp, int* handled) {
  if (n < 2 || mib[0] != CTL_KERN)
    return 0;

  if (mib[1] == KERN_PROCARGS2 && n == 3) {
    size_t len;
    int pid = mib[2];
    uint64_t block[8] = {0};

    *handled = 1;

    if (newp) {
      errno = EPERM;
      return -1;
    }

    if (pid == getpid()) {
      long need = mrun_extras(EXTRAS_PROC_ARGS, block);

      if (need < 0) {
        errno = ENOSYS;
        return -1;
      }

      len = (size_t)need;

      if (oldp && oldlenp && *oldlenp >= len) {
        block[0] = (uint64_t)(uintptr_t)oldp;
        block[1] = len;
        mrun_extras(EXTRAS_PROC_ARGS, block);
      }
    } else if (other_args(pid, oldp, oldlenp ? *oldlenp : 0, &len) < 0) {
      errno = pid > 0 ? ESRCH : EINVAL;
      return -1;
    }

    if (!oldlenp)
      return 0;
    if (oldp && *oldlenp < len) {
      *oldlenp = len;
      errno = ENOMEM;
      return -1;
    }

    *oldlenp = len;
    return 0;
  }

  if (mib[1] != KERN_PROC || (n != 3 && n != 4) || (n == 3 && mib[2] != KERN_PROC_ALL) ||
      (n == 4 && mib[2] != KERN_PROC_PGRP && mib[2] != KERN_PROC_UID && mib[2] != KERN_PROC_RUID))
    return 0;

  /* KERN_PROC_ALL, or one of the lists with an argument (the process group, the uid or the real uid) */
  int count, kept = 0;
  size_t want = 0, have = oldlenp ? *oldlenp : 0;
  struct kinfo_proc* out = oldp;

  *handled = 1;

  if (newp) {
    errno = EPERM;
    return -1;
  }

  /* One list per call: other threads may collect theirs at the same time. */
  int* pids = malloc(MAXPIDS * sizeof *pids);

  if (!pids) {
    errno = ENOMEM;
    return -1;
  }
  count = host_pids(pids, MAXPIDS);

  for (int i = 0; i < count; i++) {
    struct kinfo_proc k;
    int ppid, pgrp;
    unsigned uid;

    if (n == 4) {
      if (mib[2] == KERN_PROC_PGRP && (stat_fields(pids[i], &ppid, &pgrp) < 0 || pgrp != mib[3]))
        continue;
      if (mib[2] != KERN_PROC_PGRP && (proc_owner(pids[i], &uid) < 0 || uid != (unsigned)mib[3]))
        continue;
    }

    if (mrun_fill_kinfo_proc(pids[i], &k) < 0)
      continue;

    want += sizeof k;

    if (out && want <= have)
      out[kept++] = k;
  }
  free(pids);

  if (!oldlenp)
    return 0;

  if (out && want > have) {
    *oldlenp = (size_t)kept * sizeof(struct kinfo_proc);
    errno = ENOMEM;
    return -1;
  }

  *oldlenp = want;
  return 0;
}

#if defined(__has_include) && __has_include(<libproc.h>)
#include <dlfcn.h>
#include <libproc.h>
#include <mach-o/dyld.h>

static int self(int pid) {
  return pid == getpid();
}

static int self_path(char* buf, size_t size) {
  char tmp[PATH_MAX];
  uint32_t n = sizeof tmp;

  if (_NSGetExecutablePath(tmp, &n) < 0 || !realpath(tmp, buf) || strlen(buf) >= size)
    return -1;
  return 0;
}

int proc_pidpath(int pid, void* buffer, uint32_t size) {
  char path[64], real[PATH_MAX];
  ssize_t n;

  if (self(pid)) {
    if (self_path(real, sizeof real) < 0)
      return 0;
  } else {
    snprintf(path, sizeof path, "/proc/%d/exe", pid);
    n = readlink(path, real, sizeof real - 1);

    if (n < 0) {
      errno = ESRCH;
      return 0;
    }

    real[n] = 0;
  }

  if (strlen(real) >= size) {
    errno = ENOMEM;
    return 0;
  }

  strcpy(buffer, real);
  return (int)strlen(real);
}

/* The file of the image that has ADDRESS, for the program itself. Without a file the result is an empty name, as on macOS. */
int proc_regionfilename(int pid, uint64_t address, void* buffer, uint32_t size) {
  Dl_info info;

  if (!self(pid)) {
    errno = EPERM;
    return 0;
  }
  if (!dladdr((const void*)(uintptr_t)address, &info) || !info.dli_fname)
    return 0;
  if (strlen(info.dli_fname) >= size) {
    errno = ENOMEM;
    return 0;
  }

  strcpy(buffer, info.dli_fname);
  return (int)strlen(info.dli_fname);
}

int proc_name(int pid, void* buffer, uint32_t size) {
  struct kinfo_proc k;
  char real[PATH_MAX];
  const char* name;

  if (self(pid) && self_path(real, sizeof real) == 0) {
    name = strrchr(real, '/') ? strrchr(real, '/') + 1 : real;
  } else {
    if (mrun_fill_kinfo_proc(pid, &k) < 0) {
      errno = ESRCH;
      return 0;
    }

    name = k.kp_proc.p_comm;
  }

  size_t n = strlen(name);

  if (n >= size)
    n = size ? size - 1 : 0;
  if (!size)
    return 0;
  memcpy(buffer, name, n);
  ((char*)buffer)[n] = 0;
  return (int)n;
}

static int fd_count(int pid) {
  char path[64];
  DIR* d;
  int n = 0;

  snprintf(path, sizeof path, "/proc/%d/fd", pid);
  d = opendir(path);

  if (!d)
    return 0;

  for (struct dirent* e; (e = readdir(d));)
    if (e->d_name[0] >= '0' && e->d_name[0] <= '9' &&
        !(pid == getpid() && (atoi(e->d_name) == dirfd(d) || fcntl(atoi(e->d_name), F_GETFD) < 0)))
      n++;

  closedir(d);
  return n;
}

static void vnode_path(int pid, const char* link, struct vnode_info_path* vp) {
  char path[64], target[PATH_MAX];
  ssize_t n;
  struct stat st;

  memset(vp, 0, sizeof *vp);

  if (strcmp(link, "root") == 0) { /* empty when the process has not changed its root, as on macOS */
    return;
  } else {
    snprintf(path, sizeof path, "/proc/%d/%s", pid, link);
    n = readlink(path, target, sizeof target - 1);
    if (n < 0)
      return;
    target[n] = 0;
  }

  strncpy(vp->vip_path, target, sizeof vp->vip_path - 1);
  vp->vip_vi.vi_type = 2; /* VDIR */

  if (stat(target, &st) == 0) {
    vp->vip_vi.vi_stat.vst_dev = (uint32_t)st.st_dev;
    vp->vip_vi.vi_stat.vst_mode = (uint16_t)st.st_mode;
    vp->vip_vi.vi_stat.vst_nlink = (uint16_t)st.st_nlink;
    vp->vip_vi.vi_stat.vst_ino = st.st_ino;
    vp->vip_vi.vi_stat.vst_uid = st.st_uid;
    vp->vip_vi.vi_stat.vst_gid = st.st_gid;
    vp->vip_vi.vi_stat.vst_atime = st.st_atimespec.tv_sec;
    vp->vip_vi.vi_stat.vst_atimensec = st.st_atimespec.tv_nsec;
    vp->vip_vi.vi_stat.vst_mtime = st.st_mtimespec.tv_sec;
    vp->vip_vi.vi_stat.vst_mtimensec = st.st_mtimespec.tv_nsec;
    vp->vip_vi.vi_stat.vst_ctime = st.st_ctimespec.tv_sec;
    vp->vip_vi.vi_stat.vst_ctimensec = st.st_ctimespec.tv_nsec;
    vp->vip_vi.vi_stat.vst_size = st.st_size;
    vp->vip_vi.vi_stat.vst_blocks = st.st_blocks;
    vp->vip_vi.vi_stat.vst_blksize = st.st_blksize;
  }
}

int proc_pidinfo(int pid, int flavor, uint64_t arg, void* buffer, int buffersize) {
  struct mrun_proc_info pi;
  long r = pid == getpid() ? mrun_sysinfo(MRUN_SYSINFO_SELF, &pi, sizeof pi, 0) : mrun_sysinfo(MRUN_SYSINFO_PROC, &pi, sizeof pi, pid);

  (void)arg;

  if (r < 0) {
    errno = ESRCH;
    return 0;
  }

  switch (flavor) {
    case PROC_PIDTASKINFO: {
      struct proc_taskinfo t;

      if (buffersize < (int)sizeof t) {
        errno = ENOMEM;
        return 0;
      }

      memset(&t, 0, sizeof t);
      t.pti_virtual_size = pi.vsize;
      t.pti_resident_size = pi.rss;
      t.pti_total_user = pi.user_us * 1000;
      t.pti_total_system = pi.system_us * 1000;
      t.pti_faults = (int32_t)(pi.minor_faults + pi.major_faults);
      t.pti_pageins = (int32_t)pi.major_faults;
      t.pti_csw = (int32_t)pi.ctx_switches;
      t.pti_threadnum = (int32_t)pi.threads;
      t.pti_numrunning = pi.state == 'R' ? 1 : 0;
      memcpy(buffer, &t, sizeof t);
      return (int)sizeof t;
    }

    case PROC_PIDTBSDINFO: {
      struct proc_bsdinfo b;
      char real[PATH_MAX];
      const char* name = pi.comm;
      int ppid, pgrp = 0;

      if (buffersize < (int)sizeof b) {
        errno = ENOMEM;
        return 0;
      }

      if (self(pid) && self_path(real, sizeof real) == 0)
        name = strrchr(real, '/') ? strrchr(real, '/') + 1 : real;

      stat_fields(pid, &ppid, &pgrp);
      memset(&b, 0, sizeof b);
      b.pbi_status = pi.state == 'Z' ? 5 : pi.state == 'T' ? 4 : pi.state == 'S' || pi.state == 'D' ? 3 : 2;
      b.pbi_pid = (uint32_t)pid;
      b.pbi_ppid = (uint32_t)pi.ppid;
      b.pbi_uid = (uint32_t)pi.uid;
      b.pbi_gid = (uint32_t)pi.gid;
      b.pbi_ruid = (uint32_t)pi.uid;
      b.pbi_rgid = (uint32_t)pi.gid;
      b.pbi_svuid = (uint32_t)pi.uid;
      b.pbi_svgid = (uint32_t)pi.gid;
      strncpy(b.pbi_comm, name, sizeof b.pbi_comm - 1);
      strncpy(b.pbi_name, name, sizeof b.pbi_name - 1);
      b.pbi_nfiles = (uint32_t)fd_count(pid);
      b.pbi_pgid = (uint32_t)pgrp;
      b.pbi_nice = (int32_t)pi.nice - 0x100;
      b.pbi_start_tvsec = pi.start_sec;
      memcpy(buffer, &b, sizeof b);
      return (int)sizeof b;
    }

    case PROC_PIDVNODEPATHINFO: {
      struct proc_vnodepathinfo v;

      if (buffersize < (int)sizeof v) {
        errno = ENOMEM;
        return 0;
      }

      vnode_path(pid, "cwd", &v.pvi_cdir);
      vnode_path(pid, "root", &v.pvi_rdir);
      memcpy(buffer, &v, sizeof v);
      return (int)sizeof v;
    }

    case PROC_PIDLISTFDS: {
      char path[64];
      DIR* d;
      int count = 0, room = buffersize / (int)sizeof(struct proc_fdinfo), total = 0;
      struct proc_fdinfo* fds = buffer;

      snprintf(path, sizeof path, "/proc/%d/fd", pid);
      d = opendir(path);

      if (!d) {
        errno = ESRCH;
        return 0;
      }

      for (struct dirent* e; (e = readdir(d));) {
        char link[PATH_MAX], target[PATH_MAX];
        ssize_t n;

        if (e->d_name[0] < '0' || e->d_name[0] > '9')
          continue;

        // Of the own process only the descriptors of the program (not those of the loader, nor the one of D).
        if (self(pid) && (atoi(e->d_name) == dirfd(d) || fcntl(atoi(e->d_name), F_GETFD) < 0))
          continue;

        total++;

        if (!fds || count >= room)
          continue;

        snprintf(link, sizeof link, "%s/%s", path, e->d_name);
        n = readlink(link, target, sizeof target - 1);
        target[n < 0 ? 0 : n] = 0;
        fds[count].proc_fd = atoi(e->d_name);
        fds[count].proc_fdtype = !strncmp(target, "socket:", 7) ? PROX_FDTYPE_SOCKET
                                 : !strncmp(target, "pipe:", 5) ? PROX_FDTYPE_PIPE
                                 : !strncmp(target, "anon_inode:", 11) ? PROX_FDTYPE_KQUEUE
                                                                        : PROX_FDTYPE_VNODE;
        count++;
      }

      closedir(d);
      return (fds ? count : total) * (int)sizeof(struct proc_fdinfo);
    }

    default:
      errno = EINVAL;
      return 0;
  }
}

int proc_listpids(uint32_t type, uint32_t typeinfo, void* buffer, int buffersize) {
  int* pids = malloc(MAXPIDS * sizeof *pids);
  int count, kept = 0, room = buffersize / (int)sizeof(int);
  int* out = buffer;

  if (!pids) {
    errno = ENOMEM;
    return -1;
  }
  count = host_pids(pids, MAXPIDS);

  for (int i = 0; i < count; i++) {
    int ppid = 0, pgrp = 0;
    unsigned uid = 0;

    switch (type) {
      case PROC_ALL_PIDS:
        break;
      case PROC_PGRP_ONLY:
        if (stat_fields(pids[i], &ppid, &pgrp) < 0 || (uint32_t)pgrp != typeinfo)
          continue;
        break;
      case PROC_PPID_ONLY:
        if (stat_fields(pids[i], &ppid, &pgrp) < 0 || (uint32_t)ppid != typeinfo)
          continue;
        break;
      case PROC_UID_ONLY:
      case PROC_RUID_ONLY:
        if (proc_owner(pids[i], &uid) < 0 || uid != typeinfo)
          continue;
        break;
      default:
        free(pids);
        errno = EINVAL;
        return -1;
    }

    if (out && kept < room)
      out[kept] = pids[i];
    kept++;
  }

  free(pids);
  if (out && kept > room)
    kept = room;
  return kept * (int)sizeof(int);
}

/* The three calls below return a number of processes, not of bytes as proc_listpids does. Without a buffer they
   return the number of all processes, whatever the filter. */
static int list_count(uint32_t type, uint32_t typeinfo, void* buffer, int buffersize) {
  int bytes;

  if (!buffer) {
    type = PROC_ALL_PIDS;
    buffersize = 0;
  } else if (buffersize < (int)sizeof(int)) {
    errno = ENOMEM;
    return 0;
  }
  bytes = proc_listpids(type, typeinfo, buffer, buffersize);
  return bytes < 0 ? bytes : bytes / (int)sizeof(int);
}

int proc_listallpids(void* buffer, int buffersize) {
  return list_count(PROC_ALL_PIDS, 0, buffer, buffersize);
}

int proc_listpgrppids(pid_t pgrp, void* buffer, int buffersize) {
  return list_count(PROC_PGRP_ONLY, (uint32_t)pgrp, buffer, buffersize);
}

int proc_listchildpids(pid_t ppid, void* buffer, int buffersize) {
  return list_count(PROC_PPID_ONLY, (uint32_t)ppid, buffer, buffersize);
}
#endif
