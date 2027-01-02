/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* iconv with the libiconv interface of Darwin (iconv_open, iconv, iconv_close, and the libiconv_* names of the
   GNU library that libstdc++ links): the Unicode forms, UTF-8-MAC, ASCII, the single byte code sets of ISO 8859, Windows,
   KOI8, DOS and MacRoman, the Japanese, Chinese and Korean code sets, ISO-2022-JP and -KR and UTF-7. The names
   are not case sensitive. It behaves as macOS 26, whose iconv converts some characters to similar ones even
   without a suffix. A suffix //TRANSLIT also writes a replacement in ASCII, such as "a for U+00E4 or EUR for the
   euro sign, and //IGNORE skips invalid input and unencodable characters.
   As on macOS 26, "UTF-16" and "UTF-32" write a byte order mark and big endian, read a byte order mark and
   assume big endian without one; "UCS-2" and "UCS-4" are big endian without a mark. WCHAR_T and the -INTERNAL
   names are little endian, the -SWAPPED names big endian.
   UTF-8-MAC is UTF-8 in the decomposed form of HFS+ file names: characters are decomposed as Unicode 3.2 does,
   without reordering combining marks and except for U+2000-U+2FFF, U+F900-U+FAFF and U+2F800-U+2FAFF, and
   composed again from adjacent pairs, within one call. As on macOS 27, U+FEFF and U+FFFE become '?' on the way
   to UTF-8-MAC. macOS 27 truncates the characters above U+FFFF to 16 bits on the way to UTF-8-MAC and rejects
   them on the way back; this iconv converts them. */
#include <errno.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "iconv-codes.h"
#include "utf8mac-tables.h"

int _libiconv_version = 0x010B;

