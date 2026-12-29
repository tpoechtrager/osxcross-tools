#!/usr/bin/env bash
#
# Builds the tests of PlistBuddy and runs them.
#
# Usage: run.sh [--list] [--verbose] [-j N] [--no-fork]
#               [--color | --no-color] [--exclude=filter...] [filter...]
#        run.sh --help
#
# See README.md.

dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd) || exit 1
testName="PlistBuddy tests"
filterExample="'program/commands:' or 'commands:'"
# shellcheck source=../../common/test-variables.sh
. "$dir/../../common/test-variables.sh"
useCC
useCrypto
# shellcheck source=../../test-framework/run-tests.sh
. "$dir/../../test-framework/run-tests.sh"
