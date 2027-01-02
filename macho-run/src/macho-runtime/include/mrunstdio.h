/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Internals of the stdio layer (libc/stdio/stdio.c, libc/stdio/stdio-extra.c). A FILE is the structure of the SDK, so that
   the inline getc and putc of <stdio.h> work on it. The part of a stream that the SDK's structure has no room
   for hangs off FILE._extra. */
#include <stdio.h>

struct mrun_fx {
  volatile int lk; /* the lock of flockfile (mrun_lock) */
  volatile unsigned long owner; /* mrun_tself of the thread that holds it, 0 if none */
  int depth;
  unsigned char* up; /* FILE._p, saved while pushed back characters are read (FILE._ur counts the rest) */
  int pid; /* popen: the child */
  int append; /* the descriptor lacks O_APPEND: seek to the end before each write */
  int is_std;
  int orient;           /* fwide: 1 wide, -1 byte, 0 not set */
  unsigned mbs[4];      /* the multibyte state of wide input */
  int* wline;           /* the line of fgetwln */
  size_t wline_size;    /* its elements */
  struct mrun_fx* next; /* all streams, for fflush(NULL) and exit */
  int refs;             /* the threads that are at this stream in a walk over the list */
  int closed;           /* the last of them removes and frees the stream */
  FILE* fp;
};

struct mrun_file {
  FILE f;
  struct mrun_fx x;
};

#define MRUN_FX(fp) ((struct mrun_fx*)(fp)->_extra)

/* The first operation on a stream sets its orientation, unless fwide has. */
#define MRUN_ORIENT(fp, o) (MRUN_FX(fp)->orient ? (void)0 : (void)(MRUN_FX(fp)->orient = (o)))

/* A new stream with the flags and the descriptor operations of an open descriptor, or NULL (ENOMEM). */
FILE* mrun_stdio_new(int fd, int sflags, int oflags);
/* A new stream without operations: the caller sets _cookie and the operations. */
FILE* mrun_stdio_alloc(void);
void mrun_stdio_discard(FILE* fp); /* a stream from mrun_stdio_alloc that was not used */
/* The oflags of open for a mode string of fopen and the stream flags (__SRD, __SWR, __SRW); 0, or -1 with EINVAL. */
int mrun_stdio_mode(const char* mode, int* oflags, int* sflags);
int __srefill(FILE* fp); /* with the stream locked; 0 if _r > 0 now, else EOF */
/* The descriptors of the streams that popen made, up to max of them; returns how many. */
int mrun_stdio_popen_fds(int* fds, int max);
