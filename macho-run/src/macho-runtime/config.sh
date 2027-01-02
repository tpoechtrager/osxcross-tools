# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# Sourced by build.sh and build-all.sh after env.sh: what decides which files a runtime gets, apart from the sources.
# build.sh writes it to <runtime directory>.config when the runtime is complete; build-all.sh builds a runtime again
# whose file is missing or differs.
runtime_config() {
  . "$B/src/macho-runtime/optlibs/optlib-names.sh"
  optlib_selection || return 1
  printf '%s\n' "arch=$MACHO_RUN_ARCH" "platform=$MACHO_RUN_PLATFORM" "sdk=$SDK" "sdk-version=${SDK_VERSION:-}" \
    "OBJC=${OBJC:-1}" "COREFOUNDATION=${COREFOUNDATION:-1}" "LIBCXX=${LIBCXX:-1}" "LIBSTDCXX=${LIBSTDCXX:-1}" \
    "ZLIB=${ZLIB:-1}" \
    "OPTLIBS=$(echo $OPT_LIST)"
  # A default build may leave libraries out, OPTLIBS=all does not: it has to build again.
  [ "$OPT_MODE" != default ] || echo "OPTLIBS-DEFAULT=1"
}
