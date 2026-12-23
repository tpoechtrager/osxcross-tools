// iconv (libc/locale/iconv.c): error cases, partial input, a full output buffer, the shift states of ISO-2022 and UTF-7, and
// every name. A line is: to<-from [input] oN (room for output): result used=bytes of input out=output, then what
// resetting the descriptor returns and writes. iconv-cases.expected has what macOS 26 prints for the cases in main();
// differs() has those with another result there (the //TRANSLIT cases after them were measured one character at a
// time).
#include <errno.h>
#include <iconv.h>
#include <stdio.h>
#include <string.h>

static const char* en(int e) {
  return e == EILSEQ ? "EILSEQ" : e == EINVAL ? "EINVAL" : e == E2BIG ? "E2BIG" : "?";
}

static void hex(const unsigned char* p, size_t n) {
  for (size_t i = 0; i < n; i++)
    printf("%02x", p[i]);
}

static void run(const char* to, const char* from, const char* in, size_t n, size_t outmax) {
  iconv_t cd = iconv_open(to, from);
  unsigned char out[256];
  char *ip = (char*)in, *op = (char*)out;
  size_t il = n, ol = outmax, r;

  printf("%s<-%s [", to, from);
  hex((const unsigned char*)in, n);
  printf("] o%zu: ", outmax);
  if (cd == (iconv_t)-1) {
    printf("open %s\n", en(errno));
    return;
  }
  errno = 0;
  r = iconv(cd, &ip, &il, &op, &ol);
  if (r == (size_t)-1)
    printf("%s", en(errno));
  else
    printf("r=%zu", r);
  printf(" used=%zu out=", n - il);
  hex(out, (unsigned char*)op - out);
  char* p2 = op;
  errno = 0;
  r = iconv(cd, 0, 0, &op, &ol);
  printf(" reset=%zd:", (ssize_t)r);
  hex((unsigned char*)p2, op - p2);
  if (r == (size_t)-1)
    printf(" %s", en(errno));
  printf("\n");
  iconv_close(cd);
}
#define R(to, from, s) run(to, from, s, sizeof(s) - 1, 200)
#define O(to, from, s, o) run(to, from, s, sizeof(s) - 1, o)

