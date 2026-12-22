#!/bin/sh
#
# Runs a command while no other one runs with the same lock, so that two
# builds that start at the same time (make in two tools) do not write the same
# files in common/obj/.
#
# Usage: lock.sh <lock file> <command> [<argument>...]
#
# The system drops the lock when the process that holds it ends, however it
# ends. The lock file stays. flock is on Linux, lockf on FreeBSD and macOS;
# OpenBSD has neither, but Perl. Without all three, the command runs without a
# lock.

lock=$1
shift
mkdir -p "$(dirname "$lock")" || exit 1

if command -v flock >/dev/null 2>&1; then
  # The command does not get the descriptor: a server that it starts would keep
  # the lock.
  exec 9>>"$lock" && flock 9 || exit 1
  "$@" 9>&-
elif command -v lockf >/dev/null 2>&1; then
  exec lockf -k "$lock" "$@"
elif command -v perl >/dev/null 2>&1; then
  # Perl does not pass the descriptor on either.
  exec perl -MFcntl=:flock -e '
    my $lock = shift;
    my $file;
    open($file, ">>", $lock) && flock($file, LOCK_EX) or
      die("lock.sh: cannot lock $lock: $!\n");
    my $status = system(@ARGV);
    exit($status == 0 ? 0 : ($status >> 8) || 1);' "$lock" "$@"
else
  exec "$@"
fi