/* The first name of each encoding is its canonical one. */
static const struct {
  const char* name;
  int enc;
} names[] = {
  {"UTF-8", UTF8}, {"UTF8", UTF8},
  {"", UTF8}, {"CHAR", UTF8}, /* UTF-8 in every locale */
  {"UTF-8-MAC", UTF8MAC},     /* macOS has no other spelling */
  {"UTF-16", UTF16}, {"UTF16", UTF16}, {"UNICODE", UTF16},
  {"UCS-2", UTF16BE}, {"UCS-2BE", UTF16BE}, {"UTF-16BE", UTF16BE}, {"UTF16BE", UTF16BE}, {"CSUNICODE", UTF16BE},
  {"CSUNICODE11", UTF16BE}, {"ISO-10646-UCS-2", UTF16BE}, {"UNICODE-1-1", UTF16BE}, {"UNICODEBIG", UTF16BE},
  {"UTF-16LE", UTF16LE}, {"UTF16LE", UTF16LE}, {"UCS-2LE", UTF16LE}, {"UNICODELITTLE", UTF16LE},
  {"UTF-32", UTF32}, {"UTF32", UTF32},
  {"UCS-4", UTF32BE}, {"UCS-4BE", UTF32BE}, {"UTF-32BE", UTF32BE}, {"UTF32BE", UTF32BE}, {"CSUCS4", UTF32BE},
  {"ISO-10646-UCS-4", UTF32BE},
  {"UTF-32LE", UTF32LE}, {"UTF32LE", UTF32LE}, {"UCS-4LE", UTF32LE}, {"WCHAR_T", UTF32LE},
  {"UCS-2-INTERNAL", UTF16LE}, {"UTF-16-INTERNAL", UTF16LE}, {"UCS-2-SWAPPED", UTF16BE},
  {"UTF-16-SWAPPED", UTF16BE}, {"UCS-4-INTERNAL", UTF32LE}, {"UTF-32-INTERNAL", UTF32LE},
  {"UCS-4-SWAPPED", UTF32BE}, {"UTF-32-SWAPPED", UTF32BE},
  {"US-ASCII", ASCII}, {"ASCII", ASCII}, {"ANSI_X3.4-1968", ASCII}, {"ANSI_X3.4-1986", ASCII}, {"646", ASCII},
  {"CP367", ASCII}, {"CSASCII", ASCII}, {"IBM367", ASCII}, {"ISO-IR-6", ASCII}, {"ISO_646.IRV:1991", ASCII},
  {"ISO646-US", ASCII}, {"US", ASCII},
  {"UTF-7", UTF7}, {"UTF7", UTF7}, {"CSUNICODE11UTF7", UTF7}, {"UNICODE-1-1-UTF-7", UTF7},
  {"ISO-8859-1", TABLE(ISO_8859_1)}, {"ISO_8859-1", TABLE(ISO_8859_1)}, {"ISO8859-1", TABLE(ISO_8859_1)},
  {"LATIN1", TABLE(ISO_8859_1)}, {"L1", TABLE(ISO_8859_1)}, {"CP819", TABLE(ISO_8859_1)},
  {"CSISOLATIN1", TABLE(ISO_8859_1)}, {"IBM819", TABLE(ISO_8859_1)}, {"ISO-IR-100", TABLE(ISO_8859_1)},
  {"ISO_8859-1:1987", TABLE(ISO_8859_1)},
  {"ISO-8859-2", TABLE(ISO_8859_2)}, {"CP912", TABLE(ISO_8859_2)}, {"CSISOLATIN2", TABLE(ISO_8859_2)},
  {"IBM912", TABLE(ISO_8859_2)}, {"ISO-IR-101", TABLE(ISO_8859_2)}, {"ISO8859-2", TABLE(ISO_8859_2)},
  {"ISO_8859-2", TABLE(ISO_8859_2)}, {"ISO_8859-2:1987", TABLE(ISO_8859_2)}, {"L2", TABLE(ISO_8859_2)},
  {"LATIN2", TABLE(ISO_8859_2)},
  {"ISO-8859-3", TABLE(ISO_8859_3)}, {"CP913", TABLE(ISO_8859_3)}, {"CSISOLATIN3", TABLE(ISO_8859_3)},
  {"IBM913", TABLE(ISO_8859_3)}, {"ISO-IR-109", TABLE(ISO_8859_3)}, {"ISO8859-3", TABLE(ISO_8859_3)},
  {"ISO_8859-3", TABLE(ISO_8859_3)}, {"ISO_8859-3:1988", TABLE(ISO_8859_3)}, {"L3", TABLE(ISO_8859_3)},
  {"LATIN3", TABLE(ISO_8859_3)},
  {"ISO-8859-4", TABLE(ISO_8859_4)}, {"CP914", TABLE(ISO_8859_4)}, {"CSISOLATIN4", TABLE(ISO_8859_4)},
  {"IBM914", TABLE(ISO_8859_4)}, {"ISO-IR-110", TABLE(ISO_8859_4)}, {"ISO8859-4", TABLE(ISO_8859_4)},
  {"ISO_8859-4", TABLE(ISO_8859_4)}, {"ISO_8859-4:1988", TABLE(ISO_8859_4)}, {"L4", TABLE(ISO_8859_4)},
  {"LATIN4", TABLE(ISO_8859_4)},
  {"ISO-8859-5", TABLE(ISO_8859_5)}, {"CP915", TABLE(ISO_8859_5)}, {"CSISOLATINCYRILLIC", TABLE(ISO_8859_5)},
  {"CYRILLIC", TABLE(ISO_8859_5)}, {"IBM915", TABLE(ISO_8859_5)}, {"ISO-IR-144", TABLE(ISO_8859_5)},
  {"ISO8859-5", TABLE(ISO_8859_5)}, {"ISO_8859-5", TABLE(ISO_8859_5)}, {"ISO_8859-5:1988", TABLE(ISO_8859_5)},
  {"ISO-8859-6", TABLE(ISO_8859_6)}, {"ARABIC", TABLE(ISO_8859_6)}, {"ASMO-708", TABLE(ISO_8859_6)},
  {"CP1089", TABLE(ISO_8859_6)}, {"CSISOLATINARABIC", TABLE(ISO_8859_6)}, {"ECMA-114", TABLE(ISO_8859_6)},
  {"IBM1089", TABLE(ISO_8859_6)}, {"ISO-IR-127", TABLE(ISO_8859_6)}, {"ISO8859-6", TABLE(ISO_8859_6)},
  {"ISO_8859-6", TABLE(ISO_8859_6)}, {"ISO_8859-6:1987", TABLE(ISO_8859_6)},
  {"ISO-8859-7", TABLE(ISO_8859_7)}, {"CP813", TABLE(ISO_8859_7)}, {"CSISOLATINGREEK", TABLE(ISO_8859_7)},
  {"ECMA-118", TABLE(ISO_8859_7)}, {"ELOT_928", TABLE(ISO_8859_7)}, {"GREEK", TABLE(ISO_8859_7)},
  {"GREEK8", TABLE(ISO_8859_7)}, {"IBM813", TABLE(ISO_8859_7)}, {"ISO-IR-126", TABLE(ISO_8859_7)},
  {"ISO8859-7", TABLE(ISO_8859_7)}, {"ISO_8859-7", TABLE(ISO_8859_7)}, {"ISO_8859-7:1987", TABLE(ISO_8859_7)},
  {"ISO_8859-7:2003", TABLE(ISO_8859_7)},
  {"ISO-8859-8", TABLE(ISO_8859_8)}, {"CP916", TABLE(ISO_8859_8)}, {"CSISOLATINHEBREW", TABLE(ISO_8859_8)},
  {"HEBREW", TABLE(ISO_8859_8)}, {"IBM916", TABLE(ISO_8859_8)}, {"ISO-IR-138", TABLE(ISO_8859_8)},
  {"ISO8859-8", TABLE(ISO_8859_8)}, {"ISO_8859-8", TABLE(ISO_8859_8)}, {"ISO_8859-8:1988", TABLE(ISO_8859_8)},
  {"ISO-8859-9", TABLE(ISO_8859_9)}, {"CP920", TABLE(ISO_8859_9)}, {"CSISOLATIN5", TABLE(ISO_8859_9)},
  {"IBM920", TABLE(ISO_8859_9)}, {"ISO-IR-148", TABLE(ISO_8859_9)}, {"ISO8859-9", TABLE(ISO_8859_9)},
  {"ISO_8859-9", TABLE(ISO_8859_9)}, {"ISO_8859-9:1989", TABLE(ISO_8859_9)}, {"L5", TABLE(ISO_8859_9)},
  {"LATIN5", TABLE(ISO_8859_9)},
  {"ISO-8859-10", TABLE(ISO_8859_10)}, {"CSISOLATIN6", TABLE(ISO_8859_10)}, {"ISO-IR-157", TABLE(ISO_8859_10)},
  {"ISO8859-10", TABLE(ISO_8859_10)}, {"ISO_8859-10", TABLE(ISO_8859_10)}, {"ISO_8859-10:1992", TABLE(ISO_8859_10)},
  {"L6", TABLE(ISO_8859_10)}, {"LATIN6", TABLE(ISO_8859_10)},
  {"ISO-8859-11", TABLE(ISO_8859_11)}, {"ISO-IR-166", TABLE(ISO_8859_11)}, {"ISO8859-11", TABLE(ISO_8859_11)},
  {"ISO_8859-11", TABLE(ISO_8859_11)}, {"TIS-620", TABLE(ISO_8859_11)}, {"TIS.2533-1", TABLE(ISO_8859_11)},
  {"TIS620", TABLE(ISO_8859_11)}, {"TIS620-0", TABLE(ISO_8859_11)}, {"TIS620.2529-1", TABLE(ISO_8859_11)},
  {"TIS620.2533-0", TABLE(ISO_8859_11)}, {"TIS620.2533-1", TABLE(ISO_8859_11)},
  {"ISO-8859-13", TABLE(ISO_8859_13)}, {"ISO-IR-179", TABLE(ISO_8859_13)}, {"ISO8859-13", TABLE(ISO_8859_13)},
  {"ISO_8859-13", TABLE(ISO_8859_13)}, {"ISO_8859-13:1998", TABLE(ISO_8859_13)}, {"L7", TABLE(ISO_8859_13)},
  {"LATIN7", TABLE(ISO_8859_13)},
  {"ISO-8859-14", TABLE(ISO_8859_14)}, {"ISO-CELTIC", TABLE(ISO_8859_14)}, {"ISO-IR-199", TABLE(ISO_8859_14)},
  {"ISO8859-14", TABLE(ISO_8859_14)}, {"ISO_8859-14", TABLE(ISO_8859_14)}, {"ISO_8859-14:1998", TABLE(ISO_8859_14)},
  {"L8", TABLE(ISO_8859_14)}, {"LATIN8", TABLE(ISO_8859_14)},
  {"ISO-8859-15", TABLE(ISO_8859_15)}, {"CP923", TABLE(ISO_8859_15)}, {"IBM923", TABLE(ISO_8859_15)},
  {"ISO-IR-203", TABLE(ISO_8859_15)}, {"ISO8859-15", TABLE(ISO_8859_15)}, {"ISO_8859-15", TABLE(ISO_8859_15)},
  {"ISO_8859-15:1998", TABLE(ISO_8859_15)}, {"L9", TABLE(ISO_8859_15)}, {"LATIN-9", TABLE(ISO_8859_15)},
  {"LATIN9", TABLE(ISO_8859_15)},
  {"ISO-8859-16", TABLE(ISO_8859_16)}, {"ISO-IR-226", TABLE(ISO_8859_16)}, {"ISO8859-16", TABLE(ISO_8859_16)},
  {"ISO_8859-16", TABLE(ISO_8859_16)}, {"ISO_8859-16:2001", TABLE(ISO_8859_16)}, {"L10", TABLE(ISO_8859_16)},
  {"LATIN10", TABLE(ISO_8859_16)},
  {"WINDOWS-1250", TABLE(CP1250)}, {"CP1250", TABLE(CP1250)}, {"1250", TABLE(CP1250)}, {"MSCP1250", TABLE(CP1250)},
  {"MS-EE", TABLE(CP1250)},
  {"WINDOWS-1251", TABLE(CP1251)}, {"CP1251", TABLE(CP1251)}, {"1251", TABLE(CP1251)}, {"MSCP1251", TABLE(CP1251)},
  {"MS-CYRL", TABLE(CP1251)},
  {"WINDOWS-1252", TABLE(CP1252)}, {"CP1252", TABLE(CP1252)}, {"1252", TABLE(CP1252)}, {"MSCP1252", TABLE(CP1252)},
  {"MS-ANSI", TABLE(CP1252)},
  {"WINDOWS-1253", TABLE(CP1253)}, {"CP1253", TABLE(CP1253)}, {"1253", TABLE(CP1253)}, {"MSCP1253", TABLE(CP1253)},
  {"MS-GREEK", TABLE(CP1253)},
  {"WINDOWS-1254", TABLE(CP1254)}, {"CP1254", TABLE(CP1254)}, {"1254", TABLE(CP1254)}, {"MSCP1254", TABLE(CP1254)},
  {"MS-TURK", TABLE(CP1254)},
  {"WINDOWS-1255", TABLE(CP1255)}, {"CP1255", TABLE(CP1255)}, {"1255", TABLE(CP1255)}, {"MSCP1255", TABLE(CP1255)},
  {"MS-HEBR", TABLE(CP1255)},
  {"WINDOWS-1256", TABLE(CP1256)}, {"CP1256", TABLE(CP1256)}, {"1256", TABLE(CP1256)}, {"MSCP1256", TABLE(CP1256)},
  {"MS-ARAB", TABLE(CP1256)},
  {"WINDOWS-1257", TABLE(CP1257)}, {"CP1257", TABLE(CP1257)}, {"1257", TABLE(CP1257)}, {"MSCP1257", TABLE(CP1257)},
  {"WINBALTRIM", TABLE(CP1257)},
  {"WINDOWS-1258", TABLE(CP1258)}, {"CP1258", TABLE(CP1258)}, {"1258", TABLE(CP1258)}, {"MSCP1258", TABLE(CP1258)},
  {"CP437", TABLE(CP437)}, {"437", TABLE(CP437)}, {"CSPC8CODEPAGE437", TABLE(CP437)}, {"IBM437", TABLE(CP437)},
  {"CP850", TABLE(CP850)}, {"850", TABLE(CP850)}, {"CSPC850MULTILINGUAL", TABLE(CP850)}, {"IBM850", TABLE(CP850)},
  {"CP866", TABLE(CP866)}, {"866", TABLE(CP866)}, {"CSIBM866", TABLE(CP866)}, {"IBM866", TABLE(CP866)},
  {"MSCP866", TABLE(CP866)},
  {"KOI8-R", TABLE(KOI8_R)}, {"CSKOI8R", TABLE(KOI8_R)}, {"KOI8-RU", TABLE(KOI8_R)},
  {"KOI8-U", TABLE(KOI8_U)},
  {"MACROMAN", TABLE(MACROMAN)}, {"MACINTOSH", TABLE(MACROMAN)}, {"CSMACINTOSH", TABLE(MACROMAN)},
  {"MAC", TABLE(MACROMAN)}, {"MACROMANIA", TABLE(MACROMAN)}, {"MACROMANIAN", TABLE(MACROMAN)},
  {"EUC-JP", TABLE(EUC_JP)}, {"EUCJP", TABLE(EUC_JP)}, {"CSEUCPKDFMTJAPANESE", TABLE(EUC_JP)},
  {"IBM-EUCJP", TABLE(EUC_JP)},
  {"SHIFT_JIS", TABLE(SHIFT_JIS)}, {"SHIFT-JIS", TABLE(SHIFT_JIS)}, {"SJIS", TABLE(SHIFT_JIS)},
  {"CSSHIFTJIS", TABLE(SHIFT_JIS)}, {"MS_KANJI", TABLE(SHIFT_JIS)},
  {"CP932", TABLE(CP932)}, {"932", TABLE(CP932)}, {"CSWINDOWS31J", TABLE(CP932)}, {"MS932", TABLE(CP932)},
  {"MSCP932", TABLE(CP932)}, {"SHIFT_JIS-MS", TABLE(CP932)}, {"SJIS-MS", TABLE(CP932)}, {"SJIS-OPEN", TABLE(CP932)},
  {"SJIS-WIN", TABLE(CP932)}, {"WINDOWS-31J", TABLE(CP932)}, {"WINDOWS-932", TABLE(CP932)},
  {"ISO-2022-JP", ISO2022JP}, {"ISO2022-JP", ISO2022JP}, {"CSISO2022JP", ISO2022JP},
  {"EUC-CN", TABLE(EUC_CN)}, {"EUCCN", TABLE(EUC_CN)}, {"GB2312", TABLE(EUC_CN)}, {"CN-GB", TABLE(EUC_CN)},
  {"CSGB2312", TABLE(EUC_CN)}, {"CSGB3212", TABLE(EUC_CN)},
  {"GBK", TABLE(GBK)},
  {"GB18030", TABLE(GB18030)},
  {"BIG5", TABLE(BIG5)}, {"BIG-5", TABLE(BIG5)}, {"BIG5-E", TABLE(BIG5)}, {"BIG5E", TABLE(BIG5)},
  {"BIG-FIVE", TABLE(BIG5)}, {"BIG5-ETEN", TABLE(BIG5)},
  {"BIG5ETEN", TABLE(BIG5)}, {"BIGFIVE", TABLE(BIG5)}, {"CN-BIG5", TABLE(BIG5)}, {"CSBIG5", TABLE(BIG5)},
  {"CP950", TABLE(CP950)}, {"950", TABLE(CP950)}, {"MSCP950", TABLE(CP950)},
  {"BIG5-HKSCS", TABLE(BIG5_HKSCS)}, {"BIG5HKSCS", TABLE(BIG5_HKSCS)}, {"BIG5-HKSCS:2004", TABLE(BIG5_HKSCS)},
  {"EUC-KR", TABLE(EUC_KR)}, {"EUCKR", TABLE(EUC_KR)}, {"CSEUCKR", TABLE(EUC_KR)}, {"CSKSC56011987", TABLE(EUC_KR)},
  {"ISO-IR-149", TABLE(EUC_KR)}, {"KOREAN", TABLE(EUC_KR)}, {"KSC_5601", TABLE(EUC_KR)},
  {"KS_C_5601-1987", TABLE(EUC_KR)}, {"KS_C_5601-1989", TABLE(EUC_KR)},
  {"CP949", TABLE(CP949)}, {"949", TABLE(CP949)}, {"MSCP949", TABLE(CP949)}, {"UHC", TABLE(CP949)},
  {"ISO-2022-KR", ISO2022KR}, {"ISO2022-KR", ISO2022KR}, {"CSISO2022KR", ISO2022KR},
};

