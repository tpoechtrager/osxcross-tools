// /usr/lib/libutil.dylib: programs link it by name, and the SDK exports openpty, forkpty and login_tty from
// libSystem, so the library itself is empty (libc/io/pty.c has the functions).
__attribute__((visibility("default"))) int mrun_libutil_stand_in;
