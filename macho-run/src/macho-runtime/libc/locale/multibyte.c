/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Conversion between multibyte characters and wchar_t. The C locale is Darwin's "NONE" encoding: every byte
   is a character of the value 0 to 255, and wcrtomb refuses everything above (single-byte code sets work the
   same way). A US-ASCII locale refuses the bytes above 127. A UTF-8 locale (locale.c) follows the rules of
   Unicode: no overlong forms, no surrogates, nothing above U+10FFFF (the lead bytes C0, C1 and F5 to FF are
   invalid), at most 4 bytes. An invalid sequence fails with EILSEQ, and a sequence that ends early
   returns (size_t)-2 and keeps its state. mbstate_t (128 bytes and a long long) holds struct mbs. */
#include <errno.h>
#include <stddef.h>
#include "mrun-locale.h"

typedef int wchar;
typedef struct {
  char opaque[128];
  long long align;
} mbstate_t_;

struct mbs {
  int need;             /* continuation bytes still to come */
  unsigned cp;          /* the code point so far */
  unsigned char lo, hi; /* the range of the next continuation byte */
};

int __mb_cur_max = 1;

int ___mb_cur_max_l(void* l) {
  return mrun_locale_ops ? mrun_mb_cur_max(mrun_locale_ops->ctype(l)) : 1;
}

int ___mb_cur_max(void) {
  return ___mb_cur_max_l(MRUN_CURRENT_LOCALE);
}

#define MRUN_WEOF (-1)
#define INVALID ((size_t)-1)
#define INCOMPLETE ((size_t)-2)

static struct mbs* state(mbstate_t_* ps, struct mbs* fallback) {
  return ps ? (struct mbs*)ps : fallback;
}

/* The code sets of Asia (MRUN_CT_EUC2 to MRUN_CT_BIG5), as macOS 26 does them: the wchar_t is the bytes of the
   character as a number, and a trail byte is checked as little as there. The state keeps the bytes so far in cp, their
   number in lo and the length of the character in hi (0: not known yet, for GB18030). */
static int cjk_kind(int kind) {
  return kind >= MRUN_CT_EUC2 && kind <= MRUN_CT_BIG5;
}

static size_t decode_cjk(wchar* pwc, const char* s, size_t n, struct mbs* st, int kind) {
  size_t i;

  for (i = 0; i < n; i++) {
    unsigned b = (unsigned char)s[i];

    if (!st->need) { /* the first byte */
      int total = 1;

      if (b < 0x80) {
        if (pwc)
          *pwc = (wchar)b;
        return b != 0;
      }
      switch (kind) {
        case MRUN_CT_EUC2:
          total = b >= 0xa1 ? 2 : 0;
          break;
        case MRUN_CT_EUCJP:
          total = b == 0x8e ? 2 : b == 0x8f ? 3 : b >= 0xa1 ? 2 : 0;
          break;
        case MRUN_CT_SJIS:
          total = (b >= 0x81 && b <= 0x9f) || (b >= 0xe0 && b <= 0xfc) ? 2 : 1;
          break;
        case MRUN_CT_GBK:
          total = b >= 0x81 && b <= 0xfe ? 2 : 1;
          break;
        case MRUN_CT_BIG5:
          total = b >= 0xa1 && b <= 0xfe ? 2 : 1;
          break;
        default: /* GB18030 */
          total = b >= 0x81 && b <= 0xfe ? -1 : 0;
          break;
      }
      if (!total) {
        errno = EILSEQ;
        return INVALID;
      }
      if (total == 1) {
        if (pwc)
          *pwc = (wchar)b;
        return 1;
      }
      st->need = 1;
      st->cp = b;
      st->lo = 1;
      st->hi = total > 0 ? (unsigned char)total : 0;
      continue;
    }

    /* a following byte */
    if (kind == MRUN_CT_SJIS || kind == MRUN_CT_GBK || kind == MRUN_CT_BIG5) {
      if (!b)
        goto bad;
    } else if (kind == MRUN_CT_GB18030) {
      if (st->lo == 1) {
        if ((b >= 0x40 && b <= 0x7e) || (b >= 0x80 && b <= 0xfe))
          st->hi = 2;
        else if (b >= 0x30 && b <= 0x39)
          st->hi = 4;
        else
          goto bad;
      } else if (st->lo == 2) {
        if (b < 0x81 || b > 0xfe)
          goto bad;
      } else if (b < 0x30 || b > 0x39) {
        goto bad;
      }
    }
    st->cp = st->cp << 8 | b;
    st->lo++;
    if (st->lo == st->hi) {
      unsigned cp = st->cp;

      st->need = 0;
      if (kind == MRUN_CT_GB18030 && st->hi == 4)
        cp &= 0x7fffffffu; /* the lead byte loses its top bit */
      if (pwc)
        *pwc = (wchar)cp;
      return i + 1;
    }
  }
  return INCOMPLETE;
bad:
  st->need = 0;
  errno = EILSEQ;
  return INVALID;
}