struct cd {
  int from, to;
  int translit, ignore;
  int from_order; /* UTF-16 and UTF-32 input: 0 not known yet, 1 little endian, 2 big endian */
  int bom_written;
  struct shift in_shift, out_shift; /* of ISO-2022 and UTF-7 */
};

static int upper(int c) {
  return c >= 'a' && c <= 'z' ? c - 32 : c;
}

/* The encoding of a name without its suffixes, or -1. */
static int find_enc(const char* n, size_t len) {
  for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
    size_t k = 0;

    while (k < len && names[i].name[k] && upper((unsigned char)n[k]) == names[i].name[k])
      k++;
    if (k == len && !names[i].name[k])
      return names[i].enc;
  }
  return -1;
}

/* The encoding of "NAME//SUFFIX//SUFFIX"; the suffixes set the flags. */
static int parse(const char* s, int* translit, int* ignore) {
  size_t len = 0;
  const char* p;

  while (s[len] && !(s[len] == '/' && s[len + 1] == '/'))
    len++;
  for (p = s + len; *p == '/' && p[1] == '/';) {
    const char* q = p + 2;
    size_t k = 0;

    while (q[k] && q[k] != '/')
      k++;
    if (k == 8 && !memcmp(q, "TRANSLIT", 8))
      *translit = 1;
    else if (k == 6 && !memcmp(q, "IGNORE", 6))
      *ignore = 1;
    p = q + k;
  }
  return find_enc(s, len);
}

