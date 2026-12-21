/* What the iPhoneOS 4.2 SDK (armv6) lacks of newer Darwin headers, with the values of Darwin. The C library has
   these functions and flags. */
#include <fcntl.h>
#include <stdint.h>
#include <sys/event.h>

#ifndef O_CLOEXEC
#define O_CLOEXEC 0x01000000
#endif
#ifndef NOTE_SECONDS
#define NOTE_SECONDS 0x00000001
#define NOTE_USECONDS 0x00000002
#define NOTE_NSECONDS 0x00000004
#define NOTE_ABSOLUTE 0x00000008
#endif
#ifndef NOTE_MACH_CONTINUOUS_TIME
#define NOTE_MACH_CONTINUOUS_TIME 0x00000080
#endif
#ifndef NOTE_MACHTIME
#define NOTE_MACHTIME 0x00000100
#endif
#ifndef EVFILT_USER
#define EVFILT_USER (-10)
#define NOTE_FFNOP 0x00000000
#define NOTE_FFAND 0x40000000
#define NOTE_FFOR 0x80000000
#define NOTE_FFCOPY 0xc0000000
#define NOTE_FFCTRLMASK 0xc0000000
#define NOTE_FFLAGSMASK 0x00ffffff
#define NOTE_TRIGGER 0x01000000
#endif
#ifndef EV_RECEIPT
#define EV_RECEIPT 0x0040
#endif
uint64_t mach_continuous_time(void);
int dprintf(int fd, const char* fmt, ...);
