# shellcheck shell=bash
# The run.sh of the tests, which sources this file (it is not run). It builds
# the tests with make in a clean environment and runs them.
#
# Set before:
#
#   dir               the directory of run.sh and of the Makefile of the tests
#   testName          what is built, such as "plutil tests"
#   filterExample     two filters that select one suite, for --help
#
# May be set before:
#
#   buildVariables    names of variables that the build also reads, besides
#                     CXX, SANITIZE, OPTIMIZE and V. With PYTHON among them,
#                     python3 is looked up in the PATH.
#   testVariables     names of variables that the tests also read
#   buildHelp         lines of --help about buildVariables
#   testHelp          lines of --help about testVariables
#   clangVariable     the name of a variable with the bin directory of a Clang
#                     for the tests that start one (default: the one in the
#                     PATH; empty: none). It is one of testVariables.
#   makeDir           the directory of the Makefile (default: dir)
#   makeArguments     an array of arguments of make
#   testProgram       the test program (default: dir/obj/unit-tests)
#
# A function setupTests, if there is one, runs before the build, and a function
# testSettings, if there is one, before the tests.

usage() {
  cat <<'USAGE'
usage: run.sh [--list] [--verbose] [-j N] [--no-fork]
              [--color | --no-color] [--exclude=filter...] [filter...]
       run.sh --help

Builds the tests and runs them. The exit status is the one of the test
program: 0 if all tests pass.

  --list        list the selected tests and do not run them
  --verbose     write a line for each test that passes, too, and print the
                whole compiler commands of the build (V=1)
  -j N          run N tests at the same time, each in a process of its own,
                from 1 to 4096 (default: JOBS, else one for each processor)
  --no-fork     run the tests one after the other in the process of the
                test program, for a debugger
  --color       color the results, also if the output is not a terminal
  --no-color    no colors, also for a terminal
  --exclude=filter
                leave out the tests that the filter selects, also from those
                that the other filters select; may be given more than once
  filter        a part of a test name. Several filters select the tests that
                match any of them. A filter that ends with ':' selects a
USAGE
  cat <<USAGE
                suite, as in $filterExample.

The build and the tests run in a clean environment.

USAGE
  cat <<'USAGE'
Variables:
  CXX                               the C++ compiler (default: clang++ in
                                    the PATH, else g++)
USAGE
  [ -z "${buildHelp:-}" ] || printf '%s\n' "$buildHelp"
  cat <<'USAGE'
  SANITIZE, OPTIMIZE                passed to the build (see Makefile)
USAGE

  case " ${buildVariables:-} " in
    *" PYTHON "*)
      echo "  PYTHON                            the Python 3 of the tests" ;;
  esac

  cat <<'USAGE'
  V=1                               print the whole compiler commands
                                    (also set by --verbose)
  JOBS                              parallel jobs of the build and of the
                                    tests (default: one for each processor;
                                    -j N wins for the tests)
USAGE
  [ -z "${testHelp:-}" ] || printf '%s\n' "$testHelp"
  cat <<'USAGE'
  UT_TIMEOUT_FACTOR                 multiplies the time that a process may run
  NO_COLOR, TERM                    colors, see --color
USAGE
}

# readRunnerOptions ARGS...: reads the options for the test program before
# the build. --verbose and -v also make the build print the whole compiler
# commands (V=1), unless V is set. runnerJobs is -jJOBS if JOBS is set and
# the arguments have no job count of their own, else empty.
readRunnerOptions() {
  local arg jobsGiven=

  for arg in "$@"; do
    case $arg in
      --verbose|-v) [ -n "${V+x}" ] || V=1 ;;
      -j*|--jobs=*) jobsGiven=1 ;;
    esac
  done

  runnerJobs=()

  if [ -n "${JOBS:-}" ] && [ -z "$jobsGiven" ]; then
    runnerJobs=("-j$JOBS")
  fi
}

