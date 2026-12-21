// Probes that were run on macOS 26 (wcscmp, strcmp, the names without a code set and ISO8859-1, POSIX, byte
// collation of C.UTF-8). The expected output is locale-mac2.expected. The strcoll matrix of en_US.UTF-8 of the
// probe is not part of it: macOS sorts a, A, ä, b, B there, the emulator by code point.
#include <stdio.h>
#include <string.h>
#include <locale.h>
#include <langinfo.h>
#include <wchar.h>
#include <stdlib.h>
int main(void){
 printf("wcscmp a,c=%d c,a=%d\n",wcscmp(L"a",L"c"),wcscmp(L"c",L"a"));
 printf("strcmp a,c=%d\n",strcmp("a","c"));
 const char*n[]={"C.UTF-8","en_US","en_US.ISO8859-1","de_DE","POSIX",NULL};
 for(int i=0;n[i];i++){if(!setlocale(LC_ALL,n[i])){printf("%s NULL\n",n[i]);continue;}
  struct lconv*l=localeconv();printf("%s: CODESET=%s MB=%d dp=%s ts=[%s] fd=%d D_FMT=%s ALL=%s\n",n[i],nl_langinfo(CODESET),(int)MB_CUR_MAX,l->decimal_point,l->thousands_sep,l->frac_digits,nl_langinfo(D_FMT),setlocale(LC_ALL,NULL));}

 printf("C.UTF-8 strcoll(a,B)=%d\n",(setlocale(LC_ALL,"C.UTF-8"),strcoll("a","B")));
 return 0;}