void* libiconv_open(const char* to, const char* from) {
  struct cd* cd;
  int t = 0, f = 0, skip1 = 0, skip2 = 0, te, fe;

  fe = parse(from, &skip1, &skip2);
  te = parse(to, &t, &f);
  if (fe < 0 || te < 0) {
    errno = EINVAL;
    return (void*)-1;
  }
  cd = calloc(1, sizeof *cd);
  if (!cd)
    return (void*)-1;
  cd->from = fe;
  cd->to = te;
  cd->translit = t;
  cd->ignore = f;
  return cd;
}

void* iconv_open(const char* to, const char* from) {
  return libiconv_open(to, from);
}

int libiconv_close(void* cd) {
  if (!cd || cd == (void*)-1) {
    errno = EBADF;
    return -1;
  }
  free(cd);
  return 0;
}

int iconv_close(void* cd) {
  return libiconv_close(cd);
}

static unsigned rd16(const unsigned char* p, int be) {
  return be ? p[0] << 8 | p[1] : p[1] << 8 | p[0];
}

static unsigned rd32(const unsigned char* p, int be) {
  return be ? (unsigned)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3] : (unsigned)p[3] << 24 | p[2] << 16 | p[1] << 8 | p[0];
}

static int dec_utf8(const unsigned char* p, size_t n, unsigned* cp, size_t* used) {
  unsigned char b = p[0];
  size_t need, i;
  unsigned char lo = 0x80, hi = 0xbf;
  unsigned c;

  *used = 1;
  if (b < 0x80) {
    *cp = b;
    return OK;
  }
  if (b >= 0xc2 && b <= 0xdf) {
    need = 1;
    c = b & 0x1f;
  } else if (b >= 0xe0 && b <= 0xef) {
    need = 2;
    c = b & 0x0f;
    if (b == 0xe0)
      lo = 0xa0;
    if (b == 0xed)
      hi = 0x9f;
  } else if (b >= 0xf0 && b <= 0xf4) {
    need = 3;
    c = b & 0x07;
    if (b == 0xf0)
      lo = 0x90;
    if (b == 0xf4)
      hi = 0x8f;
  } else
    return BAD;
  for (i = 1; i <= need; i++) {
    if (i >= n)
      return SHORT;
    if (p[i] < lo || p[i] > hi)
      return BAD;
    c = c << 6 | (p[i] & 0x3f);
    lo = 0x80;
    hi = 0xbf;
  }
  *used = need + 1;
  *cp = c;
  return OK;
}