static size_t decode(wchar* pwc, const char* s, size_t n, struct mbs* st, int kind) {
  size_t i;
  int utf8 = kind == MRUN_CT_UTF8;

  if (cjk_kind(kind)) {
    if (!n && !st->need)
      return INCOMPLETE;
    return decode_cjk(pwc, s, n, st, kind);
  }

  if (!utf8) {
    if (!n)
      return INCOMPLETE;
    if (kind == MRUN_CT_ASCII && *s < 0) {
      errno = EILSEQ;
      return INVALID;
    }
    if (pwc)
      *pwc = (unsigned char)*s;
    return *s != 0;
  }
  for (i = 0; i < n; i++) {
    unsigned char b = (unsigned char)s[i];

    if (!st->need) {
      if (b < 0x80) {
        if (pwc)
          *pwc = b;
        return b != 0;
      }
      st->lo = 0x80;
      st->hi = 0xbf;
      if (b >= 0xc2 && b <= 0xdf) {
        st->need = 1;
        st->cp = b & 0x1f;
      } else if (b >= 0xe0 && b <= 0xef) {
        st->need = 2;
        st->cp = b & 0x0f;
        if (b == 0xe0)
          st->lo = 0xa0;
        if (b == 0xed)
          st->hi = 0x9f;
      } else if (b >= 0xf0 && b <= 0xf4) {
        st->need = 3;
        st->cp = b & 0x07;
        if (b == 0xf0)
          st->lo = 0x90;
        if (b == 0xf4)
          st->hi = 0x8f;
      } else {
        errno = EILSEQ;
        return INVALID;
      }
      continue;
    }
    if (b < st->lo || b > st->hi) {
      st->need = 0;
      errno = EILSEQ;
      return INVALID;
    }
    st->cp = st->cp << 6 | (b & 0x3f);
    st->lo = 0x80;
    st->hi = 0xbf;
    if (!--st->need) {
      if (pwc)
        *pwc = (wchar)st->cp;
      return i + 1;
    }
  }
  return INCOMPLETE;
}

/* The bytes of c in buf (at most 4), or INVALID. */
static size_t encode_cjk(char* buf, wchar c, int kind) {
  unsigned u = (unsigned)c;
  size_t k;

  if (c >= 0 && c < 0x80) {
    buf[0] = (char)c;
    return 1;
  }
  switch (kind) {
    case MRUN_CT_EUC2:
      k = u >= 0xa100 && u <= 0xffff ? 2 : 0;
      break;
    case MRUN_CT_EUCJP:
      k = (u >= 0x8e00 && u <= 0x8eff) || (u >= 0xa100 && u <= 0xffff) ? 2 : u >= 0x8f0000 && u <= 0x8fffff ? 3 : 0;
      break;
    case MRUN_CT_SJIS: /* signed: every negative value is one byte */
      k = c <= 0x100 ? 1 : 2;
      break;
    case MRUN_CT_GBK:
    case MRUN_CT_BIG5: /* bit 15 decides, the higher bits are dropped */
      k = u & 0x8000 ? 2 : 1;
      break;
    default: /* GB18030 */
      if (u >= 0x8100 && u <= 0xfefe && (u & 0xff) != 0x7f && ((u & 0xff) >= 0x40 && (u & 0xff) != 0xff))
        k = 2;
      else if ((u >> 24) >= 0x01 && (u >> 24) <= 0x7e && ((u >> 16) & 0xff) >= 0x30 && ((u >> 16) & 0xff) <= 0x39 &&
               ((u >> 8) & 0xff) >= 0x81 && ((u >> 8) & 0xff) <= 0xfe && (u & 0xff) >= 0x30 && (u & 0xff) <= 0x39)
        k = 4;
      else
        k = 0;
      break;
  }
  if (!k) {
    errno = EILSEQ;
    return INVALID;
  }
  for (size_t i = 0; i < k; i++)
    buf[i] = (char)(u >> (8 * (k - 1 - i)));
  if (k == 4)
    buf[0] = (char)(buf[0] | 0x80);
  return k;
}

