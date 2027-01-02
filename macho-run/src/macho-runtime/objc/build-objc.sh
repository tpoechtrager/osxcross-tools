# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# Sourced by build.sh for arm64, arm64e, arm64_32 and x86_64 unless OBJC=0 or LIBCXX=0: build the Objective-C runtime
# (objc-runtime.c, NSObject.m, os-objects.m) as /usr/lib/libobjc.A.dylib in place of the stand-in (usrlib/objc.c). It
# needs libc++abi.dylib for exceptions. The file objc-runtime in the runtime directory tells selftest.sh that the
# runtime is the real one.
# It uses the variables and functions of build.sh: O, CF, MACHO_RUN_ARCH, par, wait_jobs, run, step, LD, SDK.
step "Objective-C runtime"
OBJC_SRC=$B/src/macho-runtime/objc
mkdir -p "$O/objcobj"
MSG=objc-msg-arm64.S
[ "$MACHO_RUN_ARCH" = x86_64 ] && MSG=objc-msg-x86_64.S
par clang $CF -c "$OBJC_SRC/objc-runtime.c" -o "$O/objcobj/objc-runtime.o"
par clang $CF -c "$OBJC_SRC/objc-exception.c" -o "$O/objcobj/objc-exception.o"
par clang $CF -c "$OBJC_SRC/$MSG" -o "$O/objcobj/objc-msg.o"
par clang $CF -fno-objc-arc -c "$OBJC_SRC/NSObject.m" -o "$O/objcobj/NSObject.o"
par clang $CF -fno-objc-arc -c "$OBJC_SRC/os-objects.m" -o "$O/objcobj/os-objects.o"
wait_jobs
rm -f "$O/libobjc.A.dylib"
SDKROOT=$SDK run "$LD" -arch "$MACHO_RUN_ARCH" -dylib -install_name /usr/lib/libobjc.A.dylib -current_version 228 \
  -compatibility_version 1 $MACHO_RUN_LD_MIN "$MACHO_RUN_VER" $MACHO_RUN_LD_SDK -syslibroot "$SDK" -no_warn_inits "$O"/objcobj/*.o \
  "$O/libc++abi.dylib" -lSystem -o "$O/libobjc.A.dylib" 2>&1 | grep -v "directory not found for option '-F" || true
[ -f "$O/libobjc.A.dylib" ] || {
  echo "build.sh: cannot link libobjc.A.dylib" >&2
  exit 1
}
touch "$O/objc-runtime"
