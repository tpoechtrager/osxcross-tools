#!/usr/bin/env bash
#
# Builds the tests of common/ and runs them.
#
# Usage: run.sh [--list] [--verbose] [-j N] [--no-fork]
#               [--color | --no-color] [--exclude=filter...] [filter...]
#        run.sh --help
#
# See ../docs/testing.md.

dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd) || exit 1
commonDir=$(cd "$dir/.." && pwd) || exit 1
testName="common tests and fixtures"
filterExample="'formats/archive/aea:' or 'aea:'"
buildVariables="PYTHON COVERAGE DATA TMPDIR"
# shellcheck source=../test-variables.sh
. "$commonDir/test-variables.sh"
useCC
useFormats
useCrypto
useTLS
buildHelp="$buildHelp"'
  COVERAGE, DATA                    passed to the build (see ../Makefile)
  OBJ_ROOT=<dir>                    where the build goes (default:
                                    ../obj); relative to common/'
testVariables="OSXCROSS_TOOLS_TEST_AEA OSXCROSS_TOOLS_TEST_AEA_ALL"
testHelp='  OSXCROSS_TOOLS_TEST_AEA,          an AEA file and its key files for a test
  OSXCROSS_TOOLS_TEST_AEA_ALL       that reads it (see
                                    ../tests/formats/archive/aea.cpp)'

setupTests() {
  # The Makefile assigns OBJ_ROOT itself: it has to be an argument of make.
  objRoot=${OBJ_ROOT:-$commonDir/obj}

  case $objRoot in
    /*) ;;
    *) objRoot=$commonDir/$objRoot ;;
  esac

  makeArguments=("OBJ_ROOT=$objRoot")
  testProgram=$objRoot/unit-tests
}

testSettings() {
  # The test of the default backend compares with it.
  if [ -n "${CRYPTO:-}" ]; then
    cleanEnv+=("OSXCROSS_TOOLS_TEST_CRYPTO=$CRYPTO")
  fi
}

makeDir=$commonDir
# shellcheck source=../../test-framework/run-tests.sh
. "$commonDir/../test-framework/run-tests.sh"