static int dec_utf16(struct cd* cd, int enc, const unsigned char* p, size_t n, unsigned* cp, size_t* used) {
  int be = enc == UTF16BE || (enc == UTF16 && cd->from_order != 1);
  unsigned u;

  if (n < 2)
    return SHORT;
  u = rd16(p, be);
  if (enc == UTF16 && !cd->from_order) {
    if (u == 0xfeff || u == 0xfffe) {
      cd->from_order = u == 0xfeff ? 2 : 1;
      *used = 2;
      return SKIP;
    }
    cd->from_order = 2;
  }
  *used = 2;
  if (u >= 0xdc00 && u <= 0xdfff)
    return BAD;
  if (u >= 0xd800 && u <= 0xdbff) {
    unsigned v;

    if (n < 4)
      return SHORT;
    v = rd16(p + 2, be);
    if (v < 0xdc00 || v > 0xdfff)
      return BAD;
    *used = 4;
    *cp = 0x10000 + ((u - 0xd800) << 10) + (v - 0xdc00);
    return OK;
  }
  *cp = u;
  return OK;
}

static int dec_utf32(struct cd* cd, int enc, const unsigned char* p, size_t n, unsigned* cp, size_t* used) {
  int be = enc == UTF32BE || (enc == UTF32 && cd->from_order != 1);
  unsigned u;

  if (n < 4)
    return SHORT;
  u = rd32(p, be);
  if (enc == UTF32 && !cd->from_order) {
    if (u == 0xfeff || u == 0xfffe0000u) {
      cd->from_order = u == 0xfeff ? 2 : 1;
      *used = 4;
      return SKIP;
    }
    cd->from_order = 2;
  }
  *used = 4;
  if (u > 0x10ffff || (u >= 0xd800 && u <= 0xdfff))
    return BAD;
  *cp = u;
  return OK;
}

