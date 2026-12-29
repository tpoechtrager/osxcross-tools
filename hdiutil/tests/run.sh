#!/usr/bin/env bash
#
# Builds the tests of hdiutil and runs them.
#
# Usage: run.sh [--list] [--verbose] [-j N] [--no-fork]
#               [--color | --no-color] [--exclude=filter...] [filter...]
#        run.sh --help
#
# See ../../test-framework/README.md.

dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd) || exit 1
testName="hdiutil tests"
filterExample="'program/convert:' or 'convert:'"
buildVariables=PYTHON
# shellcheck source=../../common/test-variables.sh
. "$dir/../../common/test-variables.sh"
useCC
useFormats
useCrypto
# shellcheck source=../../test-framework/run-tests.sh
. "$dir/../../test-framework/run-tests.sh"
