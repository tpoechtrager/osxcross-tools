/* <vis.h> of the SDK, with the flags that the older ones lack (the values are the same in all). */
#include_next <vis.h>

#ifndef VIS_OCTAL
#define VIS_OCTAL 0x0001
#endif
#ifndef VIS_CSTYLE
#define VIS_CSTYLE 0x0002
#endif
#ifndef VIS_SP
#define VIS_SP 0x0004
#endif
#ifndef VIS_TAB
#define VIS_TAB 0x0008
#endif
#ifndef VIS_NL
#define VIS_NL 0x0010
#endif
#ifndef VIS_WHITE
#define VIS_WHITE (VIS_SP | VIS_TAB | VIS_NL)
#endif
#ifndef VIS_SAFE
#define VIS_SAFE 0x0020
#endif
#ifndef VIS_DQ
#define VIS_DQ 0x8000
#endif
#ifndef VIS_NOSLASH
#define VIS_NOSLASH 0x0040
#endif
#ifndef VIS_HTTP1808
#define VIS_HTTP1808 0x0080
#endif
#ifndef VIS_HTTPSTYLE
#define VIS_HTTPSTYLE 0x0080
#endif
#ifndef VIS_GLOB
#define VIS_GLOB 0x0100
#endif
#ifndef VIS_MIMESTYLE
#define VIS_MIMESTYLE 0x0200
#endif
#ifndef VIS_HTTP1866
#define VIS_HTTP1866 0x0400
#endif
#ifndef VIS_NOESCAPE
#define VIS_NOESCAPE 0x0800
#endif
#ifndef VIS_SHELL
#define VIS_SHELL 0x2000
#endif
#ifndef VIS_META
#define VIS_META (VIS_WHITE | VIS_GLOB | VIS_SHELL)
#endif
#ifndef VIS_NOLOCALE
#define VIS_NOLOCALE 0x4000
#endif
#ifndef UNVIS_VALID
#define UNVIS_VALID 1
#endif
#ifndef UNVIS_VALIDPUSH
#define UNVIS_VALIDPUSH 2
#endif
#ifndef UNVIS_NOCHAR
#define UNVIS_NOCHAR 3
#endif
#ifndef UNVIS_SYNBAD
#define UNVIS_SYNBAD -1
#endif
#ifndef UNVIS_ERROR
#define UNVIS_ERROR -2
#endif
#ifndef UNVIS_END
#define UNVIS_END _VIS_END
#endif
