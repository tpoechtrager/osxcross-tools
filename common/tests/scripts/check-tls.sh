#!/bin/sh
#
# Checks how the build chooses the TLS libraries (tls/tls.mk): a default build
# never fails because of one. The script builds a small program with the tls
# library in a temporary directory. It needs no network: the cases with our own
# build of Mbed TLS are skipped unless its archive is there already.
# check-openssl.sh has the cases that TLS and the crypto library share.
#
# Usage: check-tls.sh [<C++ compiler>]
#        (default: CXX, else clang++, else g++)
#
#   SYSTEM_MBEDTLS_CFLAGS, SYSTEM_MBEDTLS_LIBS
#                 the installed Mbed TLS to test with (default: from
#                 pkg-config; without one, its cases are skipped)
#   MBEDTLS_SOURCE=<tarball>
#                 the archive of Mbed TLS (default: the one that an earlier
#                 build has downloaded)
#   JOBS=<num>    parallel jobs (default: one for each processor)
#   KEEP=1        keep the temporary directory

repo=$(cd "$(dirname "$0")/../../.." && pwd) || exit 1
cxx=${1:-${CXX:-$(command -v clang++ || echo g++)}}
jobs=${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)}
if command -v gmake >/dev/null 2>&1; then
  gnuMake=gmake
else
  gnuMake='make'
fi

work=$(mktemp -d "${TMPDIR:-/tmp}/check-tls.XXXXXX") || exit 1
work=$(cd "$work" && pwd -P) || exit 1
if [ "${KEEP:-0}" = 1 ]; then
  echo "temporary directory: $work"
else
  trap 'rm -rf "$work"' EXIT
  trap 'exit 1' HUP INT TERM
fi
out=$work/out
failures=0
mkdir -p "$work/bin" "$work/none" "$work/old/mbedtls" || exit 1

# The compiler of the builds. The link of the program fails with a flag that
# the file fail-link has.
cat > "$work/cxx" <<EOF
#!/bin/sh
work='$work'
real='$cxx'
EOF
cat >> "$work/cxx" <<'EOF'
case " $* " in
*" -o $work/program "*)
  for pattern in $(cat "$work/fail-link" 2>/dev/null); do
    case " $* " in *"$pattern"*)
      echo "cxx: this link fails" >&2
      exit 1 ;;
    esac
  done ;;
esac
exec $real "$@"
EOF
# No network.
for tool in curl wget fetch ftp; do
  printf '#!/bin/sh\necho >> "%s/attempts"\n[ ! -f "%s/hang" ] || %s' \
    "$work" "$work" 'sleep 987653