# findTestClang: sets the variable that clangVariable names. It is looked up on
# the caller's PATH, and an explicit empty value disables the tests that need
# it.
findTestClang() {
  local bin=${!clangVariable-} found

  if [ -z "${!clangVariable+x}" ] && found=$(type -P clang) &&
     [ -x "$found" ]; then
    bin=$(dirname -- "$found")
  fi

  # The tests invoke Clang from their temporary working directories.
  if [ -n "$bin" ] &&
     found=$(CDPATH='' cd -- "$bin" 2>/dev/null && pwd -P); then
    bin=$found
  fi

  printf -v "$clangVariable" '%s' "$bin"
}

# setupEnvironment: sets cleanEnv, the environment of the build and of the
# tests (nothing of the caller's goes in except what is named), and CXX.
setupEnvironment() {
  local var python

  # The tests are built with clang++, or with g++ without it. It is looked up
  # here, as the clean PATH of the build may not have it.
  if [ -z "${CXX+x}" ]; then
    if ! CXX=$(type -P clang++ || type -P g++); then
      echo "run.sh: cannot find clang++ or g++ in the PATH; set CXX" 1>&2
      return 1
    fi
  fi

  [ -z "${clangVariable:-}" ] || findTestClang

  case " ${buildVariables:-} " in
    *" PYTHON "*)
      if [ -z "${PYTHON+x}" ] && python=$(type -P python3); then
        PYTHON=$python
      fi ;;
  esac

  cleanEnv=(HOME="$HOME" PATH=/usr/bin:/bin:/usr/sbin)

  for var in CXX SANITIZE OPTIMIZE V ${buildVariables:-}; do
    if [ -n "${!var+x}" ]; then
      cleanEnv+=("$var=${!var}")
    fi
  done
}

# findMake: sets makeProgram.
findMake() {
  local name

  case $(uname -s) in
    DragonFly|FreeBSD|NetBSD|OpenBSD) name=gmake ;;
    *) name=make ;;
  esac

  if ! makeProgram=$(type -P "$name"); then
    echo "run.sh: cannot find $name" 1>&2
    return 1
  fi
}

# build: builds the tests and their fixtures.
build() {
  local jobs=${JOBS:-$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null ||
                       echo 2)}
  echo "Building $testName with $CXX ($jobs jobs)" 1>&2

  if ! env -i "${cleanEnv[@]}" "$makeProgram" --no-print-directory \
       -C "$makeDir" "${makeArguments[@]}" -j"$jobs" all 1>&2; then
    echo "run.sh: the build failed" 1>&2
    return 1
  fi
}

# testEnvironment: adds the variables that the tests read, reports which Clang
# the tests that start one use, and ends the output of the build with an empty
# line.
testEnvironment() {
  local var

  for var in NO_COLOR TERM UT_TIMEOUT_FACTOR ${testVariables:-}; do
    if [ -n "${!var+x}" ]; then
      cleanEnv+=("$var=${!var}")
    fi
  done

  if [ -n "${clangVariable:-}" ]; then
    if [ -n "${!clangVariable}" ]; then
      echo "Clang for the tests that start one: ${!clangVariable}" 1>&2
    else
      echo "No Clang for the tests that start one ($clangVariable)" 1>&2
    fi
  fi

  echo 1>&2
}

for arg in "$@"; do
  case "$arg" in
    --help|-h) usage; exit 0 ;;
  esac
done

makeDir=${makeDir:-$dir}
testProgram=${testProgram:-$dir/obj/unit-tests}
makeArguments=()

readRunnerOptions "$@"
setupEnvironment || exit 1
! declare -F setupTests >/dev/null || setupTests
findMake || exit 1
build || exit 1
! declare -F testSettings >/dev/null || testSettings
testEnvironment
exec env -i "${cleanEnv[@]}" "$testProgram" "${runnerJobs[@]}" "$@"
