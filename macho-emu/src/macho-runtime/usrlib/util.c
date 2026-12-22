// /usr/lib/libutil.dylib: programs link it by name, and the SDK exports openpty, forkpty and login_tty from
// libSystem, so the library itself is empty (libc/bsd-gaps.c has the functions).
__attribute__((visibility("default"))) int emu_libutil_stand_in;