/* The pair that cp stands for in the tables of utf8mac-tables.h, b 0 for a single character. 0 if it has none. */
static int utf8mac_pair(unsigned cp, unsigned* a, unsigned* b) {
  size_t lo = 0, hi = COUNT_OF(utf8mac_bmp);

  if (cp > 0xffff) {
    for (size_t i = 0; i < COUNT_OF(utf8mac_other); i++)
      if (utf8mac_other[i][0] == cp) {
        *a = utf8mac_other[i][1];
        *b = utf8mac_other[i][2];
        return 1;
      }
    return 0;
  }
  while (lo < hi) {
    size_t mid = (lo + hi) / 2;

    if (utf8mac_bmp[mid][0] < cp)
      lo = mid + 1;
    else
      hi = mid;
  }
  if (lo == COUNT_OF(utf8mac_bmp) || utf8mac_bmp[lo][0] != cp)
    return 0;
  *a = utf8mac_bmp[lo][1];
  *b = utf8mac_bmp[lo][2];
  return 1;
}

/* The composed character of a and b, or 0. Hangul syllables are computed. */
static unsigned utf8mac_compose(unsigned a, unsigned b) {
  size_t lo = 0, hi = COUNT_OF(utf8mac_pairs);

  if (a - 0x1100 < 19 && b - 0x1161 < 21)
    return 0xac00 + ((a - 0x1100) * 21 + (b - 0x1161)) * 28;
  if (a - 0xac00 < 19 * 21 * 28 && (a - 0xac00) % 28 == 0 && b - 0x11a8 < 27)
    return a + (b - 0x11a7);
  if (b < 0x300) /* the first combining mark */
    return 0;
  while (lo < hi) {
    size_t mid = (lo + hi) / 2;
    const uint16_t* e = utf8mac_bmp[utf8mac_pairs[mid]];

    if (e[1] == a && e[2] == b)
      return e[0];
    if (e[1] < a || (e[1] == a && e[2] < b))
      lo = mid + 1;
    else
      hi = mid;
  }
  return 0;
}

/* One character of UTF-8-MAC input. As on macOS, the lead byte gives the length: a shorter rest of the input is
   incomplete, and so are the bytes that lead no character of up to four bytes. */
static int dec_utf8mac_char(const unsigned char* p, size_t n, unsigned* cp, size_t* used) {
  size_t need = p[0] < 0x80 ? 1 : p[0] < 0xc0 || p[0] >= 0xf8 ? 0 : p[0] < 0xe0 ? 2 : p[0] < 0xf0 ? 3 : 4;

  *used = 1;
  if (!need || n < need)
    return SHORT;
  if (dec_utf8(p, need, cp, used) != OK || *cp == 0xfffe || *cp == 0xffff) {
    *used = 1;
    return BAD;
  }
  return OK;
}

/* A character and the ones that compose with it. A following character that cannot be decoded fails the whole
   sequence, which stays in the input. */
static int dec_utf8mac(const unsigned char* p, size_t n, unsigned* cp, size_t* used) {
  int r = dec_utf8mac_char(p, n, cp, used);

  while (r == OK && *used < n) {
    unsigned next, composed;
    size_t len;

    r = dec_utf8mac_char(p + *used, n - *used, &next, &len);
    if (r != OK) {
      *used = 1;
      break;
    }
    composed = utf8mac_compose(*cp, next);
    if (!composed)
      break;
    *cp = composed;
    *used += len;
  }
  return r;
}

