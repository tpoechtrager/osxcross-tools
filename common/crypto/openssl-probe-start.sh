#!/bin/sh
#
# Runs openssl-probe.sh with a time limit and its lock. The time that another
# build holds the lock counts, too.
#
# Usage: openssl-probe-start.sh <seconds>
#
# The variables are those of openssl-probe.sh, whose line it prints. If there is
# none, it prints "0 <reason>".

common=$CS_ROOT/common

mkdir -p "$CS_DIR" 2>/dev/null || {
  echo "0 cannot write to $CS_DIR"
  exit 0
}

sh "$common/time-limit.sh" "$1" "$CS_DIR" \
  sh "$common/lock.sh" "$CS_DIR.lock" \
  sh "$common/crypto/openssl-probe.sh"
status=$?

if [ $status = 124 ]; then
  echo "0 the test of OpenSSL took more than $1 seconds"
elif [ $status != 0 ]; then
  echo "0 the test of OpenSSL ended with status $status"
fi
