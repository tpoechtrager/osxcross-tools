/* arm64e, included first (-include): CoreFoundation signs the entries of its table of Objective-C classes when Foundation
   registers them. This build has no such classes, so the entries stay 0 without a signature. */
#include <ptrauth.h>
#undef ptrauth_auth_data
#define ptrauth_auth_data(value, key, data)                                                                            \
  __extension__({                                                                                                      \
    void* emu_value = (value);                                                                                         \
    emu_value ? __builtin_ptrauth_auth(emu_value, key, data) : emu_value;                                              \
  })
