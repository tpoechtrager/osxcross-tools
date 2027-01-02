/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* execinfo.h: backtrace, backtrace_symbols and backtrace_symbols_fd, as in libSystem of macOS 26. */
#include <dlfcn.h>
#include <mrun-ptrauth.h>
#include <execinfo.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* The frame pointer chain of Darwin: [fp] is the caller's frame pointer, [fp + 1 word] the return address. The
   first address is the return address of the call of backtrace. The walk ends at the first frame pointer that is
   zero, unaligned or not above the previous one, or when a frame is more than 16 MB away. */
int backtrace(void** buffer, int size) {
  void** fp = __builtin_frame_address(0);
  int n = 0;

  while (n < size && fp && ((uintptr_t)fp & (sizeof(void*) - 1)) == 0) {
    void* ret = MRUN_RETURN_ADDRESS(fp[1]);
    void** next = fp[0];

    if (!ret)
      break;

    buffer[n++] = ret;

    if (next <= fp || (uintptr_t)next - (uintptr_t)fp > (16u << 20))
      break;
    fp = next;
  }

  return n;
}

/* "0   prog                                0x0000000100003f40 main + 32": the index, the image file name (not the
   directory) and the address, then the symbol and the offset from it. An image without a symbol at the address
   shows its own name and the offset from its start; an address in no image shows "???" and "0x0". */
static int format_frame(char* out, size_t cap, int index, void* addr) {
  Dl_info info;
  const char* image = "???";
  const char* symbol;
  char zero[] = "0x0";
  uintptr_t offset = (uintptr_t)addr;

  if (dladdr(addr, &info)) {
    image = info.dli_fname ? strrchr(info.dli_fname, '/') ? strrchr(info.dli_fname, '/') + 1 : info.dli_fname : "???";

    if (info.dli_sname) {
      symbol = info.dli_sname;
      offset = (uintptr_t)addr - (uintptr_t)info.dli_saddr;
    } else {
      symbol = image;
      offset = (uintptr_t)addr - (uintptr_t)info.dli_fbase;
    }
  } else {
    symbol = zero;
  }

  return snprintf(out, cap, "%-4d%-35s 0x%0*lx %s + %lu", index, image, (int)(sizeof(void*) * 2), (unsigned long)addr, symbol,
                  (unsigned long)offset);
}

/* One block that free() releases: the array of pointers, then the strings. */
char** backtrace_symbols(void* const* buffer, int size) {
  if (size < 0)
    return NULL;

  size_t total = (size_t)size * sizeof(char*);

  for (int i = 0; i < size; i++)
    total += (size_t)format_frame(NULL, 0, i, buffer[i]) + 1;

  char** result = malloc(total ? total : 1);

  if (!result)
    return NULL;

  char* p = (char*)(result + size);

  for (int i = 0; i < size; i++) {
    result[i] = p;
    p += format_frame(p, total - (size_t)(p - (char*)result), i, buffer[i]) + 1;
  }

  return result;
}

void backtrace_symbols_fd(void* const* buffer, int size, int fd) {
  for (int i = 0; i < size; i++) {
    char line[512];
    int n = format_frame(line, sizeof line - 1, i, buffer[i]);

    if (n >= (int)sizeof line - 1)
      n = (int)sizeof line - 2;
    line[n++] = '\n';
    write(fd, line, (size_t)n);
  }
}
