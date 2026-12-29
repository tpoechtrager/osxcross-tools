#!/usr/bin/env bash
#
# Builds the tests of notarytool and runs them.
#
# Usage: run.sh [--list] [--verbose] [-j N] [--no-fork]
#               [--color | --no-color] [--exclude=filter...] [filter...]
#        run.sh --help
#
# See README.md.

dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd) || exit 1
testName="notarytool tests and fixtures"
filterExample="'program/aws-chunked:' or 'aws-chunked:'"
buildVariables=PYTHON
clangVariable=CODESIGN_TEST_CLANG
testVariables="CODESIGN_TEST_CLANG CODESIGN_TEST_TIMESTAMP_URL"
testHelp='  CODESIGN_TEST_CLANG               the bin directory of a Clang with
                                    ld64.lld for the tests that link Mach-O
                                    files (default: the one in PATH; empty:
                                    none)
  CODESIGN_TEST_TIMESTAMP_URL       a public time-stamp authority, such as
                                    http://timestamp.apple.com/ts01, for a
                                    test that signs with it (default: none,
                                    the tests stay offline)'
# shellcheck source=../../common/test-variables.sh
. "$dir/../../common/test-variables.sh"
useCrypto
useTLS
# shellcheck source=../../test-framework/run-tests.sh
. "$dir/../../test-framework/run-tests.sh"