/* The names that macOS 26 lists for these encodings (and UTF32 and WCHAR_T). */
static void names(void) {
  static const char* const all[] = {
    "UTF-8", "UTF8", "UTF-16", "UTF16", "UNICODE", "UCS-2",
    "UCS-2BE", "UTF-16BE", "UTF16BE", "CSUNICODE", "CSUNICODE11", "ISO-10646-UCS-2",
    "UNICODE-1-1", "UNICODEBIG", "UTF-16LE", "UTF16LE", "UCS-2LE", "UNICODELITTLE",
    "UTF-32", "UTF32", "UCS-4", "UCS-4BE", "UTF-32BE", "UTF32BE",
    "CSUCS4", "ISO-10646-UCS-4", "UTF-32LE", "UTF32LE", "UCS-4LE", "WCHAR_T",
    "UCS-2-INTERNAL", "UTF-16-INTERNAL", "UCS-2-SWAPPED", "UTF-16-SWAPPED", "UCS-4-INTERNAL", "UTF-32-INTERNAL",
    "UCS-4-SWAPPED", "UTF-32-SWAPPED", "US-ASCII", "ASCII", "ANSI_X3.4-1968", "ANSI_X3.4-1986",
    "646", "CP367", "CSASCII", "IBM367", "ISO-IR-6", "ISO_646.IRV:1991",
    "ISO646-US", "US", "UTF-7", "UTF7", "CSUNICODE11UTF7", "UNICODE-1-1-UTF-7",
    "ISO-8859-1", "ISO_8859-1", "ISO8859-1", "LATIN1", "L1", "CP819",
    "CSISOLATIN1", "IBM819", "ISO-IR-100", "ISO_8859-1:1987", "ISO-8859-2", "CP912",
    "CSISOLATIN2", "IBM912", "ISO-IR-101", "ISO8859-2", "ISO_8859-2", "ISO_8859-2:1987",
    "L2", "LATIN2", "ISO-8859-3", "CP913", "CSISOLATIN3", "IBM913",
    "ISO-IR-109", "ISO8859-3", "ISO_8859-3", "ISO_8859-3:1988", "L3", "LATIN3",
    "ISO-8859-4", "CP914", "CSISOLATIN4", "IBM914", "ISO-IR-110", "ISO8859-4",
    "ISO_8859-4", "ISO_8859-4:1988", "L4", "LATIN4", "ISO-8859-5", "CP915",
    "CSISOLATINCYRILLIC", "CYRILLIC", "IBM915", "ISO-IR-144", "ISO8859-5", "ISO_8859-5",
    "ISO_8859-5:1988", "ISO-8859-6", "ARABIC", "ASMO-708", "CP1089", "CSISOLATINARABIC",
    "ECMA-114", "IBM1089", "ISO-IR-127", "ISO8859-6", "ISO_8859-6", "ISO_8859-6:1987",
    "ISO-8859-7", "CP813", "CSISOLATINGREEK", "ECMA-118", "ELOT_928", "GREEK",
    "GREEK8", "IBM813", "ISO-IR-126", "ISO8859-7", "ISO_8859-7", "ISO_8859-7:1987",
    "ISO_8859-7:2003", "ISO-8859-8", "CP916", "CSISOLATINHEBREW", "HEBREW", "IBM916",
    "ISO-IR-138", "ISO8859-8", "ISO_8859-8", "ISO_8859-8:1988", "ISO-8859-9", "CP920",
    "CSISOLATIN5", "IBM920", "ISO-IR-148", "ISO8859-9", "ISO_8859-9", "ISO_8859-9:1989",
    "L5", "LATIN5", "ISO-8859-10", "CSISOLATIN6", "ISO-IR-157", "ISO8859-10",
    "ISO_8859-10", "ISO_8859-10:1992", "L6", "LATIN6", "ISO-8859-11", "ISO-IR-166",
    "ISO8859-11", "ISO_8859-11", "TIS-620", "TIS.2533-1", "TIS620", "TIS620-0",
    "TIS620.2529-1", "TIS620.2533-0", "TIS620.2533-1", "ISO-8859-13", "ISO-IR-179", "ISO8859-13",
    "ISO_8859-13", "ISO_8859-13:1998", "L7", "LATIN7", "ISO-8859-14", "ISO-CELTIC",
    "ISO-IR-199", "ISO8859-14", "ISO_8859-14", "ISO_8859-14:1998", "L8", "LATIN8",
    "ISO-8859-15", "CP923", "IBM923", "ISO-IR-203", "ISO8859-15", "ISO_8859-15",
    "ISO_8859-15:1998", "L9", "LATIN-9", "LATIN9", "ISO-8859-16", "ISO-IR-226",
    "ISO8859-16", "ISO_8859-16", "ISO_8859-16:2001", "L10", "LATIN10", "WINDOWS-1250",
    "CP1250", "1250", "MSCP1250", "MS-EE", "WINDOWS-1251", "CP1251",
    "1251", "MSCP1251", "MS-CYRL", "WINDOWS-1252", "CP1252", "1252",
    "MSCP1252", "MS-ANSI", "WINDOWS-1253", "CP1253", "1253", "MSCP1253",
    "MS-GREEK", "WINDOWS-1254", "CP1254", "1254", "MSCP1254", "MS-TURK",
    "WINDOWS-1255", "CP1255", "1255", "MSCP1255", "MS-HEBR", "WINDOWS-1256",
    "CP1256", "1256", "MSCP1256", "MS-ARAB", "WINDOWS-1257", "CP1257",
    "1257", "MSCP1257", "WINBALTRIM", "WINDOWS-1258", "CP1258", "1258",
    "MSCP1258", "CP437", "437", "CSPC8CODEPAGE437", "IBM437", "CP850",
    "850", "CSPC850MULTILINGUAL", "IBM850", "CP866", "866", "CSIBM866",
    "IBM866", "MSCP866", "KOI8-R", "CSKOI8R", "KOI8-RU", "KOI8-U",
    "MACROMAN", "MACINTOSH", "CSMACINTOSH", "MAC", "MACROMANIA", "MACROMANIAN",
    "EUC-JP", "EUCJP", "CSEUCPKDFMTJAPANESE", "IBM-EUCJP", "SHIFT_JIS", "SHIFT-JIS",
    "SJIS", "CSSHIFTJIS", "MS_KANJI", "CP932", "932", "CSWINDOWS31J",
    "MS932", "MSCP932", "SHIFT_JIS-MS", "SJIS-MS", "SJIS-OPEN", "SJIS-WIN",
    "WINDOWS-31J", "WINDOWS-932", "ISO-2022-JP", "ISO2022-JP", "CSISO2022JP", "EUC-CN",
    "EUCCN", "GB2312", "CN-GB", "CSGB2312", "CSGB3212", "GBK",
    "GB18030", "BIG5", "BIG-5", "BIG5-E", "BIG5E", "BIG-FIVE",
    "BIG5-ETEN", "BIG5ETEN", "BIGFIVE", "CN-BIG5", "CSBIG5", "CP950",
    "950", "MSCP950", "BIG5-HKSCS", "BIG5HKSCS", "BIG5-HKSCS:2004", "EUC-KR",
    "EUCKR", "CSEUCKR", "CSKSC56011987", "ISO-IR-149", "KOREAN", "KSC_5601",
    "KS_C_5601-1987", "KS_C_5601-1989", "CP949", "949", "MSCP949", "UHC",
    "ISO-2022-KR", "ISO2022-KR", "CSISO2022KR",
  };
  size_t n = sizeof all / sizeof *all, opened = 0;

  for (size_t i = 0; i < n; i++) {
    iconv_t cd = iconv_open("UTF-8", all[i]);

    if (cd == (iconv_t)-1) {
      printf("cannot open %s\n", all[i]);
      continue;
    }
    iconv_close(cd);
    opened++;
  }
  printf("names: %zu of %zu\n", opened, n);
}

