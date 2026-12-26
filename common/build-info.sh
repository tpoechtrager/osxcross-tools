#!/bin/sh
# Writes the file with the commit and the build date of a program (see
# base/util/build-info.h). Run by build-info.mk on every build; the file is
# written only if the commit, the state "modified", SOURCE_DATE_EPOCH or the
# options of the build change, so that a new day alone builds nothing.
#
# Usage: build-info.sh <file.cpp>
#
#   SOURCE_DATE_EPOCH    the date of the build in seconds (default: now)
#   BUILD_INFO_OPTIONS   the compiler and the flags of the build
#
# The commit is taken from build-commit, which git archive fills in, else from
# Git if the repository of the tools has a .git of its own. Another
# repository around it, or in the same place without the tools' .gitattributes,
# does not count.

set -u

out=$1
here=$(cd "$(dirname "$0")" && pwd) || exit 1
root=$(dirname "$here")
epoch=${SOURCE_DATE_EPOCH:-}

case $epoch in
*[!0-9]*)
  echo "build-info.sh: SOURCE_DATE_EPOCH is not a number: $epoch" >&2
  exit 1
  ;;
esac

commit=
modified=false
archived=$(cat "$here/build-commit" 2>/dev/null)

case $archived in
*[!0-9a-f]* | '') ;;
*) commit=$archived ;;
esac

if [ -z "$commit" ] && [ -e "$root/.git" ] &&
   grep -qs '^common/build-commit ' "$root/.gitattributes"; then
  # Those of a caller, such as a Git hook, would select another repository.
  unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE GIT_COMMON_DIR
  # status must not write the index, which may be read-only.
  GIT_OPTIONAL_LOCKS=0
  export GIT_OPTIONAL_LOCKS

  if head=$(cd "$root" && git rev-parse --verify -q HEAD 2>/dev/null) &&
     changes=$(cd "$root" &&
               git status --porcelain --untracked-files=no 2>/dev/null); then
    commit=$head
    [ -z "$changes" ] || modified=true
  elif [ -f "$out" ]; then
    # Git refuses or is missing, as in "sudo make install": keep the file of
    # the build.
    exit 0
  fi
fi

options=$(printf '%s' "${BUILD_INFO_OPTIONS:-}" | cksum | tr ' ' -)
stamp="// ${commit:-unknown} $modified ${epoch:--} $options"

if [ -f "$out" ] && [ "$(head -n 1 "$out")" = "$stamp" ]; then
  exit 0
fi

if [ -n "$epoch" ]; then
  # date has no option for this that GNU and BSD share. The calendar
  # conversion is that of Howard Hinnant's civil_from_days().
  date=$(awk -v t="$epoch" 'BEGIN {
    z = int(t / 86400) + 719468
    era = int(z / 146097)
    doe = z - era * 146097
    leap = int(doe / 1460) - int(doe / 36524) + int(doe / 146096)
    yoe = int((doe - leap) / 365)
    doy = doe - (365 * yoe + int(yoe / 4) - int(yoe / 100))
    mp = int((5 * doy + 2) / 153)
    m = mp < 10 ? mp + 3 : mp - 9
    d = doy - int((153 * mp + 2) / 5) + 1
    printf "%04d-%02d-%02d\n", yoe + era * 400 + (m <= 2), m, d
  }') || exit 1
else
  date=$(date -u +%Y-%m-%d)
fi

mkdir -p "$(dirname "$out")" &&
  cat > "$out.tmp" <<END && mv "$out.tmp" "$out"
$stamp
#include "common/base/util/build-info.h"

namespace {
const util::BuildInfoRegistration registration("$commit", $modified,
                                               "$date");
} // unnamed namespace
END
