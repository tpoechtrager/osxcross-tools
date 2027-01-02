# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# libffi 3.8.3 as libffi.dylib. Closures on arm and arm64 use Darwin's trampoline tables: a page of code of the
# library is mapped a second time with vm_remap.
# With arm64e the closures of this version fail an authentication. A program for arm64e gets the arm64 library, and
# then runs without pointer authentication.
[ "$MACHO_RUN_ARCH" = arm64e ] && return 0
opt_fetch libffi-3.8.3.tar.gz ec4eced49619165c5a18a66b00a0a501250e74eb1b0e7b6547c8beabf95a98e2 \
  https://github.com/libffi/libffi/releases/download/v3.8.3/libffi-3.8.3.tar.gz
opt_license libffi "$OPT_SRC/LICENSE"
FFI_B=$OPTB/ffi
opt_configure "$FFI_B" "$OPT_SRC" --disable-shared --enable-static --disable-docs --disable-multi-os-directory \
  --disable-exec-static-tramp >"$OPTB/ffi-configure.log"
opt_make "$FFI_B" >"$OPTB/ffi-make.log"
opt_dylib libffi.dylib 32 1 -force_load "$(find "$FFI_B" -name libffi.a -path '*.libs*' | head -1)"