static void differs(void) {
  /* E2BIG: macOS 26 has not advanced *outbuf then. ISO-2022-KR: its encoder there writes '?'. ISO-2022-JP: after an
     escape sequence, bytes that are no pair pass there. UTF-7: "+A-" and a lone low surrogate. SHIFT_JIS: an
     invalid second byte. The first case: macOS 26 writes 'C for the U+00E9 before U+0106. */

  R("ASCII//TRANSLIT","UTF-8","\xc3\x84\xc3\x9f\xc3\xa9\xc4\x86\xe2\x80\x9c\xc2\xa9\xc2\xbd\xc3\x86\xc3\xb8");
  R("UTF-8","SHIFT_JIS","a\x82\x20z");
  O("SHIFT_JIS","UTF-8","ab\xe3\x81\x82",3);
  O("ISO-8859-1","UTF-8","a\xc4\x86",2);
  R("ISO-2022-JP","UTF-8","\xc2\xa5\\\xe2\x80\xbe~\xe3\x81\x82\n\xef\xbd\xb1");
  R("ISO-2022-KR","UTF-8","a\xea\xb0\x80z\n\xea\xb0\x80");
  R("UTF-8","UTF-7","a+-+ImIDkQ.+ZeU-x+AKM +2D3eAA-");
  R("ISO-2022-KR","UTF-8","\xea\xb0\x80");
  R("ISO-2022-KR","UTF-8","a\xea\xb0\x80");
  R("ISO-2022-KR","UTF-8","\xea\xb0\x80z");
  R("ISO-2022-KR//TRANSLIT","UTF-8","\xc3\xa4");
  R("UTF-8","ISO-2022-JP","\x1b$B! x");
  R("UTF-8","ISO-2022-JP","\x1b$B!\xa1x");
  R("UTF-8","ISO-2022-JP","\x1bNa\x1b(Iz");
  O("UTF-7","UTF-8","\xc2\xa3" "a",4);
  R("UTF-8","UTF-7","+A-x");
  R("UTF-8","UTF-7","+3gA-");
  R("UTF-8","ISO-2022-JP","\x1b$B x");
  R("UTF-8","ISO-2022-JP","\x1b$B x0!");
  R("UTF-8","ISO-2022-JP","\x1b$B\nx");
  R("UTF-8","ISO-2022-JP","\x1b$B!! x");
  R("UTF-8","ISO-2022-JP","\x1b$B!!x");
  R("UTF-8","ISO-2022-JP","\x1b$B! !");
  R("UTF-8","ISO-2022-JP","\x1b$B0\n!");
  /* //TRANSLIT */
  R("SHIFT_JIS//TRANSLIT", "UTF-8", "a\xc2\xa9\xc3\xa4\xc2\xa2\xe2\x88\x96z");
  R("EUC-JP//TRANSLIT", "UTF-8", "a\xc2\xa5\xc2\xab\xc2\xb2z");
  R("CP1253//TRANSLIT", "UTF-8", "a\xc3\x80z");
  R("ISO-8859-1//TRANSLIT", "UTF-8", "a\xc5\x8a\xe2\x80\x87z");
  R("BIG5E", "UTF-8", "\xe4\xb8\xad");
  R("UTF-32-SWAPPED", "UTF-8", "a");
  R("GB18030", "UTF-8", "\xe4\xb8\xad\xe3\x90\x80\xf0\x9f\x98\x80");
  R("UTF-8//IGNORE", "GB18030", "\x81\x30\x81\x30\x94\x39\xfc\x36z");
}

