
// Selected LLVM Support services. Process calls live in process.c.
#include <sys/resource.h>
#include <sys/utsname.h>
#include <sys/time.h>
#include <unistd.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <fcntl.h>
#include <dlfcn.h>
#include <stdio.h>

void _Exit(int status) {
  _exit(status);
}

char* strdup(const char* s) {
  size_t n = strlen(s) + 1;
  char* p = malloc(n);
  return p ? memcpy(p, s, n) : NULL;
}

/* Mac Catalyst programs import it; LLVM's timer then reports 0. */
int proc_pid_rusage(int pid, int flavor, void* buffer) {
  (void)pid;
  (void)flavor;
  (void)buffer;
  errno = ENOSYS;
  return -1;
}

int backtrace(void** p, int n) {
  (void)p;
  (void)n;
  return 0;
}

/* The format of Darwin's libc: index, image, address, then symbol and offset (the image base and the offset
   from it when the symbol is unknown). */
char** backtrace_symbols(void* const* frames, int n) {
  size_t total = (size_t)(n > 0 ? n : 0) * sizeof(char*), used = total;
  char** out;
  char line[512];
  int i;

  for (int pass = 0; pass < 2; pass++) {
    if (pass == 1) {
      if (!(out = malloc(total ? total : 1)))
        return NULL;
      used = (size_t)n * sizeof(char*);
    }

    for (i = 0; i < n; i++) {
      Dl_info info;
      const char* image = "???";
      unsigned long addr = (unsigned long)frames[i];
      int len;

      if (dladdr(frames[i], &info) && info.dli_fname) {
        image = strrchr(info.dli_fname, '/') ? strrchr(info.dli_fname, '/') + 1 : info.dli_fname;

        if (info.dli_sname)
          len = snprintf(line, sizeof line, "%-4d%-35s 0x%0*lx %s + %lu", i, image, (int)(2 * sizeof(void*)), addr,
                         info.dli_sname, addr - (unsigned long)info.dli_saddr);
        else
          len = snprintf(line, sizeof line, "%-4d%-35s 0x%0*lx 0x%lx + %lu", i, image, (int)(2 * sizeof(void*)), addr,
                         (unsigned long)info.dli_fbase, addr - (unsigned long)info.dli_fbase);
      } else {
        len = snprintf(line, sizeof line, "%-4d%-35s 0x%0*lx", i, image, (int)(2 * sizeof(void*)), addr);
      }

      if (len >= (int)sizeof line)
        len = (int)sizeof line - 1;

      if (pass == 0) {
        total += (size_t)len + 1;
      } else {
        out[i] = (char*)out + used;
        memcpy(out[i], line, (size_t)len + 1);
        used += (size_t)len + 1;
      }
    }
  }

  return out;
}

void backtrace_symbols_fd(void* const* frames, int n, int fd) {
  char** lines = backtrace_symbols(frames, n);

  if (!lines)
    return;

  for (int i = 0; i < n; i++) {
    write(fd, lines[i], strlen(lines[i]));
    write(fd, "\n", 1);
  }

  free(lines);
}

int task_get_exception_ports(void) {
  return 5;
}

int task_set_exception_ports(void) {
  return 5;
}

#include <stdarg.h>
#include <stdint.h>
#include <sys/mman.h>
#include <sys/syslimits.h>
extern int emu_info(uintptr_t, void*, unsigned);

int _NSGetExecutablePath(char* buf, uint32_t* size) {
  char path[PATH_MAX];

  if (emu_info(0, path, 7))
    return -1;
  size_t need = strlen(path) + 1;

  if (*size < need || !buf) {
    *size = need;
    return -1;
  }

  memcpy(buf, path, need);
  return 0;
}

int posix_madvise(void* p, size_t n, int advice) {
  (void)p;
  (void)n;
  (void)advice;
  return 0;
}
