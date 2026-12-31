#!/usr/bin/env bash
#
# Checks the sources of the loader (src/loader/) and of the helper
# (src/native-runner/) against ../CODING_STYLE.md and its rules for macho-run:
#
#   - names, parameter comments such as /*strict=*/ and functions of more than
#     100 lines, in the loader (clang-tidy, rules in src/loader/.clang-tidy)
#   - lines longer than 80 columns
#   - tabs and trailing whitespace
#   - formatting (clang-format)
#   - license header
#   - .cpp files of more than 600 lines
#
# The files and functions that are too long are listed at the end. An entry
# that is not needed any more is a violation, too.
#
# Prints the violations and exits with 1 if there are any; prints nothing
# and exits with 0 otherwise.
#
# Usage: ./check_coding_style.sh
#        CLANG_TIDY=/path/to/clang-tidy CLANG_FORMAT=/path/to/clang-format \
#          ./check_coding_style.sh
#
# cpu/dynarmic needs the source of dynarmic, as fetched by "make DYNARMIC=1"
# into tmp/ (or DYNARMIC_SRC=<dir>), and Boost (BOOST=<dir>). Without it, its
# names and function sizes are not checked. Only the code that this host
# compiles is checked for those.

cd "$(dirname "$0")" || exit 1

export CLANG_TIDY=${CLANG_TIDY:-clang-tidy}
CLANG_FORMAT=${CLANG_FORMAT:-clang-format}
status=0

# report <message> <grep/awk output>: print the lines and fail if there are any
report() {
  if [ -n "$2" ]; then
    echo "$1:"
    echo "$2" | sed 's/^/  /'
    status=1
  fi
}

# The .cpp files of more than 600 lines.
longFiles() {
  cat <<'END'
src/loader/core/gdbstub.cpp
src/loader/core/scheduler.cpp
src/loader/cpu/dynarmic/dynarmic.cpp
src/loader/cpu/dynarmic/threads.cpp
src/loader/cpu/native/memory.cpp
src/loader/cpu/native/native.cpp
src/loader/cpu/unicorn/unicorn.cpp
src/loader/macho/binding.cpp
src/loader/macho/loader.cpp
src/loader/macho/macho.cpp
src/loader/syscalls/extras.cpp
src/loader/syscalls/files-at.cpp
src/loader/syscalls/files.cpp
src/loader/syscalls/host-terminal.cpp
src/loader/syscalls/kqueue.cpp
src/loader/syscalls/memory.cpp
src/loader/syscalls/net.cpp
src/loader/syscalls/process.cpp
src/loader/syscalls/signals.cpp
src/loader/syscalls/syscalls.cpp
src/loader/syscalls/sysinfo.cpp
src/loader/syscalls/trace.cpp
END
}

# The functions of more than 100 lines: file and name.
longFunctions() {
  cat <<'END'
src/loader/core/execute.cpp execute
src/loader/core/gdbstub.cpp handle
src/loader/core/gdbstub.cpp setupRegs
src/loader/core/old-runtime-fixup.cpp installProcessStubs
src/loader/core/program.cpp prepareProgram
src/loader/core/scheduler.cpp control
src/loader/core/scheduler.cpp pick
src/loader/core/scheduler.cpp syscall
src/loader/cpu/dynarmic/threads.cpp localCall
src/loader/cpu/native/fork.cpp copyMemory
src/loader/cpu/native/fork.cpp copyProcess
src/loader/cpu/native/native.cpp sendBlock
src/loader/cpu/unicorn/unicorn.cpp run
src/loader/cpu/unicorn/unicorn.cpp ucReg
src/loader/driver/options.cpp parseOptions
src/loader/macho/binding.cpp chainedFixups
src/loader/macho/binding.cpp walkBinds
src/loader/macho/dlfcn.cpp dlopen
src/loader/macho/image.cpp Image
src/loader/macho/macho.cpp loadMacho
src/loader/macho/relocations.cpp relocationFixups
src/loader/syscalls/dyld.cpp sysDyld
src/loader/syscalls/extras.cpp sysExtras
src/loader/syscalls/files-at.cpp fcntlCall
src/loader/syscalls/files-at.cpp hostStat
src/loader/syscalls/files-at.cpp openHost
src/loader/syscalls/files-at.cpp sysFileAt
src/loader/syscalls/files.cpp sysFileops
src/loader/syscalls/files.cpp sysStat
src/loader/syscalls/host.h fileError
src/loader/syscalls/ipc.cpp sysIpc
src/loader/syscalls/kqueue.cpp attach
src/loader/syscalls/kqueue.cpp kevent
src/loader/syscalls/kqueue.cpp ready
src/loader/syscalls/memory.cpp memoryCall
src/loader/syscalls/memory.cpp mmapCall
src/loader/syscalls/net.cpp doGetAddrInfo
src/loader/syscalls/net.cpp doGetOpt
src/loader/syscalls/net.cpp doPoll
src/loader/syscalls/net.cpp doRecvMsg
src/loader/syscalls/net.cpp doSendMsg
src/loader/syscalls/net.cpp doSetOpt
src/loader/syscalls/net.cpp mapOption
src/loader/syscalls/net.cpp run
src/loader/syscalls/process.cpp applyActions
src/loader/syscalls/process.cpp startProcess
src/loader/syscalls/process.cpp sysProcess
src/loader/syscalls/process.cpp sysSpawn
src/loader/syscalls/process.cpp sysWait
src/loader/syscalls/signals.cpp deliver
src/loader/syscalls/signals.cpp syscall
src/loader/syscalls/syscalls.cpp serveCall
src/loader/syscalls/sysinfo.cpp sysSysInfo
src/loader/syscalls/trace.cpp dispatchTraced
END
}

