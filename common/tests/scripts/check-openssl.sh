#!/bin/sh
#
# Checks how the build chooses OpenSSL or LibreSSL (crypto/crypto.mk): it is
# used if it works, and a default build never fails because of it. The script
# builds a small program with the crypto library in a temporary directory.
#
# Usage: check-openssl.sh [<C++ compiler>]
#        (default: CXX, else clang++, else g++)
#
#   OPENSSL_CFLAGS, OPENSSL_LIBS   the OpenSSL to test with (default: the one of
#                                  the system)
#   JOBS=<num>                     parallel jobs (default: one for each
#                                  processor)
#   KEEP=1                         keep the temporary directory

repo=$(cd "$(dirname "$0")/../../.." && pwd) || exit 1
cxx=${1:-${CXX:-$(command -v clang++ || echo g++)}}
jobs=${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)}
if command -v gmake >/dev/null 2>&1; then gnuMake=gmake; else gnuMake=make; fi

work=$(mktemp -d "${TMPDIR:-/tmp}/check-openssl.XXXXXX") || exit 1
work=$(cd "$work" && pwd -P) || exit 1
if [ "${KEEP:-0}" = 1 ]; then
  echo "temporary directory: $work"
else
  trap 'rm -rf "$work"' EXIT
  trap 'exit 1' HUP INT TERM
fi
out=$work/out
failures=0
mkdir -p "$work/bin" "$work/lib" || exit 1

# The compiler of the builds. The files "hang" and "fail-link" in $work make it
# hang with openssl.cpp, and fail when it links the program with OpenSSL.
cat > "$work/cxx" <<EOF
#!/bin/sh
work='$work'
real='$cxx'
EOF
cat >> "$work/cxx" <<'EOF'
case " $* " in
*"/openssl/openssl.cpp "*)
  # Not exec: a process of its own, as compilers start them.
  [ ! -f "$work/hang" ] || {
    sleep 987654 &
    sh -c 'sleep 987654 & sh -c "sleep 987654; :"; :'
  } ;;
*" -o $work/program "*-lcrypto*|*" -o $work/program "*/libcrypto.*)
  [ ! -f "$work/fail-link" ] || {
    echo "cxx: this link fails" >&2
    exit 1
  } ;;
esac
exec $real "$@"
EOF
chmod +x "$work/cxx" || exit 1

cat > "$work/program.cpp" <<'EOF'
#include <cstdio>

#include "common/crypto/crypto.h"

int main() {
#ifdef BROKEN_PROGRAM
  extern void missing();
  missing();
#endif
  const crypto::Backend &backend = crypto::getBackend();
  const crypto::Bytes hash = crypto::hash(crypto::SHA256, "abc", 3);
  std::printf("%s %02x%02x\n", backend.getName(), hash[0], hash[1]);
  return 0;
}
EOF

# As the Makefile of a tool.
cat > "$work/Makefile" <<EOF
COMMON := $repo/common
ROOT := $work
EOF
cat >> "$work/Makefile" <<'EOF'
CXXFLAGS ?= -O0
export CRYPTO_APPLE_CERTS = 0
COMMON_LIB_OBJ = $(ROOT)/obj
COMMON_MODULES = crypto
COMMON_LIB_CXXFLAGS = $(CXXFLAGS)
V = 0
all: $(ROOT)/program
include $(COMMON)/library.mk
$(ROOT)/.link: export LINK_CONFIG = $(COMMON_LIBS)|$(COMMON_LIB_LIBS)|$(LDFLAGS)
$(ROOT)/.link: FORCE
	@printf '%s\n' "$$LINK_CONFIG" | cmp -s - $@ || \
	  printf '%s\n' "$$LINK_CONFIG" > $@
$(ROOT)/program.o: $(ROOT)/program.cpp FORCE
	$(CXX) -std=c++11 -Wall -Wextra $(CXXFLAGS) $(PROGRAM_FLAGS) \
	  -I$(COMMON)/.. -c -o $@ $<
$(ROOT)/program: $(ROOT)/program.o $(COMMON_LIBS) $(ROOT)/.link
	$(COMMON_LINK)$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $< $(COMMON_LIBS) \
	  $(COMMON_LIB_LIBS) $(PLATFORM_LIBS) $(COMMON_LINK_AGAIN)
EOF

# build <make arguments>: a build in a clean environment.
path=$PATH
build() {
  rm -f "$work/program"
  env -i PATH="$path" HOME="$HOME" TMPDIR="${TMPDIR:-/tmp}" LC_ALL=C \
    "$gnuMake" --no-print-directory -C "$work" -j"$jobs" CXX="$work/cxx" \
    "$@" > "$out" 2>&1
}

