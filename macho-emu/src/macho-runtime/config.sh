# Sourced by build.sh and build-all.sh after env.sh: what decides which files a runtime gets, apart from the sources.
# build.sh writes it to <runtime directory>.config when the runtime is complete; build-all.sh builds a runtime again
# whose file is missing or differs.
runtime_config() {
  local libs=
  if [ -n "${OPTLIBS:-}" ]; then
    . "$B/src/macho-runtime/optlibs/optlib-names.sh"
    libs=$(optlib_list "$OPTLIBS") || return 1
  fi
  printf '%s\n' "arch=$EMU_ARCH" "platform=$EMU_PLATFORM" "sdk=$SDK" "sdk-version=${SDK_VERSION:-}" \
    "OBJC=${OBJC:-1}" "COREFOUNDATION=${COREFOUNDATION:-1}" "LIBCXX=${LIBCXX:-1}" "ZLIB=${ZLIB:-1}" \
    "OPTLIBS=$(echo $libs)"
}