int main(void) {
  R("ASCII","UTF-8","a\xc3\xa4\xc4\x80z");
  R("ISO-8859-1","UTF-8","a\xc4\x80\xe2\x82\xac\xc4\x86z");
  R("ISO-8859-1","UTF-8","a\xf0\x9f\x98\x80z");
  R("ISO-8859-1","UTF-8","a\xe6\x97\xa5z");
  R("ISO-8859-1//TRANSLIT","UTF-8","a\xf0\x9f\x98\x80\xe6\x97\xa5\xe2\x82\xac\xc4\x86z");
  R("ISO-8859-1//IGNORE","UTF-8","a\xf0\x9f\x98\x80\xc4\x86z\xffz");
  R("ISO-8859-1//TRANSLIT//IGNORE","UTF-8","a\xf0\x9f\x98\x80\xc4\x86z\xffz");
  R("ASCII","UTF-8","\xc3\x84\xc3\x9f\xc3\xa9\xc4\x86\xe2\x80\x9c\xc2\xa9\xc2\xbd\xc3\x86\xc3\xb8");
  R("ASCII","UTF-8","\xd0\xb0");
  R("ASCII//IGNORE","UTF-8","a\xd0\xb0z");
  R("ASCII//TRANSLIT","UTF-8","a\xd0\xb0z");
  R("SHIFT_JIS","UTF-8","a\xd0\xb0\xf0\x9f\x98\x80z");
  R("SHIFT_JIS","UTF-8","a\xc3\xa4z");
  R("SHIFT_JIS","UTF-8","\\~\xc2\xa5\xe2\x80\xbe\xe3\x80\x9c\xef\xbd\x9e");
  R("CP932","UTF-8","\\~\xc2\xa5\xe2\x80\xbe\xe3\x80\x9c\xef\xbd\x9e");
  R("UTF-8","SHIFT_JIS","\\~\x81\x5f\x81\x60\x80\xa0\xfd");
  R("UTF-8","SHIFT_JIS","a\x82");
  R("UTF-8","SHIFT_JIS","a\x85\x40z");
  R("UTF-8//IGNORE","SHIFT_JIS","a\x85\x40z\x80y");
  R("UTF-8","EUC-JP","a\x8f\xa1");
  R("UTF-8","EUC-JP","a\xa1\x41z");
  R("UTF-8","GB18030","a\x81\x30\x81");
  R("UTF-8","ASCII","a\x80z");
  R("UTF-8//IGNORE","ASCII","a\x80z\x80");
  R("UTF-8//IGNORE","UTF-8","a\x80z\xc3");
  R("UTF-8","ISO-8859-3","a\xa5z");
  R("ISO-8859-3","UTF-8","a\xc4\x80z");
  O("UTF-8","SHIFT_JIS","a\x82\xa0",2);
  R("ISO-2022-JP","UTF-8","a\xe3\x81\x82\xe3\x81\x84z");
  R("ISO-2022-JP","UTF-8","\xe3\x81\x82");
  R("ISO-2022-JP","UTF-8","a\xc3\xa4z");
  R("ISO-2022-JP","UTF-8","a\xf0\x9f\x98\x80z");
  R("ISO-2022-JP//TRANSLIT","UTF-8","a\xf0\x9f\x98\x80z");
  R("ISO-2022-JP//IGNORE","UTF-8","a\xf0\x9f\x98\x80z");
  O("ISO-2022-JP","UTF-8","\xe3\x81\x82",4);
  O("ISO-2022-JP","UTF-8","\xe3\x81\x82",5);
  O("ISO-2022-JP","UTF-8","\xe3\x81\x82",2);
  R("UTF-8","ISO-2022-JP","\x1b$B$\"\x1b(Ba");
  R("UTF-8","ISO-2022-JP","\x1b$@$\"\x1b(J\\~\x0e\x31\x0f");
  R("UTF-8","ISO-2022-JP","\x1b(I1\x1b(Ba");
  R("UTF-8","ISO-2022-JP","\x1b$B$");
  R("UTF-8","ISO-2022-JP","a\x1b$");
  R("UTF-8","ISO-2022-JP","a\x1b?z");
  R("UTF-8","ISO-2022-JP","\x1b$B\n$\"");
  R("UTF-8","ISO-2022-JP","\x80");
  R("UTF-8","ISO-2022-JP","\x1b$(D\x22\x2f\x1b.A\x1bNa");
  R("ISO-2022-KR","UTF-8","abc");
  R("UTF-8","ISO-2022-KR","\x1b$)C\x0e\x30\x21\x0f" "a");
  R("UTF-8","ISO-2022-KR","\x0e\x30\x21\x0f");
  R("UTF-7","UTF-8","a+b\xe2\x89\xa2\xce\x91.\xe6\x97\xa5=~\\\r\n\t ?!");
  R("UTF-7","UTF-8","\xf0\x9f\x98\x80-a\xc2\xa3-\xc2\xa3 \xc2\xa3");
  R("UTF-8","UTF-7","a+!b");
  R("UTF-8","UTF-7","+AKM");
  R("UTF-8","UTF-7","\x80~\\");
  R("UTF-8","UTF-7","+2D0-");
  R("UNICODE","UTF-8","a\xc3\xa4");
  R("UTF-8","UNICODE","\xff\xfe" "a\0");
  R("UTF-8","UNICODE","\0a");
  R("UCS-2","UTF-8","a\xf0\x9f\x98\x80");
  R("UCS-2LE","UTF-8","a");
  R("UNICODEBIG","UTF-8","a");
  R("UNICODELITTLE","UTF-8","a");
  R("CSUNICODE","UTF-8","a");
  R("CSUNICODE11","UTF-8","a");
  R("UNICODE-1-1","UTF-8","a");
  R("ISO-10646-UCS-2","UTF-8","a");
  R("UCS-4","UTF-8","a");
  R("CSUCS4","UTF-8","a");
  R("UTF-16-INTERNAL","UTF-8","a");
  R("UTF-32-INTERNAL","UTF-8","a");
  R("UCS-2-SWAPPED","UTF-8","a");
  R("WCHAR_T","UTF-8","a");
  R("utf8","sjis","\x82\xa0");
  R("UTF-8","UTF_8","a");
  R("UTF-8","ISO88591","a");
  R("UTF-8","iso-8859-1:1987","a");
  R("UTF-8","windows-31j","\x81\x60");
  R("UTF-8","X-SJIS","a");
  R("UTF-8","big5-hkscs:2008","a");
  R("ISO-2022-KR","UTF-8","ab\nc");
  R("ISO-2022-KR","UTF-8","\xc3\xa4");
  R("UTF-8","ISO-2022-KR","\x1b$)Ca\x0e\x30\x21\x30\x22\x0f" "b\n\x0e\x30\x21");
  R("UTF-8","ISO-2022-KR","\x1b$B0!");
  R("UTF-8","ISO-2022-KR","\x1b$)C\x0e\x30");
  R("UTF-8","ISO-2022-JP","\x1b$B!!\x1b$@!!\x1b(J!\x1b(B!");
  R("UTF-8","ISO-2022-JP","\x1b$B\x7f\x7f");
  R("UTF-8","ISO-2022-JP","\x1b$B\x74\x26");
  R("UTF-8//IGNORE","ISO-2022-JP","\x1b$B\x75\x21\x30\x21");
  R("UTF-8","ISO-2022-JP","\x1b$A0!");
  R("UTF-8","ISO-2022-JP","\x1b)I\x0e\x31\x0f");
  R("ISO-2022-JP","UTF-8","\x1b\x0e\x0f");
  R("ISO-2022-JP","UTF-8","\xc2\x80\xc2\xa4");
  R("UTF-7","UTF-8","\xc2\xa3");
  R("UTF-7","UTF-8","\xc2\xa3\xc2\xa3\xc2\xa3");
  R("UTF-7","UTF-8","\xc2\xa3.");
  R("UTF-7","UTF-8","\xc2\xa3" "A");
  R("UTF-7","UTF-8","\xc2\xa3 ");
  R("UTF-7","UTF-8","+");
  R("UTF-7","UTF-8","\0a");
  R("UTF-7","UTF-8","\x7f");
  O("UTF-7","UTF-8","\xc2\xa3",2);
  O("UTF-7","UTF-8","\xc2\xa3",3);
  O("UTF-7","UTF-8","\xc2\xa3",4);
  O("UTF-7","UTF-8","\xc2\xa3",5);
  R("UTF-8","UTF-7","+AAA-");
  R("UTF-8","UTF-7","a\0b");
  R("UTF-8","UTF-7","+AKM.");
  R("UTF-8","UTF-7","+AK-");
  R("UTF-8","UTF-7","+ x");
  R("UTF-8","UTF-7","+2D3eAA");
  R("UTF-8","UTF-7","+AKMAow");
  R("UTF-8//IGNORE","UTF-7","a\x80z");
  R("UTF-8","ISO-2022-JP","\x1b$Bx");
  R("UTF-8","ISO-2022-JP","\x1b$B0! 0!");
  R("UTF-8","ISO-2022-JP","\x1b$B0!\n0!");
  R("","UTF-8","a\xc3\xa4");
  R("UTF-16LE","","\xc3\xa4");
  R("char//TRANSLIT","UTF-8","\xc3\xa4");
  differs();
  names();
  return 0;
}
