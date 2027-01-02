/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* What the musl files and darwin.c share. regex_t, regoff_t, the flags and the error numbers are those of the
   SDK's <regex.h>: regex_t.re_g points to the automaton. */
#include <regex.h>
#include <stddef.h>
#include <wchar.h>

/* The <regex.h> of old SDKs does not have the extensions. */
#ifndef REG_STARTEND
#define REG_STARTEND 4
#endif
#ifndef REG_NOSPEC
#define REG_NOSPEC 020
#endif
#ifndef REG_PEND
#define REG_PEND 040
#endif
#ifndef REG_ENHANCED
#define REG_ENHANCED 0400
#endif
#ifndef REG_MINIMAL
#define REG_MINIMAL 0100
#endif
#ifndef REG_INVARG
#define REG_EMPTY 14
#define REG_ASSERT 15
#define REG_INVARG 16
#define REG_ILLSEQ 17
#endif
#ifndef REG_ATOI
#define REG_ATOI 255
#define REG_ITOA 0400
#endif

/* The limits of Darwin's <limits.h>, which -ffreestanding leaves out. */
#ifndef RE_DUP_MAX
#define RE_DUP_MAX 255
#endif
#ifndef CHARCLASS_NAME_MAX
#define CHARCLASS_NAME_MAX 14
#endif

#define REGEX_MAGIC 0xf265 /* re_magic of a compiled expression, as on macOS */

/* The text to match. */
struct regex_input {
  const char* bytes;    /* in the encoding of the locale, or */
  const wchar_t* wide;  /* wide characters */
  long long len;        /* in bytes or wide characters; -1: up to the NUL */
  long long base;       /* added to the offsets of a match */
};

int freelocale(void* locale);

int __tre_compile(regex_t* preg, const char* pattern, const char* end, int cflags, int wide);
int __tre_match(const regex_t* preg, const struct regex_input* in, size_t nmatch, regmatch_t pmatch[], int eflags);
/* Reads a character of a pattern that regwcomp passes on; returns its length. */
int __tre_wide_char(const char* s, wchar_t* wc);