static int decode(struct cd* cd, const unsigned char* p, size_t n, unsigned* cp, size_t* used) {
  switch (cd->from) {
    case UTF8:
      return dec_utf8(p, n, cp, used);
    case UTF16:
    case UTF16LE:
    case UTF16BE:
      return dec_utf16(cd, cd->from, p, n, cp, used);
    case UTF32:
    case UTF32LE:
    case UTF32BE:
      return dec_utf32(cd, cd->from, p, n, cp, used);
    case ASCII:
      *used = 1;
      *cp = p[0];
      return p[0] < 0x80 ? OK : BAD;
    case ISO2022JP:
    case ISO2022KR:
      return dec_iso2022(&cd->in_shift, cd->from == ISO2022KR, p, n, cp, used);
    case UTF7:
      return dec_utf7(&cd->in_shift, p, n, cp, used);
    case UTF8MAC:
      return dec_utf8mac(p, n, cp, used);
    default:
      return dec_table(cd->from - TABLES, p, n, cp, used);
  }
}

static void wr16(unsigned char* o, unsigned v, int be) {
  o[be ? 0 : 1] = (unsigned char)(v >> 8);
  o[be ? 1 : 0] = (unsigned char)v;
}

static void wr32(unsigned char* o, unsigned v, int be) {
  for (int i = 0; i < 4; i++)
    o[be ? 3 - i : i] = (unsigned char)(v >> 8 * i);
}

/* The bytes of cp in o (at most 4); the length, or 0 if the target has no such character. */
static size_t encode_unicode(int enc, unsigned cp, unsigned char* o) {
  size_t n = 0;
  int be = enc == UTF16BE || enc == UTF32BE || enc == UTF16 || enc == UTF32;

  switch (enc) {
    case UTF8:
      if (cp >= 0xd800 && cp <= 0xdfff)
        return 0;
      if (cp < 0x80) {
        o[0] = (unsigned char)cp;
        return 1;
      }
      if (cp < 0x800) {
        o[0] = (unsigned char)(0xc0 | cp >> 6);
        o[1] = (unsigned char)(0x80 | (cp & 0x3f));
        return 2;
      }
      if (cp < 0x10000) {
        o[0] = (unsigned char)(0xe0 | cp >> 12);
        o[1] = (unsigned char)(0x80 | (cp >> 6 & 0x3f));
        o[2] = (unsigned char)(0x80 | (cp & 0x3f));
        return 3;
      }
      o[0] = (unsigned char)(0xf0 | cp >> 18);
      o[1] = (unsigned char)(0x80 | (cp >> 12 & 0x3f));
      o[2] = (unsigned char)(0x80 | (cp >> 6 & 0x3f));
      o[3] = (unsigned char)(0x80 | (cp & 0x3f));
      return 4;
    case UTF16:
    case UTF16LE:
    case UTF16BE:
      if (cp >= 0xd800 && cp <= 0xdfff)
        return 0;
      if (cp < 0x10000) {
        wr16(o + n, cp, be);
        return n + 2;
      }
      cp -= 0x10000;
      wr16(o + n, 0xd800 + (cp >> 10), be);
      wr16(o + n + 2, 0xdc00 + (cp & 0x3ff), be);
      return n + 4;
    case UTF32:
    case UTF32LE:
    case UTF32BE:
      if (cp >= 0xd800 && cp <= 0xdfff)
        return 0;
      wr32(o + n, cp, be);
      return n + 4;
    default: /* ASCII */
      if (cp > 0x7f)
        return 0;
      o[0] = (unsigned char)cp;
      return 1;
  }
}

/* The bytes of the decomposed form of cp; their number (at most 12). */
static size_t enc_utf8mac(unsigned cp, unsigned char* o) {
  unsigned a, b;
  size_t n;

  if (cp - 0xac00 < 19 * 21 * 28) {
    unsigned s = cp - 0xac00;

    n = encode_unicode(UTF8, 0x1100 + s / (21 * 28), o);
    n += encode_unicode(UTF8, 0x1161 + s / 28 % 21, o + n);
    if (s % 28)
      n += encode_unicode(UTF8, 0x11a7 + s % 28, o + n);
    return n;
  }
  if (cp - 0x2000 < 0x1000 || cp - 0xf900 < 0x200 || cp - 0x2f800 < 0x300 || !utf8mac_pair(cp, &a, &b))
    return encode_unicode(UTF8, cp, o);
  n = enc_utf8mac(a, o);
  if (b)
    n += enc_utf8mac(b, o + n);
  return n;
}

/* The bytes of cp in the target (at most 16), 0 if it has no such character. The shift states of ISO-2022 and
   UTF-7 change in cd. *replaced is set when '?' stands for the character. */
