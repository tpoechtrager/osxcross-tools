#!/usr/bin/env bash
# Usage: have-runtime.sh ARCH[:PLATFORM]...
# Whether the SDK and the runtime of each ARCH are there (without PLATFORM for its default platform, see env.sh). If
# not, it says which are missing and fails. For tests that need several of them.
B=$(cd "$(dirname "$0")/.." && pwd)
missing=
for v; do
  (
    unset MACHO_RUN_TARGET MACHO_RUN_PLATFORM MACHO_RUN_VERSION_MIN MACHO_RUN_LD_SDK
    export MACHO_RUN_ARCH=${v%%:*}
    case $v in *:*) export MACHO_RUN_PLATFORM=${v#*:};; esac
    . "$B/env.sh" && [ -d "$SDK" ] && [ -f "$RT/libc.a" ]
  ) > /dev/null 2>&1 || missing="$missing $v"
done
[ -z "$missing" ] && exit 0
echo "no SDK or runtime for$missing (see docs/building/sdks.md)"
exit 1
