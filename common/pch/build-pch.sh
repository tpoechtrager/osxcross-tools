#!/bin/sh
#
# Builds the precompiled header of standard.h for one compiler and one set of
# flags, and checks that it works. Run by library.mk, under lock.sh.
#
# Usage: build-pch.sh <directory>
#
# In the environment:
#
#   PCH_CXX, PCH_FLAGS       the compiler and the flags of the objects
#   PCH_LDFLAGS, PCH_LIBS    for the link of the test program
#   PCH_PLATFORM             posix or win32
#
# It writes <directory>/flags, a response file with the options that use the
# precompiled header. The file is empty if the header does not work; the build
# then goes on without it, and <directory>/log has the reason.
#
# The compiler does not check everything itself: Clang stops with an error if
# a header changed after it was precompiled, and GCC uses the old contents
# without a word. The time stamps alone are not enough for make either, since
# a package can install a changed header with an old date. So
# <directory>/state has the date and the size of every file that went into the
# precompiled header, and any difference builds it again. The objects depend on
# <directory>/flags, which is written only then.

here=$(cd "$(dirname "$0")" && pwd) || exit 1
dir=$1
new=$dir/new
log=$dir/log
header=standard.h

if stat -c %Y / >/dev/null 2>&1; then
  statFiles() { xargs stat -L -c '%Y %s %n' 2>/dev/null; }
else
  statFiles() { xargs stat -L -f '%m %z %N' 2>/dev/null; }
fi

# The directory is part of the state because the options have its path: a copy
# of the tree must not use the files of the original.
currentState() {
  printf '%s\n' "$dir"
  statFiles < "$dir/inputs"
}

if [ -s "$dir/state" ] && [ -f "$dir/flags" ] &&
   [ "$(currentState)" = "$(cat "$dir/state")" ]; then
  exit 0
fi

mkdir -p "$new" || exit 1
# From here on until the end, an interrupted build starts again.
: > "$dir/state" || exit 1
: > "$log"
: > "$new/flags"
printf '%s\n' "$here/$header" > "$new/inputs"

finish() {
  printf '%s\n' "$here/build-pch.sh" "$here/probe.cpp" "$here/probe.h" \
    >> "$new/inputs"
  mv "$new/inputs" "$dir/inputs" && mv "$new/flags" "$dir/flags" &&
    currentState > "$new/state" && mv "$new/state" "$dir/state" || exit 1
  echo "precompiled header: $1"
  exit 0
}

notUsed() {
  : > "$new/flags"
  finish "not used ($1)"
}

# Runs a command line, as make does with the variables of the user. Fails also
# if the compiler prints anything: GCC only warns if it cannot use the header.
quiet() {
  printf '%s\n' "$1" >> "$log"
  output=$(eval "$1" 2>&1)
  status=$?
  [ -z "$output" ] || printf '%s\n' "$output" >> "$log"
  [ $status = 0 ] && [ -z "$output" ]
}

# ccache does not cache a compilation with a precompiled header by default.
case "$PCH_CXX $(command -v "${PCH_CXX%% *}")" in
  *ccache*) notUsed "the compiler runs through ccache" ;;
esac

if eval "$PCH_CXX $PCH_FLAGS -dM -E -x c++ /dev/null" 2>/dev/null |
   grep -q __clang__; then
  file=$header.pch
  use="-include-pch"
  used=$file
else
  # GCC looks for standard.h.gch next to the header that -include names.
  file=$header.gch
  use="-Winvalid-pch -include"
  used=$header
fi

cp "$here/$header" "$new/$header" || exit 1

quiet "$PCH_CXX $PCH_FLAGS -MD -MT pch -MF '$new/pch.d' -x c++-header \
-o '$new/$file' '$here/$header'" ||
  notUsed "the compiler cannot build it, see $log"

sed -e 's/^pch://' -e 's/\\$//' "$new/pch.d" >> "$new/inputs"
# A relative path in the flags is another directory for each tool.
if ! statFiles < "$new/inputs" > /dev/null ||
   xargs printf '%s\n' < "$new/inputs" | grep -q '^[^/]'; then
  printf '%s\n' "$here/$header" > "$new/inputs"
  notUsed "the flags have relative paths, or its headers cannot be read"
fi

# buildProbe <options>: compiles the test program
buildProbe() {
  quiet "$PCH_CXX $PCH_FLAGS $1 -MD -MP -MF '$new/probe.d' -I'$here/../..' \
-c -o '$new/probe.o' '$here/probe.cpp'"
}

# linkProbe: links the test program and, unless it is for Windows, runs it
linkProbe() {
  quiet "$PCH_CXX $PCH_FLAGS $PCH_LDFLAGS -o '$new/probe' '$new/probe.o' \
$PCH_LIBS" || return 1
  [ "$PCH_PLATFORM" = win32 ] || quiet "'$new/probe'"
}

buildProbe "$use '$new/$used'" ||
  notUsed "the compiler cannot use it, see $log"
# Without our headers in the .d files, a changed header would not build its
# users again.
grep -q 'pch/probe\.h' "$new/probe.d" ||
  notUsed "the compiler leaves out headers in the dependency files"
# A cross compiler makes programs that do not run here, and LDFLAGS may be
# wrong. That is no fault of the precompiled header if the same happens
# without it.
if ! linkProbe && buildProbe "" && linkProbe; then
  notUsed "the test program fails with it, see $log"
fi

# Another tool may read the old file now, so replace it in one step.
mv "$new/$header" "$dir/$header" && mv "$new/$file" "$dir/$file" || exit 1
printf '%s\n' "$dir/$file" >> "$new/inputs"
printf '%s\n' "$use $dir/$used" > "$new/flags"
finish "used (PCH=0 builds without it)"
