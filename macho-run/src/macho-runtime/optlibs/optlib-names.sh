# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# The optional libraries (see build-optlibs.sh): the names of OPTLIBS in build order, and which of them a runtime
# gets with CORE and OPTLIBS. Sourced by config.sh, build-all.sh and release.sh.
OPT_ALL="iconv ncurses edit bz2 lzma expat ffi sqlite3 xml2 curl security foundation"

# optlib_list <value of OPTLIBS>: print the selected names in build order, with what they need.
optlib_list() {
  local want=" " n out=
  for n in $(echo "$1" | tr ',' ' '); do
    case " all $OPT_ALL " in
      *" $n "*) want="$want$n " ;;
      *)
        echo "build.sh: unknown library '$n' in OPTLIBS (all, $OPT_ALL)" >&2
        return 1
        ;;
    esac
  done
  case "$want" in *" all "*) want=" $OPT_ALL " ;; esac
  case "$want" in *" edit "*) want="$want ncurses " ;; esac
  for n in $OPT_ALL; do
    case "$want" in *" $n "*) out="$out $n" ;; esac
  done
  echo "$out"
}

# optlib_options: check the values of CORE and OPTLIBS.
optlib_options() {
  case ${CORE:-0} in
    0 | 1) ;;
    *)
      echo "build.sh: CORE=$CORE: expected 0 or 1" >&2
      return 1
      ;;
  esac
  if [ "${CORE:-0}" = 1 ] && [ -n "${OPTLIBS:-}" ]; then
    echo "build.sh: CORE=1 and OPTLIBS=\"$OPTLIBS\" exclude each other: CORE=1 builds no optional library" >&2
    return 1
  fi
  [ -z "${OPTLIBS:-}" ] || optlib_list "$OPTLIBS" >/dev/null
}

# optlib_selection: set OPT_LIST to the libraries of the runtime of MACHO_RUN_PLATFORM, and OPT_MODE to
#   named    those of OPTLIBS; one that cannot be built is an error
#   default  all of them, for macOS without OPTLIBS and CORE=1; one that cannot be built is left out
#   core     none
optlib_selection() {
  optlib_options || return 1
  OPT_MODE=core OPT_LIST=
  if [ -n "${OPTLIBS:-}" ]; then
    OPT_MODE=named OPT_LIST=$(optlib_list "$OPTLIBS")
  elif [ "${CORE:-0}" != 1 ] && [ "$MACHO_RUN_PLATFORM" = macos ]; then
    OPT_MODE=default OPT_LIST=$(optlib_list all)
  fi
}

# The host programs that a library needs and a build without it may not.
optlib_programs() {
  case $1 in
    ncurses) echo make python3 ;;
    edit | ffi) echo make ;;
    lzma | expat | xml2) echo make xz ;;
    curl) echo make python3 xz ;;
    security) echo make ;;
    foundation) echo patch python3 ;;
  esac
}

# The stub of the SDK that a library stands in for.
optlib_stub() {
  case $1 in
    iconv) echo libiconv.2 ;;
    ncurses) echo libncurses.5.4 ;;
    edit) echo libedit.3 ;;
    bz2) echo libbz2.1.0 ;;
    lzma) echo liblzma.5 ;;
    expat) echo libexpat.1 ;;
    ffi) echo libffi ;;
    sqlite3) echo libsqlite3 ;;
    xml2) echo libxml2.2 ;;
    curl) echo libcurl.4 ;;
  esac
}
