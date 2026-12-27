# shellcheck shell=bash
# Shared by run.sh and coverage.sh, which source it (it is not run).
#
# It sets up the clean environment of the build and of the tests, finds a
# Clang for the tests that start one, and builds with make. The scripts set
# dir to the directory of the unit tests before.

# The environment of the build and of the tests: nothing of the caller's
# environment goes in except what is named here.
cleanEnv=()

# usageVariables: the variables that the scripts read, for --help.
usageVariables() {
  cat <<'VARIABLES'
Variables:
  CXX                               the C++ compiler (default: clang++ in
                                    the PATH, else g++)
  SANITIZE, OPTIMIZE, PYTHON        passed to the build (see Makefile)
  OFFLINE, APPLE_ROOTS_SOURCE       passed to the build (see Makefile)
  ENABLE_OPENSSL, OPENSSL_CFLAGS,   the crypto backends (see
  OPENSSL_LIBS, BUILTIN, CRYPTO     ../../common/crypto/crypto.mk)
  ENABLE_MBEDTLS, SYSTEM_MBEDTLS,   the TLS backends (see
  SYSTEM_MBEDTLS_CFLAGS,            ../../common/tls/tls.mk)
  SYSTEM_MBEDTLS_LIBS, MBEDTLS_SOURCE
  V=1                               print the whole compiler commands
                                    (also set by --verbose)
  JOBS                              parallel jobs of the build and of the
                                    tests (default: one for each processor;
                                    -j N wins for the tests)
  CODESIGN_TEST_CLANG               the bin directory of a Clang with
                                    ld64.lld for the tests that link Mach-O
                                    files (default: the one in PATH; empty:
                                    none)
  CODESIGN_TEST_TIMESTAMP_URL       a public time-stamp authority, such as
                                    http://timestamp.apple.com/ts01, for a
                                    test that signs with it (default: none,
                                    the tests stay offline)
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

# setupEnvironment: sets cleanEnv, CXX and CODESIGN_TEST_CLANG.
setupEnvironment() {
  # The tests are built with clang++, or with g++ without it. It is looked up
  # here, as the clean PATH of the build may not have it.
  if [ -z "${CXX+x}" ]; then
    if ! CXX=$(type -P clang++ || type -P g++); then
      echo "$scriptName: cannot find clang++ or g++ in the PATH; set CXX" 1>&2
      return 1
    fi
  fi

  # Discover Clang on the caller's PATH before using the clean environment.
  # An explicit empty value disables the tests that need a real Clang.
  if [ -z "${CODESIGN_TEST_CLANG+x}" ] && detectedClang=$(type -P clang) &&
     [ -x "$detectedClang" ]; then
    CODESIGN_TEST_CLANG=$(dirname -- "$detectedClang")
  fi

  # The tests invoke Clang from their temporary working directories.
  if [ -n "${CODESIGN_TEST_CLANG:-}" ] &&
     clangBin=$(CDPATH='' cd -- "$CODESIGN_TEST_CLANG" 2>/dev/null &&
                pwd -P); then
    CODESIGN_TEST_CLANG=$clangBin
  fi

  cleanEnv=(HOME="$HOME" PATH=/usr/bin:/bin:/usr/sbin)

  if [ -z "${PYTHON+x}" ] && detectedPython=$(type -P python3); then
    PYTHON=$detectedPython
  fi

  for var in CXX SANITIZE OPTIMIZE PYTHON V ENABLE_OPENSSL \
             OPENSSL_CFLAGS OPENSSL_LIBS BUILTIN CRYPTO \
             ENABLE_MBEDTLS SYSTEM_MBEDTLS SYSTEM_MBEDTLS_CFLAGS \
             SYSTEM_MBEDTLS_LIBS MBEDTLS_SOURCE OFFLINE APPLE_ROOTS_SOURCE; do
    if [ -n "${!var+x}" ]; then
      cleanEnv+=("$var=${!var}")
    fi
  done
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

# build: builds the tests and their fixtures; the arguments are added to the
# environment of the build, such as COVERAGE=1.
build() {
  local jobs=${JOBS:-$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null ||
                       echo 2)}
  echo "Building notarytool tests and fixtures with $CXX ($jobs jobs)" 1>&2

  if ! env -i "${cleanEnv[@]}" "$@" "$makeProgram" --no-print-directory \
       -C "$dir" -j"$jobs" all 1>&2; then
    echo "$scriptName: the build failed" 1>&2
    return 1
  fi
}

# testEnvironment: adds the variables that the tests read, reports which Clang
# the tests that start one use, and ends the output of the build with an
# empty line.
testEnvironment() {
  for var in CODESIGN_TEST_CLANG CODESIGN_TEST_TIMESTAMP_URL NO_COLOR TERM \
             UT_TIMEOUT_FACTOR; do
    if [ -n "${!var+x}" ]; then
      cleanEnv+=("$var=${!var}")
    fi
  done

  if [ -n "${CODESIGN_TEST_CLANG:-}" ]; then
    echo "Clang for the tests that link Mach-O files: $CODESIGN_TEST_CLANG" 1>&2
  else
    echo "No Clang for the tests that link Mach-O files" \
         "(CODESIGN_TEST_CLANG)" 1>&2
  fi

  echo 1>&2
}