FILES=()
while IFS= read -r f; do
  FILES+=("$f")
done < <(find src/loader src/native-runner -name '*.cpp' -o -name '*.h' \
         -o -name '*.c' -o -name '*.S' -o -name '*.ld' | LC_ALL=C sort)

report "lines longer than 80 columns" \
  "$(awk 'length($0) > 80 { print FILENAME ":" FNR ": " length($0) }' \
     "${FILES[@]}")"

report "tabs" \
  "$(grep -n -F "$(printf '\t')" "${FILES[@]}")"

report "trailing whitespace" \
  "$(grep -n -E ' +$' "${FILES[@]}")"

report "files without a license header" \
  "$(for f in "${FILES[@]}"; do
       head -20 "$f" |
         grep -q "SPDX-License-Identifier: GPL-2.0-or-later" || echo "$f"
     done)"

if command -v "$CLANG_FORMAT" &>/dev/null; then
  for f in "${FILES[@]}"; do
    case $f in
    *.cpp | *.h | *.c)
      "$CLANG_FORMAT" --dry-run --Werror "$f" || status=1
      ;;
    esac
  done
else
  echo "$CLANG_FORMAT not found; set CLANG_FORMAT to its path" 1>&2
  status=1
fi

long=$(find src/loader src/native-runner -name '*.cpp' -exec awk \
         'END { if (NR > 600) print FILENAME }' {} \; | LC_ALL=C sort)
report ".cpp files of more than 600 lines" \
  "$(echo "$long" | grep -v -x -F -f <(longFiles))"
report "entries of longFiles that are not needed" \
  "$(longFiles | grep -v -x -F -f <(echo "$long"))"

# Names, parameter comments and function sizes. The headers are checked through
# the sources that include them.
if ! command -v "$CLANG_TIDY" &>/dev/null; then
  echo "$CLANG_TIDY not found; set CLANG_TIDY to its path" 1>&2
  exit 1
fi

loader=$PWD/src/loader
# The flags that the Makefile passes; their values do not matter here.
FLAGS=(-I"$loader" -D_FILE_OFFSET_BITS=64 -D_TIME_BITS=64 -DHAVE_UNICORN=1
       -DUNICORN_DLOPEN=1)
[ -d /usr/include/unicorn ] || FLAGS+=(-isystem "$PWD/tmp/unicorn-src/include")
dynarmic=${DYNARMIC_SRC:-$PWD/tmp/dynarmic-src}
skip=()
std=-std=c++14
if [ -d "$dynarmic/src" ]; then
  std=-std=c++20
  boost=${BOOST:-$PWD/tmp/boost_1_92_0}
  FLAGS+=(-DHAVE_DYNARMIC=1 -DDYNARMIC_COMMIT='"x"' -mcx16
          -isystem "$dynarmic/src")
  [ ! -d "$boost" ] || FLAGS+=(-isystem "$boost")
else
  skip=(! -path '*/cpu/dynarmic/*')
  echo "no source of dynarmic: cpu/dynarmic is not checked for names" \
       "and function sizes" 1>&2
fi

logs=$(mktemp -d "${TMPDIR:-/tmp}/macho-run-style.XXXXXX") || exit 1
trap 'rm -rf "$logs"' EXIT

# tidy <log directory> <source> <compiler flags>
tidy() {
  local logs=$1 f=$2
  shift 2
  # Without a warning of the check the exit status says nothing.
  "$CLANG_TIDY" --quiet --config-file="${f%/src/loader/*}/src/loader/.clang-tidy" \
    --checks=readability-function-size "$f" -- "$@" \
    > "$logs/$(echo "${f##*/src/loader/}" | tr / _)" 2>&1
  return 0
}
export -f tidy
find "$loader" -name '*.cpp' "${skip[@]}" | LC_ALL=C sort |
  xargs -P"${JOBS:-$(getconf _NPROCESSORS_ONLN)}" -I{} \
    bash -c 'tidy "$@"' _ "$logs" {} "$std" "${FLAGS[@]}"

found=$(cat "$logs"/* | grep -E '(warning|error): ' | sed "s|^$PWD/||" |
        LC_ALL=C sort -u)
report "clang-tidy" \
  "$(echo "$found" | grep -v -F '[readability-function-size]')"

functions=$(echo "$found" |
  sed -n -E "s/^([^:]+):.*: function '([^']+)' exceeds .*/\1 \2/p" |
  LC_ALL=C sort -u)
report "functions of more than 100 lines" \
  "$(echo "$functions" | grep -v -x -F -f <(longFunctions))"
# Entries of skipped files cannot be checked.
report "entries of longFunctions that are not needed" \
  "$(longFunctions |
     { if [ ${#skip[@]} = 0 ]; then cat; else grep -v '/cpu/dynarmic/'; fi; } |
     grep -v -x -F -f <(echo "$functions"))"

exit $status
