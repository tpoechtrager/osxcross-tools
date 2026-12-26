#!/bin/sh
#
# Connects to a public server with https, with each TLS library of the build
# and the root certificates of the system. It sends one GET request without
# credentials. A manual check: it needs the network and is not part of
# "make check".
#
# Usage: check-tls-online.sh [<URL>...]
#        (default: https://appstoreconnect.apple.com/)
#
# The variables of the build (CXX, ENABLE_MBEDTLS=1 for both libraries,
# OPENSSL_CFLAGS, ...) come from the environment.

common=$(cd "$(dirname "$0")/../.." && pwd) || exit 1
if command -v gmake >/dev/null 2>&1; then
  gnuMake=gmake
else
  gnuMake='make'
fi

work=$(mktemp -d "${TMPDIR:-/tmp}/check-tls-online.XXXXXX") || exit 1
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM

cat > "$work/program.cpp" <<'EOF'
#include <chrono>
#include <cstdio>

#include "common/base/http/http.h"
#include "common/tls/tls.h"

int main(int argc, char **argv) {
  if (argc == 1) {
    for (const tls::Backend *backend : tls::getBackends())
      std::printf("%s\n", backend->getName());

    return 0;
  }

  std::string error;
  const tls::Backend *backend = tls::getBackend(error);
  int failures = 0;

  for (int i = 1; i < argc; ++i) {
    http::Request request;
    http::Response response;
    request.maxResponseSize = 16 << 20;

    if (!http::parseURL(argv[i], request.url)) {
      error = "not a URL";
      ++failures;
    } else if (http::send(request, &tls::getConnector(),
                          http::Clock::now() + std::chrono::seconds(30),
                          response, error) == http::RESULT_OK) {
      error = "status " + std::to_string(response.status);
    } else {
      ++failures;
    }

    std::printf("%s: %s: %s\n",
                backend ? backend->getLibraryVersion().c_str() : "no TLS",
                argv[i], error.c_str());
  }

  return failures ? 1 : 0;
}
EOF

cat > "$work/Makefile" <<EOF
COMMON := $common
ROOT := $work
EOF
cat >> "$work/Makefile" <<'EOF'
CXXFLAGS ?= -O1
COMMON_LIB_OBJ = $(ROOT)/obj
COMMON_MODULES = tls
COMMON_LIB_CXXFLAGS = $(CXXFLAGS)
V = 0
all: $(ROOT)/program
	$(TLS_NOTICE)
include $(COMMON)/library.mk
$(ROOT)/program: $(ROOT)/program.cpp $(COMMON_LIBS)
	$(CXX) -std=c++11 -I$(COMMON)/.. $(CXXFLAGS) $(LDFLAGS) -o $@ $< \
	  $(COMMON_LIBS) $(COMMON_LIB_LIBS) $(PLATFORM_LIBS)
EOF

"$gnuMake" --no-print-directory -C "$work" CXX="${CXX:-c++}" || exit 1
[ $# -gt 0 ] || set -- https://appstoreconnect.apple.com/
status=0

# Without arguments, the program lists the libraries that it has.
libraries=$("$work/program")
[ -n "$libraries" ] || {
  echo "check-tls-online.sh: built without TLS" >&2
  exit 1
}

for library in $libraries; do
  OSXCROSS_TOOLS_TLS=$library "$work/program" "$@" || status=1
done

exit $status