static size_t encode(char* buf, wchar c, int kind) {
  int utf8 = kind == MRUN_CT_UTF8;

  if (cjk_kind(kind))
    return encode_cjk(buf, c, kind);

  if (!utf8) {
    if (c < 0 || c > (kind == MRUN_CT_ASCII ? 127 : 255)) {
      errno = EILSEQ;
      return INVALID;
    }
    buf[0] = (char)c;
    return 1;
  }
  if (c < 0 || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff)) {
    errno = EILSEQ;
    return INVALID;
  }
  if (c < 0x80) {
    buf[0] = (char)c;
    return 1;
  }
  if (c < 0x800) {
    buf[0] = (char)(0xc0 | c >> 6);
    buf[1] = (char)(0x80 | (c & 0x3f));
    return 2;
  }
  if (c < 0x10000) {
    buf[0] = (char)(0xe0 | c >> 12);
    buf[1] = (char)(0x80 | (c >> 6 & 0x3f));
    buf[2] = (char)(0x80 | (c & 0x3f));
    return 3;
  }
  buf[0] = (char)(0xf0 | c >> 18);
  buf[1] = (char)(0x80 | (c >> 12 & 0x3f));
  buf[2] = (char)(0x80 | (c >> 6 & 0x3f));
  buf[3] = (char)(0x80 | (c & 0x3f));
  return 4;
}

size_t mbrtowc_l(wchar* pwc, const char* s, size_t n, mbstate_t_* ps, void* l) {
  static struct mbs own;
  struct mbs* st = state(ps, &own);

  if (!s) {
    st->need = 0;
    return 0;
  }
  return decode(pwc, s, n, st, mrun_locale_ctype(l));
}

size_t mbrtowc(wchar* pwc, const char* s, size_t n, mbstate_t_* ps) {
  return mbrtowc_l(pwc, s, n, ps, MRUN_CURRENT_LOCALE);
}

size_t mbrlen_l(const char* s, size_t n, mbstate_t_* ps, void* l) {
  static struct mbs own;

  return mbrtowc_l(0, s, n, ps ? ps : (mbstate_t_*)&own, l);
}

size_t mbrlen(const char* s, size_t n, mbstate_t_* ps) {
  return mbrlen_l(s, n, ps, MRUN_CURRENT_LOCALE);
}

int mbsinit(const mbstate_t_* ps) {
  return !ps || !((const struct mbs*)ps)->need;
}

int mbtowc_l(wchar* pwc, const char* s, size_t n, void* l) {
  struct mbs st = {0, 0, 0, 0};
  size_t r;

  if (!s)
    return 0;
  r = decode(pwc, s, n, &st, mrun_locale_ctype(l));
  if (r == INCOMPLETE) {
    errno = EILSEQ;
    return -1;
  }
  return (int)r;
}

int mbtowc(wchar* pwc, const char* s, size_t n) {
  return mbtowc_l(pwc, s, n, MRUN_CURRENT_LOCALE);
}

int mblen_l(const char* s, size_t n, void* l) {
  return mbtowc_l(0, s, n, l);
}

int mblen(const char* s, size_t n) {
  return mbtowc_l(0, s, n, MRUN_CURRENT_LOCALE);
}

size_t wcrtomb_l(char* s, wchar c, mbstate_t_* ps, void* l) {
  char buf[4];
  size_t k;

  (void)ps;
  if (!s)
    return 1;
  k = encode(buf, c, mrun_locale_ctype(l));
  for (size_t i = 0; i < k && k != INVALID; i++)
    s[i] = buf[i];
  return k;
}

size_t wcrtomb(char* s, wchar c, mbstate_t_* ps) {
  return wcrtomb_l(s, c, ps, MRUN_CURRENT_LOCALE);
}

int wctomb_l(char* s, wchar c, void* l) {
  size_t k;

  if (!s)
    return 0;
  k = wcrtomb_l(s, c, 0, l);
  return k == INVALID ? -1 : (int)k;
}

int wctomb(char* s, wchar c) {
  return wctomb_l(s, c, MRUN_CURRENT_LOCALE);
}

int btowc_l(int c, void* l) {
  if (c == -1)
    return MRUN_WEOF;
  if (mrun_locale_ctype(l) == MRUN_CT_UTF8 || mrun_locale_ctype(l) == MRUN_CT_ASCII || cjk_kind(mrun_locale_ctype(l))) {
    struct mbs st = {0, 0, 0, 0};
    wchar wc;
    char b = (char)c;

    if (c < 0 || c > 255)
      return MRUN_WEOF;
    return mrun_locale_ctype(l) == MRUN_CT_UTF8 || mrun_locale_ctype(l) == MRUN_CT_ASCII ? (c < 0x80 ? c : MRUN_WEOF)
                                                                                      : decode(&wc, &b, 1, &st, mrun_locale_ctype(l)) == 1 ? wc : MRUN_WEOF;
  }
  return c >= 0 && c < 256 ? c : MRUN_WEOF;
}

int btowc(int c) {
  return btowc_l(c, MRUN_CURRENT_LOCALE);
}