fail() {
  echo "FAIL $1"
  tail -n 20 "$out" | sed 's/^/     /'
  failures=$((failures + 1))
}

# expect <title> <backend> <text of the output>: the build worked, and the
# program uses the backend.
expect() {
  if [ "$("$work/program" 2>&1)" != "$2 ba78" ]; then
    fail "$1: the program prints '$("$work/program" 2>&1)', expected $2"
  elif ! grep -qF -e "$3" "$out"; then
    fail "$1: no '$3' in the output"
  else
    echo "ok   $1"
  fi
}

skip() { echo "skip $1"; }

if [ -z "${OPENSSL_CFLAGS+x}" ]; then
  OPENSSL_CFLAGS=$(pkg-config --cflags libcrypto 2>/dev/null)
fi
if [ -z "${OPENSSL_LIBS+x}" ]; then
  OPENSSL_LIBS=$(pkg-config --libs libcrypto 2>/dev/null) ||
    OPENSSL_LIBS=-lcrypto
fi
openssl() { build OPENSSL_CFLAGS="$OPENSSL_CFLAGS" OPENSSL_LIBS="$OPENSSL_LIBS" "$@"; }

# Whether this system has an OpenSSL that has to be used, found without the
# code of the build: OpenSSL 3.0 or LibreSSL 3.4.1 and later. Without it, the
# cases that need one are skipped.
cat > "$work/version.cpp" <<'EOF'
#include <cstdio>
#include <openssl/crypto.h>
int main() {
#ifdef LIBRESSL_VERSION_NUMBER
  std::puts(OpenSSL_version(OPENSSL_VERSION));
  return LIBRESSL_VERSION_NUMBER >= 0x3040100fL ? 0 : 1;
#else
  std::puts(OpenSSL_version(OPENSSL_VERSION));
  return OPENSSL_VERSION_NUMBER >= 0x30000000L ? 0 : 1;
#endif
}
EOF
usable=
if eval "$cxx $OPENSSL_CFLAGS -o '$work/version' '$work/version.cpp' \
    $OPENSSL_LIBS" > /dev/null 2>&1; then
  if installed=$("$work/version" 2>&1); then usable=1; fi
  echo "OpenSSL to test with: $installed"
fi

openssl
if [ -n "$usable" ]; then
  # A missing legacy provider is the only reason to do without it.
  if grep -q '^crypto: builtin (the OpenSSL self-test failed: RC2' "$out"; then
    expect "$installed without RC2 is not used" builtin RC2
    usable=
  else
    expect "$installed is used" openssl "crypto: openssl ($installed)"
  fi
else
  expect "no usable OpenSSL" builtin "crypto: builtin ("
fi

if [ -n "$usable" ]; then
  openssl
  if grep -q "checking the OpenSSL backend\|  CXX\|  AR" "$out"; then
    fail "no change: something was compiled"
  else
    expect "no change: nothing is compiled" openssl "crypto: openssl ("
  fi

  openssl CXXFLAGS="-O0 -Werror"
  expect "-Werror" openssl "crypto: openssl ("
fi

# Headers that are not there, too old, or not those of the library.
mkdir -p "$work/none/openssl" "$work/old/openssl" "$work/other/openssl"
echo '#include "no-such-file.h"' > "$work/none/openssl/opensslv.h"
cat > "$work/old/openssl/opensslv.h" <<'EOF'
#define OPENSSL_VERSION_NUMBER 0x1010117fL
#define OPENSSL_VERSION_TEXT "OpenSSL 1.1.1w  11 Sep 2023"
EOF
cat > "$work/other/openssl/opensslv.h" <<'EOF'
#pragma GCC system_header
#include_next <openssl/opensslv.h>
#undef OPENSSL_VERSION_MAJOR
#define OPENSSL_VERSION_MAJOR 9
#undef LIBRESSL_VERSION_TEXT
#define LIBRESSL_VERSION_TEXT "LibreSSL 1.2.3"
EOF

build OPENSSL_CFLAGS="-I$work/none" OPENSSL_LIBS="$OPENSSL_LIBS"
expect "no headers" builtin "crypto: builtin (no headers of OpenSSL)"
build OPENSSL_CFLAGS="-I$work/old" OPENSSL_LIBS="$OPENSSL_LIBS"
expect "OpenSSL 1.1.1" builtin "11 Sep 2023 is older than 3.0"

if [ -n "$usable" ]; then
  build OPENSSL_CFLAGS="-I$work/other $OPENSSL_CFLAGS" \
    OPENSSL_LIBS="$OPENSSL_LIBS"
  expect "headers of another version" builtin "the headers are those of"

  build OPENSSL_CFLAGS="$OPENSSL_CFLAGS" OPENSSL_LIBS=-lno-such-crypto
  expect "no library" builtin "cannot link with these OPENSSL_LIBS"
