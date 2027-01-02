/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* syslog(3). macOS sends the messages to the unified system log, which a program does not see; here they are
   dropped. With LOG_PERROR a copy goes to stderr in the form of macOS 26:
   "Dec 23 01:51:17  ident[pid] <Error>: message", later lines of a message indented with a tab. */
#define _DARWIN_C_SOURCE
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syslog.h>
#include <time.h>
#include <unistd.h>

void mrun_vsyslog(int priority, const char* format, va_list ap);

static const char* ident;
static int options;
static int mask = 0xff;

void openlog(const char* name, int option, int facility) {
  (void)facility;
  ident = name;
  options = option;
}

void closelog(void) {
  ident = 0;
  options = 0;
}

int setlogmask(int m) {
  int old = mask;
  if (m)
    mask = m;
  return old;
}

/* format with %m replaced by the text of error, for vsnprintf. */
static char* expand_error(const char* format, int error) {
  const char* text = strerror(error);
  size_t n = strlen(format) + 1;
  for (const char* p = format; *p; p++)
    if (*p == '%' && p[1])
      n += *++p == 'm' ? 2 * strlen(text) : 0;
  char* out = malloc(n);
  if (!out)
    return 0;
  char* o = out;
  for (const char* p = format; *p; p++) {
    if (*p != '%' || !p[1]) {
      *o++ = *p;
    } else if (*++p == 'm') {
      for (const char* t = text; *t; t++) {
        if (*t == '%')
          *o++ = '%';
        *o++ = *t;
      }
    } else {
      *o++ = '%';
      *o++ = *p;
    }
  }
  *o = 0;
  return out;
}

void mrun_vsyslog(int priority, const char* format, va_list ap) {
  static const char* const names[8] = {"Emergency", "Alert", "Critical", "Error", "Warning", "Notice", "Info", "Debug"};
  int error = errno;
  int level = priority & LOG_PRIMASK;
  if (!(mask & LOG_MASK(level)) || !(options & LOG_PERROR))
    return;
  char* f = expand_error(format, error);
  char* message = 0;
  if (f && vasprintf(&message, f, ap) >= 0) {
    size_t n = strlen(message);
    while (n && message[n - 1] == '\n')
      message[--n] = 0;
    char stamp[32];
    struct tm tm;
    time_t now = time(0);
    stamp[strftime(stamp, sizeof stamp, "%b %e %T", localtime_r(&now, &tm))] = 0;
    flockfile(stderr);
    fprintf(stderr, "%s  %s[%d] <%s>: ", stamp, ident ? ident : getprogname(), (int)getpid(), names[level]);
    for (const char* p = message; *p; p++) {
      fputc(*p, stderr);
      if (*p == '\n')
        fputc('\t', stderr);
    }
    fputc('\n', stderr);
    funlockfile(stderr);
    free(message);
  }
  free(f);
  errno = error;
}

void vsyslog(int priority, const char* format, va_list ap) {
  mrun_vsyslog(priority, format, ap);
}

void mrun_syslog(int priority, const char* format, ...) __asm__("_syslog");
void mrun_syslog_extsn(int priority, const char* format, ...) __asm__("_syslog$DARWIN_EXTSN");

void mrun_syslog(int priority, const char* format, ...) {
  va_list ap;
  va_start(ap, format);
  mrun_vsyslog(priority, format, ap);
  va_end(ap);
}

void mrun_syslog_extsn(int priority, const char* format, ...) {
  va_list ap;
  va_start(ap, format);
  mrun_vsyslog(priority, format, ap);
  va_end(ap);
}
