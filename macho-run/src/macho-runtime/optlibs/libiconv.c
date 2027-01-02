/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* libiconv.2.dylib: the iconv of the runtime's libc (libc/locale/iconv.c, included here) and the other functions that
   Apple's libiconv declares in iconv.h, localcharset.h and libcharset.h. */
#include "iconv.c"

#include <langinfo.h>
#include <stdbool.h>

/* iconv.h cannot be included: its prototypes use iconv_t where iconv.c has void*. The types and iconvctl requests
   are those of the header. */
typedef struct {
  void* spaceholder[64];
} iconv_allocation_t;
enum {
  ICONV_TRIVIALP,
  ICONV_GET_TRANSLITERATE,
  ICONV_SET_TRANSLITERATE,
  ICONV_GET_DISCARD_ILSEQ,
  ICONV_SET_DISCARD_ILSEQ
};

#define COUNT(a) (sizeof(a) / sizeof *(a))

/* The index in names[] of a name, or -1. */
static int find_name(const char* n) {
  for (size_t i = 0; i < COUNT(names); i++) {
    size_t k = 0;

    while (names[i].name[k] && upper((unsigned char)n[k]) == names[i].name[k])
      k++;
    if (!names[i].name[k] && !n[k])
      return (int)i;
  }
  return -1;
}

/* iconv_canonicalize and iconvlist give the first name of an encoding in names[]; the others are aliases. */
static const char* canonical_of(int i) {
  int k = 0;

  while (names[k].enc != names[i].enc)
    k++;
  return names[k].name;
}

const char* iconv_canonicalize(const char* name) {
  int i = find_name(name);

  return i < 0 ? name : canonical_of(i);
}

void libiconvlist(int (*do_one)(unsigned int, const char* const*, void*), void* data) {
  for (size_t c = 0; c < COUNT(names); c++) {
    const char* list[COUNT(names)];
    unsigned int n = 0;

    if (canonical_of((int)c) != names[c].name)
      continue;
    for (size_t i = c; i < COUNT(names); i++)
      if (names[i].enc == names[c].enc)
        list[n++] = names[i].name;
    if (do_one(n, list, data))
      return;
  }
}

void iconvlist(int (*do_one)(unsigned int, const char* const*, void*), void* data) {
  libiconvlist(do_one, data);
}

int libiconvctl(void* h, int request, void* arg) {
  struct cd* cd = h;

  if (!cd || cd == (void*)-1) {
    errno = EBADF;
    return -1;
  }
  switch (request) {
    case ICONV_TRIVIALP:
      *(int*)arg = cd->from == cd->to;
      return 0;
    case ICONV_GET_TRANSLITERATE:
      *(int*)arg = cd->translit;
      return 0;
    case ICONV_SET_TRANSLITERATE:
      cd->translit = *(const int*)arg != 0;
      return 0;
    case ICONV_GET_DISCARD_ILSEQ:
      *(int*)arg = cd->ignore;
      return 0;
    case ICONV_SET_DISCARD_ILSEQ:
      cd->ignore = *(const int*)arg != 0;
      return 0;
  }
  errno = EINVAL; /* hooks and fallbacks */
  return -1;
}

int iconvctl(void* cd, int request, void* arg) {
  return libiconvctl(cd, request, arg);
}

/* The descriptor lives in the caller's memory and needs no iconv_close. */
int iconv_open_into(const char* to, const char* from, iconv_allocation_t* room) {
  struct cd* cd = (struct cd*)room;
  int t = 0, f = 0, skip1 = 0, skip2 = 0, fe, te;

  _Static_assert(sizeof(struct cd) <= sizeof(iconv_allocation_t), "descriptor too large");
  fe = parse(from, &skip1, &skip2);
  te = parse(to, &t, &f);
  if (fe < 0 || te < 0) {
    errno = EINVAL;
    return -1;
  }
  memset(cd, 0, sizeof *cd);
  cd->from = fe;
  cd->to = te;
  cd->translit = t;
  cd->ignore = f;
  return 0;
}

size_t __iconv(void* cd, char** in, size_t* inleft, char** out, size_t* outleft, __uint32_t flags, size_t* invalids) {
  size_t r = libiconv(cd, in, inleft, out, outleft);

  (void)flags;
  if (invalids)
    *invalids = r == (size_t)-1 ? 0 : r;
  return r;
}

void __iconv_free_list(char** list, size_t n) {
  for (size_t i = 0; i < n; i++)
    free(list[i]);
  free(list);
}

int __iconv_get_list(char*** out, size_t* count, bool paired) {
  char** list = calloc(COUNT(names), sizeof *list);
  size_t n = 0;

  if (!list)
    return -1;
  for (size_t i = 0; i < COUNT(names); i++) {
    const char* a = paired ? canonical_of((int)i) : "";
    size_t len = strlen(a) + strlen(names[i].name) + 2;
    char* s = malloc(len);

    if (!s) {
      __iconv_free_list(list, n);
      return -1;
    }
    /* Paired entries are "canonical/alias". */
    strcpy(s, a);
    if (paired)
      strcat(s, "/");
    strcat(s, names[i].name);
    list[n++] = s;
  }
  *out = list;
  *count = n;
  return 0;
}

const char* locale_charset(void) {
  const char* c = nl_langinfo(CODESET);

  return *c ? c : "US-ASCII";
}

/* There are no data files to relocate. */
void libiconv_set_relocation_prefix(const char* orig, const char* cur) {
  (void)orig;
  (void)cur;
}

void libcharset_set_relocation_prefix(const char* orig, const char* cur) {
  (void)orig;
  (void)cur;
}
