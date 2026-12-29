#!/usr/bin/env bash
#
# Builds the tests of xc-project-build and runs them.
#
# Usage: run.sh [--list] [--verbose] [-j N] [--no-fork]
#               [--color | --no-color] [--exclude=filter...] [filter...]
#        run.sh --help
#
# See README.md.

dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd) || exit 1
testName="xc-project-build tests and fixtures"
filterExample="'exec/builtin:' or 'builtin:'"
buildVariables=PYTHON
# shellcheck source=../../test-framework/run-tests.sh
. "$dir/../../test-framework/run-tests.sh"
