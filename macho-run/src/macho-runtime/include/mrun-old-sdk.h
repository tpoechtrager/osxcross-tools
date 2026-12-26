/* What old SDKs (iPhoneOS 4.2 for armv6, macOS 10.12 for i386) lack and the C library has: include it after the headers
   of the SDK. The values are those of later SDKs. fork is marked unavailable on watchOS; the C library has it there as
   well, as mrun_c_fork. */
#ifndef MRUN_OLD_SDK_H
#define MRUN_OLD_SDK_H
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#ifndef O_CLOEXEC
#define O_CLOEXEC 0x01000000
#endif
#ifndef AT_FDCWD
#define AT_FDCWD -2
#define AT_SYMLINK_NOFOLLOW 0x20
#endif
#ifndef UTIME_OMIT
#define UTIME_OMIT -2
#endif
#ifndef CLOCK_MONOTONIC
#define CLOCK_MONOTONIC 6
extern int clock_gettime(int, struct timespec*);
#endif

extern DIR* fdopendir(int);
extern int openat(int, const char*, int, ...);
extern int fstatat(int, const char*, struct stat*, int);
extern int futimens(int, const struct timespec[2]);
extern int utimensat(int, const char*, const struct timespec[2], int);
extern int ptsname_r(int, char*, size_t);
extern pid_t mrun_c_fork(void) __asm("_fork");
#endif
