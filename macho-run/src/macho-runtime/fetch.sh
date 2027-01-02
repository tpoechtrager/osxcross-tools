# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# Sourced by the scripts that download source archives into tmp/, and by recipes of src/loader/Makefile. Their shell
# may not be bash, which leaves this file no way to find its own directory: they set FETCH_SH_DIR to it.
[ -z "${BASH_SOURCE:-}" ] || FETCH_SH_DIR=$(dirname "$BASH_SOURCE")
# Absolute, as callers may change the directory.
FETCH_SH_DIR=$(cd "${FETCH_SH_DIR:-.}" && pwd)

# shasum_build: build the shasum of common/tools/ into the tmp directory and print its path. Only for a system without
# sha256sum, shasum and sha256: nothing else of macho-run uses common/.
shasum_build() {
  local script=$FETCH_SH_DIR/../../../common/tools/build-shasum.sh cxx=${HOST_CXX:-} jobs
  if [ ! -f "$script" ]; then
    echo "build.sh: there is no sha256sum, shasum or sha256, and $script, which builds one, is missing" >&2
    return 1
  fi
  if [ -z "$cxx" ]; then
    cxx=c++
    command -v c++ >/dev/null 2>&1 || cxx=clang++
  fi
  jobs=$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)
  # The MAKEFLAGS of a make that runs this would pass its variables, such as CXX, on to the build of the tool.
  MAKEFLAGS=-j$jobs MFLAGS='' HOST_CXX=$cxx sh "$script" "${MACHO_RUN_TMP:-$FETCH_SH_DIR/../../tmp}/shasum" build.sh
}

# sha256_of <file>: print its SHA-256. Fails, with nothing on stdout, if it cannot be computed.
sha256_of() {
  local sum tool
  if command -v sha256sum >/dev/null 2>&1; then
    sum=$(sha256sum "$1") || return 1
  elif command -v shasum >/dev/null 2>&1; then
    sum=$(shasum -a 256 "$1") || return 1
  elif command -v sha256 >/dev/null 2>&1; then
    sum=$(sha256 -q "$1") || return 1
  else
    tool=$(shasum_build) || return 1
    sum=$("$tool" "$1") || return 1
  fi
  sum=${sum%% *}
  [ -n "$sum" ] && echo "$sum"
}

# fetch_archive <file> <sha256> <url>...: download <file> from the first URL that has it, unless it is there with this
# SHA-256. It is downloaded under a name of its own and renamed when the checksum is right, so that builds that run at
# the same time never see a partial file. If no SHA-256 can be computed, it stops without trying the other URLs.
fetch_archive() {
  local f=$1 sum=$2 u t got
  shift 2
  if [ -z "$sum" ]; then
    echo "build.sh: no SHA-256 to check $f against" >&2
    return 1
  fi
  if [ -f "$f" ]; then
    got=$(sha256_of "$f") || {
      echo "build.sh: cannot compute the SHA-256 of $f" >&2
      return 1
    }
    [ "$got" = "$sum" ] && return 0
  fi
  t=$(mktemp "$f.XXXXXX") || return 1
  for u in "$@"; do
    echo "Fetching $u" >&2
    curl -fsSL -o "$t" "$u" || continue
    got=$(sha256_of "$t") || {
      echo "build.sh: cannot compute the SHA-256 of the download of $f, it is not used" >&2
      break
    }
    if [ "$got" = "$sum" ]; then
      chmod 644 "$t" && mv -f "$t" "$f"
      return
    fi
    echo "build.sh: $u has the wrong checksum ($got)" >&2
  done
  rm -f "$t"
  return 1
}

# install_dir <directory> <destination> <file>: rename a complete directory, which has <file>, to <destination>.
# Builds that run at the same time may do this too: a complete destination is never removed.
install_dir() {
  chmod 755 "$1"
  # A destination without <file> is left over from an interrupted extraction.
  if [ -d "$2" ] && [ ! -f "$2/$3" ]; then rm -rf "$2"; fi
  [ -d "$2" ] || mv "$1" "$2" 2>/dev/null || true
  rm -rf "$1" "$2/${1##*/}" # mv into a destination that appeared meanwhile
  [ -f "$2/$3" ]
}