exit 1
' > "$work/bin/$tool"
done
chmod +x "$work/cxx" "$work/bin"/* || exit 1

cat > "$work/program.cpp" <<'EOF'
#include <cstdio>

#include "common/tls/tls.h"

int main() {
  std::string error;
  for (const tls::Backend *backend : tls::getBackends())
    std::printf("%s ", backend->getName());
  if (!tls::getBackend(error))
    std::printf("none: %s", error.c_str());
  std::printf("\n");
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
COMMON_MODULES = crypto tls
COMMON_LIB_CXXFLAGS = $(CXXFLAGS)
V = 0
all: $(ROOT)/program
	$(TLS_NOTICE)
include $(COMMON)/library.mk
$(ROOT)/.link: export LINK_CONFIG = $(COMMON_LIBS)|$(COMMON_LIB_LIBS)|$(LDFLAGS)
$(ROOT)/.link: FORCE
	@printf '%s\n' "$$LINK_CONFIG" | cmp -s - $@ || \
	  printf '%s\n' "$$LINK_CONFIG" > $@
$(ROOT)/program: $(ROOT)/program.cpp $(COMMON_LIBS) $(ROOT)/.link
	$(COMMON_LINK)$(CXX) -std=c++11 -I$(COMMON)/.. $(CXXFLAGS) $(LDFLAGS) \
	  -o $@ $< $(COMMON_LIBS) $(COMMON_LIB_LIBS) $(PLATFORM_LIBS) \
	  $(COMMON_LINK_AGAIN)
EOF

# build <make arguments>: a build in a clean environment.
build() {
  rm -f "$work/program"
  env -i PATH="$work/bin:$PATH" HOME="$HOME" TMPDIR="${TMPDIR:-/tmp}" \
    LC_ALL=C "$gnuMake" --no-print-directory -C "$work" -j"$jobs" \
    CXX="$work/cxx" MBEDTLS_DOWNLOAD="$work/download" "$@" > "$out" 2>&1
}

fail() {
  echo "FAIL $1"
  tail -n 20 "$out" | sed 's/^/     /'
  failures=$((failures + 1))
}

# expect <title> <start of the output of the program> <text of the build>
expect() {
  printed=$("$work/program" 2>&1)
  case $printed in
  "$2"*)
    if grep -qF -e "$3" "$out"; then
      echo "ok   $1"
    else
      fail "$1: no '$3' in the output"
    fi
    ;;
  *) fail "$1: the program prints '$printed', expected $2" ;;
  esac
}

skip() { echo "skip $1"; }

archive=${MBEDTLS_SOURCE:-$(find \
  "$repo/common/formats/third_party/mbedtls/download/" -name '*.tar.bz2' \
  2>/dev/null | head -n 1)}
if [ -z "${SYSTEM_MBEDTLS_CFLAGS+x}" ]; then
  SYSTEM_MBEDTLS_CFLAGS=$(pkg-config --cflags mbedtls 2>/dev/null)
fi
if [ -z "${SYSTEM_MBEDTLS_LIBS+x}" ]; then
  SYSTEM_MBEDTLS_LIBS=$(pkg-config --libs mbedtls mbedx509 mbedcrypto \
    2>/dev/null)
fi
usable=
if [ -n "$SYSTEM_MBEDTLS_LIBS" ]; then
  echo '#include <mbedtls/ssl.h>
#include <mbedtls/version.h>
int main() { return mbedtls_version_get_number() >= 0x03060000 ? 0 : 1; }' \
    > "$work/version.cpp"
  eval "$cxx $SYSTEM_MBEDTLS_CFLAGS -o '$work/version' '$work/version.cpp' \
    $SYSTEM_MBEDTLS_LIBS" > /dev/null 2>&1 && "$work/version" && usable=1
fi

# Whether this system has an OpenSSL that has to be used, found without the code
# of the build. The crypto library may work without a libssl, and the other way
# round.
cryptoLibs=$(pkg-config --libs libcrypto 2>/dev/null) || cryptoLibs=-lcrypto
sslLibs=$(pkg-config --libs openssl 2>/dev/null) || sslLibs="-lssl -lcrypto"
cat > "$work/openssl.cpp" <<'EOF'
#include <openssl/ssl.h>
int main() {
#ifdef LIBRESSL_VERSION_NUMBER
  const bool usable = LIBRESSL_VERSION_NUMBER >= 0x3040100fL;
#else
  const bool usable = OPENSSL_VERSION_NUMBER >= 0x30000000L;
#endif
  return usable && SSL_CTX_new(TLS_client_method()) ? 0 : 1;
}
EOF
openssl=
eval "$cxx $(pkg-config --cflags openssl 2>/dev/null) -o '$work/openssl' \
  '$work/openssl.cpp' $sslLibs" > /dev/null 2>&1 && "$work/openssl" && openssl=1

build
if [ -n "$openssl" ]; then
  expect "OpenSSL" "openssl " "tls: openssl ("
  build
  if grep -q "tls: checking\|  CXX\|  AR" "$out"; then
    fail "no change: something was compiled"
  else
    expect "no change: nothing is compiled" "openssl " "tls: openssl ("
  fi
  mkdir "$work/libressl"
  build OPENSSL_LIBS="-L$work/libressl $cryptoLibs"
  expect "OPENSSL_LIBS without libssl, in a directory libressl" "openssl " \
    "tls: openssl ("
else
  skip "OpenSSL: no libssl that can be used"
fi

# Without a library, the build succeeds and says at its end that https does not
# work.
none() { build ENABLE_OPENSSL=0 SYSTEM_MBEDTLS=0 "$@"; }
notice="tls: built without TLS, so https does not work ("
none ENABLE_MBEDTLS=0
expect "no TLS" "none: this program was built without TLS (ENABLE_OPENSSL=0" \
  "$notice"
none
expect "no network" "none: this program was built without TLS" \
  "$notice""ENABLE_OPENSSL=0; mbedtls: Mbed TLS cannot be downloaded)"

# A download that failed is not tried again for 15 minutes.
failed=$work/obj/mbedtls-download-failed
# attempts <title> <number>: how many there were since the last time.
attempts() {
  number=$(wc -l 2>/dev/null < "$work/attempts" | tr -d ' ')
  if [ "${number:-0}" != "$2" ]; then
    fail "$1: ${number:-0} attempts to download, expected $2"
  fi
  rm -f "$work/attempts"
}
# age <seconds>: makes the last attempt older.
age() {
  read -r seconds rest < "$failed"
  echo "$((seconds - $1)) $rest" > "$failed"
}
attempts "no network" 1
age 840
none
expect "the network again, after 14 minutes" "none: " \
  "mbedtls: not downloaded: the last download failed 14 minutes ago"
attempts "the network again, after 14 minutes" 0
if grep -q "tls: checking\|  CXX\|  AR" "$out"; then
  fail "the network again: something was compiled"
fi
age 60
none
expect "the network again, after 15 minutes" "none: " \
  "Mbed TLS cannot be downloaded)"
attempts "the network again, after 15 minutes" 1
rm "$failed"
: > "$work/hang"
none MBEDTLS_DOWNLOAD_SECONDS=1
expect "a download that hangs" "none: " "Mbed TLS cannot be downloaded)"
rm "$work/hang"
none
attempts "a download that hangs" 1
echo "not the archive" > "$work/wrong.tar.bz2"
none MBEDTLS_SOURCE="$work/wrong.tar.bz2"
expect "an archive with a wrong checksum" "none: " \
  "the archive of Mbed TLS has a wrong checksum and is not used"
attempts "an archive with a wrong checksum" 0

if build ENABLE_MBEDTLS=1 SYSTEM_MBEDTLS=0; then
  fail "ENABLE_MBEDTLS=1 without Mbed TLS is not an error"
elif ! grep -q "ENABLE_MBEDTLS=1: no usable Mbed TLS" "$out"; then
  fail "ENABLE_MBEDTLS=1 without Mbed TLS: no reason"
else
  echo "ok   ENABLE_MBEDTLS=1 without Mbed TLS is an error"
fi
attempts "ENABLE_MBEDTLS=1 tries at once" 1

# Installed versions that cannot be used. Then our own build is the next one,
# which has no archive here.
installed() { build ENABLE_OPENSSL=0 "$@"; }
echo '#include "no-such-file.h"' > "$work/none/mbedtls"
installed SYSTEM_MBEDTLS_CFLAGS="-nostdinc -I$work/none" SYSTEM_MBEDTLS_LIBS=
expect "no headers" "none: " "mbedtls of the system: no headers of Mbed TLS"
cat > "$work/old/mbedtls/version.h" <<'EOF'
#define MBEDTLS_VERSION_NUMBER 0x021C0A00
#define MBEDTLS_VERSION_STRING "2.28.10"
EOF
installed SYSTEM_MBEDTLS_CFLAGS="-I$work/old" SYSTEM_MBEDTLS_LIBS=
expect "Mbed TLS 2.28" "none: " \
  "mbedtls of the system: Mbed TLS 2.28.10 is older than 3.6"

if [ -n "$usable" ]; then
  installed SYSTEM_MBEDTLS_CFLAGS="$SYSTEM_MBEDTLS_CFLAGS" \
    SYSTEM_MBEDTLS_LIBS="$SYSTEM_MBEDTLS_LIBS"
  expect "the installed Mbed TLS" "mbedtls " " of the system; ENABLE_OPENSSL=0)"
  installed SYSTEM_MBEDTLS_CFLAGS="$SYSTEM_MBEDTLS_CFLAGS" \
    SYSTEM_MBEDTLS_LIBS=-lno-such-library
  expect "an installed Mbed TLS that is broken" "none: " \
    "mbedtls of the system: cannot link with Mbed TLS"
else
  skip "the installed Mbed TLS: none that can be used"
fi

if [ -n "$archive" ]; then
  none MBEDTLS_SOURCE="$archive"
  expect "our own build" "mbedtls " "built from source; ENABLE_OPENSSL=0)"
  [ ! -f "$failed" ] || fail "our own build: $failed is still there"
  none MBEDTLS_SOURCE="$archive"
  if grep -q "tls: building\|tls: checking\|  CXX\|  AR" "$out"; then
    fail "our own build, no change: something was compiled"
  else
    expect "our own build, no change: nothing is compiled" "mbedtls " \
      "built from source"
  fi
  installed SYSTEM_MBEDTLS_CFLAGS="-I$work/old" SYSTEM_MBEDTLS_LIBS= \
    MBEDTLS_SOURCE="$archive"
  expect "our own build instead of Mbed TLS 2.28" "mbedtls " \
    "built from source; ENABLE_OPENSSL=0)"

  echo "libmbedtls.a" > "$work/fail-link"
  none MBEDTLS_SOURCE="$archive"
  expect "the link with our own build fails" "none: " \
    "building it once more with ENABLE_MBEDTLS=0"
  # As in a make of the root, whose tools are quiet.
  none MBEDTLS_SOURCE="$archive" CRYPTO_QUIET=1
  expect "the link fails without the messages" "none: " \
    "$notice""ENABLE_OPENSSL=0; ENABLE_MBEDTLS=0)"

  if [ -n "$openssl" ]; then
    # Two libraries in a row: OpenSSL, our own build.
    echo "-lcrypto libcrypto. libmbedtls.a" > "$work/fail-link"
    build SYSTEM_MBEDTLS=0 MBEDTLS_SOURCE="$archive"
    expect "the link with both libraries fails" "none: " \
      "building it once more with ENABLE_MBEDTLS=0"
    rm "$work/fail-link"
    build SYSTEM_MBEDTLS=0 MBEDTLS_SOURCE="$archive" ENABLE_MBEDTLS=1
    expect "ENABLE_MBEDTLS=1 next to OpenSSL" "openssl mbedtls " \
      "built from source; ENABLE_MBEDTLS=1)"
  fi
  rm -f "$work/fail-link"
else
  skip "our own build of Mbed TLS: its archive is not there"
fi

if [ $failures != 0 ]; then
  echo "check-tls.sh: $failures failed" >&2
  exit 1
fi