int wctob_l(int c, void* l) {
  if (c < 0)
    return -1;
  if (cjk_kind(mrun_locale_ctype(l))) {
    char b[4];

    return encode(b, c, mrun_locale_ctype(l)) == 1 ? (unsigned char)b[0] : -1;
  }
  return c < (mrun_locale_ctype(l) == MRUN_CT_UTF8 || mrun_locale_ctype(l) == MRUN_CT_ASCII ? 0x80 : 256) ? c : -1;
}

int wctob(int c) {
  return wctob_l(c, MRUN_CURRENT_LOCALE);
}

/* At most nms bytes of *src into at most len wide characters. A NUL ends the conversion; it is stored and *src
   becomes NULL. With dst NULL only the length is computed. On an error *src points at the bad sequence. */
size_t mbsnrtowcs_l(wchar* dst, const char** src, size_t nms, size_t len, mbstate_t_* ps, void* l) {
  static struct mbs own;
  struct mbs* st = state(ps, &own);
  const char* s = *src;
  int kind = mrun_locale_ctype(l);
  size_t out = 0;

  while (!dst || out < len) {
    wchar wc;
    size_t r;

    if (!nms)
      break;
    r = decode(&wc, s, nms, st, kind);
    if (r == INVALID) {
      if (dst)
        *src = s;
      return INVALID;
    }
    if (r == INCOMPLETE) {
      s += nms;
      break;
    }
    if (!wc) {
      if (dst) {
        dst[out] = 0;
        *src = 0;
      }
      return out;
    }
    if (dst)
      dst[out] = wc;
    out++;
    s += r;
    nms -= r;
  }
  if (dst)
    *src = s;
  return out;
}

size_t mbsnrtowcs(wchar* dst, const char** src, size_t nms, size_t len, mbstate_t_* ps) {
  return mbsnrtowcs_l(dst, src, nms, len, ps, MRUN_CURRENT_LOCALE);
}

size_t mbsrtowcs_l(wchar* dst, const char** src, size_t len, mbstate_t_* ps, void* l) {
  return mbsnrtowcs_l(dst, src, (size_t)-1, len, ps, l);
}

size_t mbsrtowcs(wchar* dst, const char** src, size_t len, mbstate_t_* ps) {
  return mbsnrtowcs_l(dst, src, (size_t)-1, len, ps, MRUN_CURRENT_LOCALE);
}

size_t mbstowcs_l(wchar* dst, const char* s, size_t len, void* l) {
  struct mbs st = {0, 0, 0, 0};

  return mbsnrtowcs_l(dst, &s, (size_t)-1, len, (mbstate_t_*)&st, l);
}

size_t mbstowcs(wchar* dst, const char* s, size_t len) {
  return mbstowcs_l(dst, s, len, MRUN_CURRENT_LOCALE);
}

/* The wide string *src (at most nwc characters) into at most len bytes, without a character that does not fit
   whole. */
size_t wcsnrtombs_l(char* dst, const wchar** src, size_t nwc, size_t len, mbstate_t_* ps, void* l) {
  const wchar* s = *src;
  int kind = mrun_locale_ctype(l);
  size_t out = 0;

  (void)ps;
  for (; nwc; nwc--, s++) {
    char buf[4];
    size_t k = encode(buf, *s, kind);

    if (k == INVALID) {
      if (dst)
        *src = s;
      return INVALID;
    }
    if (dst && out + k > len)
      break;
    if (dst)
      for (size_t i = 0; i < k; i++)
        dst[out + i] = buf[i];
    if (!*s) {
      if (dst)
        *src = 0;
      return out;
    }
    out += k;
  }
  if (dst)
    *src = s;
  return out;
}

size_t wcsnrtombs(char* dst, const wchar** src, size_t nwc, size_t len, mbstate_t_* ps) {
  return wcsnrtombs_l(dst, src, nwc, len, ps, MRUN_CURRENT_LOCALE);
}

size_t wcsrtombs_l(char* dst, const wchar** src, size_t len, mbstate_t_* ps, void* l) {
  return wcsnrtombs_l(dst, src, (size_t)-1, len, ps, l);
}

size_t wcsrtombs(char* dst, const wchar** src, size_t len, mbstate_t_* ps) {
  return wcsnrtombs_l(dst, src, (size_t)-1, len, ps, MRUN_CURRENT_LOCALE);
}

size_t wcstombs_l(char* dst, const wchar* s, size_t len, void* l) {
  return wcsnrtombs_l(dst, &s, (size_t)-1, len, 0, l);
}

size_t wcstombs(char* dst, const wchar* s, size_t len) {
  return wcstombs_l(dst, s, len, MRUN_CURRENT_LOCALE);
}