fi

# The library that the linker takes, in a directory of its own.
library=
if [ -n "$usable" ]; then
  for flag in $OPENSSL_LIBS; do
    for name in libcrypto.so libcrypto.dylib; do
      case $flag in
      -L*) [ ! -f "${flag#-L}/$name" ] || library=${flag#-L}/$name ;;
      */"$name") library=$flag ;;
      esac
    done
  done
  for name in libcrypto.so libcrypto.dylib; do
    [ -n "$library" ] || library=$($cxx -print-file-name=$name)
    # The compiler prints only the name if it does not find it.
    case $library in */*) ;; *) library= ;; esac
  done
fi

if [ -n "$library" ]; then
  # The other flags stay, such as an -rpath.
  others=$(printf '%s\n' "$OPENSSL_LIBS" | sed 's/-lcrypto//')
  kept() {
    build OPENSSL_CFLAGS="$OPENSSL_CFLAGS" \
      OPENSSL_LIBS="$work/lib/crypto.so $others"
  }
  ln -s "$library" "$work/lib/crypto.so"
  kept
  expect "a library in another place" openssl "crypto: openssl ("
  mv "$work/lib/crypto.so" "$work/lib/away"
  kept
  expect "the library was removed" builtin "cannot link with these OPENSSL_LIBS"
  mv "$work/lib/away" "$work/lib/crypto.so"
  kept
  expect "the library is back" openssl "crypto: openssl ("

  # The architecture in the ELF header, which nothing uses.
  if [ "$(dd if="$library" bs=1 skip=1 count=3 2>/dev/null)" = ELF ]; then
    rm "$work/lib/crypto.so"
    cp "$library" "$work/lib/crypto.so" && chmod u+w "$work/lib/crypto.so"
    printf '\231\231' |
      dd of="$work/lib/crypto.so" bs=1 seek=18 conv=notrunc 2>/dev/null
    kept
    expect "a library of another architecture" builtin \
      "cannot link with these OPENSSL_LIBS"
  else
    skip "a library of another architecture: not ELF"
  fi

  static=${library%.*}.a
  if [ -f "$static" ]; then
    # Not every system has a libdl.
    dl=
    [ "$(uname -s)" != Linux ] || dl=-ldl
    build OPENSSL_CFLAGS="$OPENSSL_CFLAGS" \
      OPENSSL_LIBS="$static $dl -pthread"
    expect "a static library" openssl "crypto: openssl ("
  else
    skip "a static library: no $static"
  fi
elif [ -n "$usable" ]; then
  skip "a library that is removed: its file was not found"
fi

if [ -n "$usable" ]; then
  : > "$work/fail-link"
  openssl
  expect "the link of the program fails" builtin "building it once more"
  rm "$work/fail-link"
  openssl
  expect "the link works again" openssl "crypto: openssl ("

  # The object is kept, so the compiler has to run with other flags.
  : > "$work/hang"
  openssl CXXFLAGS="-O0 -DHANG" OPENSSL_PROBE_SECONDS=2
  expect "a compiler that hangs" builtin "took more than 2 seconds"
  rm "$work/hang"
  if ps -A -o args= 2>/dev/null | grep -q '^sleep 98765[4]'; then
    fail "a compiler that hangs: it still runs"
  fi
fi

# Without pkg-config, and without a variable for OpenSSL.
printf '#!/bin/sh\nexit 127\n' > "$work/bin/pkg-config"
chmod +x "$work/bin/pkg-config"
path=$work/bin:$PATH
build
if grep -q '^crypto: openssl' "$out"; then
  expect "no pkg-config" openssl "crypto: openssl ("
else
  expect "no pkg-config" builtin "crypto: builtin ("
fi
path=$PATH

# ENABLE_OPENSSL=1 shows the errors, and an error that has nothing to do with
# OpenSSL is not hidden.
if build ENABLE_OPENSSL=1 OPENSSL_CFLAGS="-I$work/none"; then
  fail "ENABLE_OPENSSL=1 without OpenSSL is not an error"
else
  echo "ok   ENABLE_OPENSSL=1 without OpenSSL is an error"
fi
if openssl PROGRAM_FLAGS=-DBROKEN_PROGRAM; then
  fail "a broken program is not an error"
elif ! grep -q missing "$out"; then
  fail "a broken program: the error is not shown"
else
  echo "ok   a broken program is an error"
fi

if [ $failures != 0 ]; then
  echo "check-openssl.sh: $failures failed" >&2
  exit 1
fi
