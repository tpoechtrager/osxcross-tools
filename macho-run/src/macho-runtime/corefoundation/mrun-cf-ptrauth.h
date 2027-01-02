/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* arm64e, included first (-include): CoreFoundation signs the entries of its table of Objective-C classes when Foundation
   registers them. This build has no such classes, so the entries stay 0 without a signature. */
#include <ptrauth.h>
#undef ptrauth_auth_data
#define ptrauth_auth_data(value, key, data)                                                                            \
  __extension__({                                                                                                      \
    void* mrun_value = (value);                                                                                        \
    mrun_value ? __builtin_ptrauth_auth(mrun_value, key, data) : mrun_value;                                           \
  })
