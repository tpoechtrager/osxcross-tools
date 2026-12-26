// ptrauth.h for the test programs with Clang 18 and older, which do not have it. Without signed pointers, stripping
// and signing return the pointer.
#ifdef __arm64e__
#error arm64e needs the ptrauth.h of Clang 21 or later
#endif
#define ptrauth_strip(value, key) (value)
#define ptrauth_sign_unauthenticated(value, key, data) (value)
