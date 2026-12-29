#!/usr/bin/env bash
#
# Builds the tests of xc-sdk-gen and runs them.
#
# Usage: run.sh [--list] [--verbose] [-j N] [--no-fork]
#               [--color | --no-color] [--exclude=filter...] [filter...]
#        run.sh --help
#
# See README.md.

dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd) || exit 1
testName="xc-sdk-gen tests and fixtures"
filterExample="'extract/aea:' or 'aea:'"
buildVariables=PYTHON
# shellcheck source=../../common/test-variables.sh
. "$dir/../../common/test-variables.sh"
useCC
useFormats
useCrypto
# shellcheck source=../../test-framework/run-tests.sh
. "$dir/../../test-framework/run-tests.sh"