static size_t encode(struct cd* cd, unsigned cp, unsigned char* o, int* replaced) {
  switch (cd->to) {
    case ISO2022JP:
    case ISO2022KR:
      return enc_iso2022(&cd->out_shift, cd->to == ISO2022KR, cp, o);
    case UTF7:
      return enc_utf7(&cd->out_shift, cp, o);
    case UTF8MAC:
      if (cp == 0xfeff || cp == 0xfffe) {
        o[0] = '?';
        *replaced = 1;
        return 1;
      }
      return enc_utf8mac(cp, o);
    default:
      if (cd->to >= TABLES) {
        size_t k = enc_table(cd->to - TABLES, cp, o);

        if (k == 1 && o[0] == '?' && cp != '?' && question_counts(cd->to - TABLES))
          *replaced = 1;
        return k;
      }
      return encode_unicode(cd->to, cp, o);
  }
}

/* //TRANSLIT: the replacement in ASCII, if the target has all of its characters; *replaced is its count. As on
   macOS 26, EUC-JP gets the first character of a longer replacement only, SHIFT_JIS the geta mark U+3013 counted
   twice instead of it, and CP1253 gets no replacements. */
static size_t encode_translit(struct cd* cd, unsigned cp, unsigned char* o, int* replaced) {
  struct shift before = cd->out_shift;
  const uint16_t* t = ascii_replacement(cp);
  size_t n = 0;
  int question = 0;

  if (!t || cd->to == TABLE(CP1253))
    return 0;
  *replaced = 1;
  if (cd->to == TABLE(SHIFT_JIS)) {
    if (!t[1]) {
      o[0] = (unsigned char)t[0]; /* also \ and ~, which SHIFT_JIS does not encode otherwise */
      return 1;
    }
    *replaced = 2;
    o[0] = 0x81;
    o[1] = 0xac;
    return 2;
  }
  for (; *t; t++) {
    size_t k = encode(cd, *t, o + n, &question);

    if (!k || question) {
      cd->out_shift = before;
      return 0;
    }
    n += k;
    if (cd->to == TABLE(EUC_JP))
      break;
  }
  return n;
}

size_t libiconv(void* h, char** in, size_t* inleft, char** out, size_t* outleft) {
  struct cd* cd = h;
  size_t irreversible = 0;

  if (!cd || cd == (void*)-1) {
    errno = EBADF;
    return (size_t)-1;
  }
  if (!in || !*in) { /* reset the shift state */
    if (out && *out) {
      struct shift s = cd->out_shift;
      unsigned char buf[8];
      size_t k = cd->to == ISO2022JP || cd->to == ISO2022KR ? end_iso2022(&s, cd->to == ISO2022KR, buf)
               : cd->to == UTF7                             ? end_utf7(&s, buf)
                                                            : 0;

      if (k > *outleft) {
        errno = E2BIG;
        return (size_t)-1;
      }
      memcpy(*out, buf, k);
      *out += k;
      *outleft -= k;
    }
    memset(&cd->in_shift, 0, sizeof cd->in_shift);
    memset(&cd->out_shift, 0, sizeof cd->out_shift);
    cd->from_order = 0;
    cd->bom_written = 0;
    return 0;
  }
  while (*inleft) {
    unsigned cp = 0;
    size_t used = 0, n;
    unsigned char buf[48];
    struct shift in_before = cd->in_shift, out_before;
    int order_before = cd->from_order, replaced = 0;
    int r = decode(cd, (const unsigned char*)*in, *inleft, &cp, &used);

    if (r == SHORT) {
      cd->in_shift = in_before;
      errno = EINVAL;
      return (size_t)-1;
    }
    if ((r == BAD || r == UNMAPPED) && !cd->ignore) {
      cd->in_shift = in_before;
      errno = EILSEQ;
      return (size_t)-1;
    }
    if (r == BAD || r == UNMAPPED || r == SKIP) {
      if (r == BAD)
        cd->in_shift = in_before;
      *in += used;
      *inleft -= used;
      continue;
    }
    if (!cd->bom_written && (cd->to == UTF16 || cd->to == UTF32)) {
      /* The byte order mark goes out on its own: it stays when the character does not fit. */
      size_t k = encode_unicode(cd->to, 0xfeff, buf);

      if (k > *outleft) {
        cd->in_shift = in_before;
        cd->from_order = order_before;
        errno = E2BIG;
        return (size_t)-1;
      }
      memcpy(*out, buf, k);
      *out += k;
      *outleft -= k;
    }
    cd->bom_written = 1;
    out_before = cd->out_shift;
    n = encode(cd, cp, buf, &replaced);
    if (!n && cd->translit)
      n = encode_translit(cd, cp, buf, &replaced);
    if (!n) {
      if (cd->ignore) {
        irreversible++;
        *in += used;
        *inleft -= used;
        continue;
      }
      cd->in_shift = in_before;
      errno = EILSEQ;
      return (size_t)-1;
    }
    if (n > *outleft) {
      cd->in_shift = in_before;
      cd->out_shift = out_before;
      errno = E2BIG;
      return (size_t)-1;
    }
    irreversible += (size_t)replaced;
    memcpy(*out, buf, n);
    *out += n;
    *outleft -= n;
    *in += used;
    *inleft -= used;
  }
  return irreversible;
}

size_t iconv(void* cd, char** in, size_t* inleft, char** out, size_t* outleft) {
  return libiconv(cd, in, inleft, out, outleft);
}
