// Probes that were run on macOS 26: iconv byte orders, setlocale names, localeconv and nl_langinfo of C, en_US,
// de_DE and en_GB, mixed LC_ALL, UTF-8 limits and wcscmp. The expected output is what macOS printed
// (locale-mac1.expected), except for the LC_TIME strings of de_DE, which are those of the data of the
// emulator. Two lines are not part of it: macOS converts UTF-32 input of
// 0x41000000 to a 6 byte UTF-8 sequence, and strcoll in en_US.UTF-8 is in locale-coll.c.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <locale.h>
#include <langinfo.h>
#include <iconv.h>
#include <wchar.h>
#include <wctype.h>
#include <limits.h>
static void hex(const char *p, size_t n){for(size_t i=0;i<n;i++)printf("%02x",(unsigned char)p[i]);}
static void conv(const char *to,const char *from,const char *in,size_t n){
  iconv_t cd=iconv_open(to,from); printf("iconv %s<-%s: ",to,from);
  if(cd==(iconv_t)-1){printf("open fail\n");return;}
  char out[64];char*ip=(char*)in,*op=out;size_t il=n,ol=sizeof out;
  size_t r=iconv(cd,&ip,&il,&op,&ol); if(r==(size_t)-1)printf("err ");
  hex(out,op-out);printf("\n");iconv_close(cd);}
static void q(const char*s){printf("%s ",s);for(;*s;s++)printf("%02x",(unsigned char)*s);}
static void lc(void){struct lconv*l=localeconv();
  printf("  dp=");q(l->decimal_point);printf(" ts=");q(l->thousands_sep);printf(" grp=");q(l->grouping);
  printf(" ics=");q(l->int_curr_symbol);printf(" cs=");q(l->currency_symbol);printf(" mdp=");q(l->mon_decimal_point);
  printf(" mts=");q(l->mon_thousands_sep);printf(" mgrp=");q(l->mon_grouping);printf(" ps=");q(l->positive_sign);
  printf(" ns=");q(l->negative_sign);printf("\n  ifd=%d fd=%d pcsp=%d psbs=%d ncsp=%d nsbs=%d pssp=%d nssp=%d icsp=%d isbs=%d incsp=%d insbs=%d ipssp=%d inssp=%d\n",
  l->int_frac_digits,l->frac_digits,l->p_cs_precedes,l->p_sep_by_space,l->n_cs_precedes,l->n_sep_by_space,l->p_sign_posn,l->n_sign_posn,
  l->int_p_cs_precedes,l->int_p_sep_by_space,l->int_n_cs_precedes,l->int_n_sep_by_space,l->int_p_sign_posn,l->int_n_sign_posn);}
static void li(void){int it[]={CODESET,D_T_FMT,D_FMT,T_FMT,T_FMT_AMPM,AM_STR,PM_STR,DAY_1,ABDAY_1,MON_1,ABMON_1,ERA,ERA_D_FMT,ALT_DIGITS,ERA_D_T_FMT,ERA_T_FMT,RADIXCHAR,THOUSEP,YESEXPR,NOEXPR,CRNCYSTR,D_MD_ORDER};
  const char*nm[]={"CODESET","D_T_FMT","D_FMT","T_FMT","T_FMT_AMPM","AM","PM","DAY_1","ABDAY_1","MON_1","ABMON_1","ERA","ERA_D_FMT","ALT_DIGITS","ERA_D_T_FMT","ERA_T_FMT","RADIX","THOUSEP","YESEXPR","NOEXPR","CRNCYSTR","D_MD_ORDER"};
  for(unsigned i=0;i<sizeof it/sizeof*it;i++)printf("  %s=[%s]\n",nm[i],nl_langinfo(it[i]));}
int main(void){
  conv("UTF-16","UTF-8","A",1); conv("UTF-32","UTF-8","A",1);
  conv("UTF-8","UTF-16","\x41\x00",2); conv("UTF-8","UTF-16","\x00\x41",2);
  conv("UTF-8","UTF-32","\0\0\0\x41",4);
  conv("UTF-8","UTF-16","\xff\xfe\x41\x00",4); conv("UTF-8","UTF-16","\xfe\xff\x00\x41",4);
  conv("UCS-2","UTF-8","A",1); conv("UCS-4","UTF-8","A",1); conv("WCHAR_T","UTF-8","A",1);
  conv("ASCII//TRANSLIT","UTF-8","\xc3\xa4",2); conv("ISO-8859-1","UTF-8","\xe2\x82\xac",3);
  const char*names[]={"C","POSIX","","UTF-8","C.UTF-8","C.utf8","en_US.UTF-8","en_US.utf8","en_US","de_DE.UTF-8","de_AT.UTF-8","xx_YY.UTF-8","en_US.UTF-8@euro","en_GB.UTF-8","fr_FR.ISO8859-1",NULL};
  for(int i=0;names[i];i++){char*r=setlocale(LC_ALL,names[i]);printf("setlocale(%s)=%s MB_CUR_MAX=%d\n",names[i],r?r:"NULL",r?(int)MB_CUR_MAX:-1);setlocale(LC_ALL,"C");}
  const char*show[]={"C","en_US.UTF-8","de_DE.UTF-8","en_GB.UTF-8",NULL};
  for(int i=0;show[i];i++){if(!setlocale(LC_ALL,show[i]))continue;printf("== %s\n",show[i]);lc();li();}
  setlocale(LC_ALL,"C");printf("C LC_ALL mixed: ");setlocale(LC_NUMERIC,"de_DE.UTF-8");printf("%s\n",setlocale(LC_ALL,NULL));
  setlocale(LC_ALL,"en_US.UTF-8");
  const char*mb[]={"\xf4\x90\x80\x80","\xf8\x88\x80\x80\x80","\xc0\x80","\xed\xa0\x80","\xf4\x8f\xbf\xbf",NULL};
  for(int i=0;mb[i];i++){wchar_t w=0;mbstate_t st;memset(&st,0,sizeof st);size_t r=mbrtowc(&w,mb[i],strlen(mb[i]),&st);printf("mbrtowc[%d]=%ld w=%x\n",i,(long)r,(unsigned)w);}
  {char b[8];mbstate_t st;memset(&st,0,sizeof st);size_t r=wcrtomb(b,0x110000,&st);printf("wcrtomb(110000)=%ld\n",(long)r);}
  printf("wcscmp=%d %d\n",wcscmp(L"a",L"b"),wcscmp(L"\x80000000",L"a"));
  setlocale(LC_ALL,"C");{wchar_t w;size_t r=mbrtowc(&w,"\xe4",1,NULL);printf("C mbrtowc(e4)=%ld w=%x MB_CUR_MAX=%d\n",(long)r,(unsigned)w,(int)MB_CUR_MAX);}
  return 0;}
