#!/usr/bin/env bash
# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# relink-system.sh: after a change of macho-runtime/cxx/cxx-libc64.c only: compile it again into libc.a of the
# current platform (MACHO_RUN_ARCH=arm64, MACHO_RUN_PLATFORM) and link libsystem again.
set -e
export MACHO_RUN_ARCH=${MACHO_RUN_ARCH:-arm64}
. "$(dirname "$0")/../../env.sh"
export PATH=$CLANG_DIR:$PATH
O=$RT
CF="-target ${MACHO_RUN_ARCH}-apple-${MACHO_RUN_OS}${MACHO_RUN_RT_IOS:-$MACHO_RUN_VER}${MACHO_RUN_TSUF} -Wno-incompatible-sysroot -isysroot $SDK -O2 -g0 -Wall -fno-common -funwind-tables $(dwarf_unwind)"
clang $CF -w -ffreestanding -fno-builtin -c "$B/src/macho-runtime/cxx/cxx-libc64.c" -o "$O/obj/cxx-libc64.o"
llvm-ar rcs "$O/libc.a" "$O/obj/cxx-libc64.o"
export SDKROOT=$SDK
"$LD" -arch arm64 -static -e start_dyn $MACHO_RUN_LD_MIN "$MACHO_RUN_VER" $MACHO_RUN_LD_SDK -syslibroot "$SDK" \
  -pagezero_size 0 -image_base 0x200000000 "$O/dyld-start.o" -force_load "$O/libc.a" "$O/libhelpers.a" \
  -o "$O/libsystem" 2>&1 | grep -v "directory not found for option '-F" || true
