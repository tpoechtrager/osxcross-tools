#!/bin/sh
#
# Preprocesses C++ code from stdin for the checks of the libraries. Clang
# cannot do this for several architectures at once (-arch), so only the first
# one is used.
#
# Usage: preprocess.sh <compiler> [<flag>...]

count=$#
first=1

while [ $count -gt 0 ]; do
  if [ "$1" = -arch ] && [ $count -gt 1 ]; then
    [ -z "$first" ] || set -- "$@" "$1" "$2"
    first=
    shift
    count=$((count - 1))
  else
    set -- "$@" "$1"
  fi

  shift
  count=$((count - 1))
done

exec "$@" -MF /dev/null -E -x c++ -
