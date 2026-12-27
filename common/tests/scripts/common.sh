# shellcheck shell=bash
# Shared by run.sh, which sources it (it is not run).
#
# It sets up the clean environment of the build and of the tests and builds
# with make. The script sets dir to the directory of the unit tests and
# commonDir to common/, whose Makefile builds them, before.

# The environment of the build and of the tests: nothing of the caller's
# environment goes in except what is named here.
cleanEnv=()

# usageVariables: the variables that the scripts read, for --help.
usageVariables() {
  cat <<'VARIABLES'
Variables:
  CXX                               the C++ compiler (default: clang++ in
                                    the PATH, else g++)
  CC, XZ_SOURCE, LIBDEFLATE_SOURCE, BZIP2_SOURCE, LZFSE, LZFSE_SOURCE,
  SYSTEM_LZMA, SYSTEM_LIBDEFLATE, SYSTEM_BZIP2, SYSTEM_LZFSE
                                    for liblzma, libdeflate, libbz2 and
                                    (LZFSE=1) the LZFSE library
                                    (see ../docs/building.md)
  ENABLE_OPENSSL, OPENSSL_CFLAGS,   the crypto backends (see
  OPENSSL_LIBS, BUILTIN, CRYPTO     ../crypto/crypto.mk)
  ENABLE_MBEDTLS, SYSTEM_MBEDTLS,   the TLS backends (see ../tls/tls.mk)
  SYSTEM_MBEDTLS_CFLAGS,
  SYSTEM_MBEDTLS_LIBS, MBEDTLS_SOURCE
  SANITIZE, OPTIMIZE, PYTHON,       passed to the build (see ../Makefile)
  OFFLINE, APPLE_ROOTS_SOURCE       passed to the build (see Makefile)
  COVERAGE, DATA
  OBJ_ROOT=<dir>                    where the build goes (default:
                                    ../obj); relative to common/
  V=1                               print the whole compiler commands
                                    (also set by --verbose)
  JOBS                              parallel jobs of the build and of the
                                    tests (default: one for each processor;
                                    -j N wins for the tests)
  OSXCROSS_TOOLS_TEST_AEA,          an AEA file and its key files for a test
  OSXCROSS_TOOLS_TEST_AEA_ALL       that reads it (see
                                    ../tests/formats/archive/aea.cpp)
  UT_TIMEOUT_FACTOR                 multiplies the time that a process may run
  NO_COLOR, TERM                    colors, see --color
VARIABLES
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

# setupEnvironment: sets cleanEnv, CXX and objRoot.
setupEnvironment() {
  # The tests are built with clang++, or with g++ without it. It is looked up
  # here, as the clean PATH of the build may not have it.
  if [ -z "${CXX+x}" ]; then
    if ! CXX=$(type -P clang++ || type -P g++); then
      echo "$scriptName: cannot find clang++ or g++ in the PATH; set CXX" 1>&2
      return 1
    fi
  fi

  cleanEnv=(HOME="$HOME" PATH=/usr/bin:/bin:/usr/sbin)

  if [ -z "${PYTHON+x}" ] && detectedPython=$(type -P python3); then
    PYTHON=$detectedPython
  fi

  for var in CXX CC XZ_SOURCE LIBDEFLATE_SOURCE BZIP2_SOURCE LZFSE \
             LZFSE_SOURCE SYSTEM_LZMA SYSTEM_LIBDEFLATE SYSTEM_BZIP2 \
             SYSTEM_LZFSE SANITIZE OPTIMIZE PYTHON COVERAGE DATA V TMPDIR \
             ENABLE_OPENSSL OPENSSL_CFLAGS OPENSSL_LIBS BUILTIN CRYPTO \
             ENABLE_MBEDTLS SYSTEM_MBEDTLS SYSTEM_MBEDTLS_CFLAGS \
             SYSTEM_MBEDTLS_LIBS MBEDTLS_SOURCE OFFLINE APPLE_ROOTS_SOURCE; do
    if [ -n "${!var+x}" ]; then
      cleanEnv+=("$var=${!var}")
    fi
  done

  # The Makefile assigns OBJ_ROOT itself: it has to be an argument of make.
  objRoot=${OBJ_ROOT:-$commonDir/obj}

  case $objRoot in
    /*) ;;
    *) objRoot=$commonDir/$objRoot ;;
  esac
}

# findMake: sets makeProgram.
findMake() {
  case $(uname -s) in
    DragonFly|FreeBSD|NetBSD|OpenBSD) makeName=gmake ;;
    *) makeName=make ;;
  esac

  if ! makeProgram=$(type -P "$makeName"); then
    echo "$scriptName: cannot find $makeName" 1>&2
    return 1
  fi
}

# build: builds the tests and their fixtures.
build() {
  local jobs=${JOBS:-$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null ||
                       echo 2)}
  echo "Building common tests and fixtures with $CXX ($jobs jobs)" 1>&2

  if ! env -i "${cleanEnv[@]}" "$makeProgram" --no-print-directory \
       -C "$commonDir" OBJ_ROOT="$objRoot" -j"$jobs" all 1>&2; then
    echo "$scriptName: the build failed" 1>&2
    return 1
  fi
}

# testEnvironment: adds the variables that the tests read and ends the output
# of the build with an empty line.
testEnvironment() {
  # The test of the default backend compares with it.
  if [ -n "${CRYPTO:-}" ]; then
    cleanEnv+=("OSXCROSS_TOOLS_TEST_CRYPTO=$CRYPTO")
  fi

  for var in NO_COLOR TERM UT_TIMEOUT_FACTOR OSXCROSS_TOOLS_TEST_AEA \
             OSXCROSS_TOOLS_TEST_AEA_ALL; do
    if [ -n "${!var+x}" ]; then
      cleanEnv+=("$var=${!var}")
    fi
  done

  echo 1>&2
}
