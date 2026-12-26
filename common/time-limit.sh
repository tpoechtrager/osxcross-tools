#!/bin/sh
#
# Runs a command and ends it, with all the processes that it started, if it
# takes too long. Not every system has the timeout command of GNU.
#
# Usage: time-limit.sh <seconds> <directory> <command> [<argument>...]
#
# Prints what the command wrote to stdout and exits with its status, or with
# 124 after the limit. The output goes through a file in the directory: a
# process that cannot be found and ended would keep a pipe open, and the caller
# would wait for it.

seconds=$1
output=$2/output.$$
shift 2

"$@" > "$output" &
child=$!

# killTree <process>: stops it first, so that it starts nothing new.
killTree() {
  kill -STOP "$1" 2>/dev/null
  # shellcheck disable=SC2046
  set -- "$1" $(ps -A -o pid= -o ppid= 2>/dev/null |
                awk -v parent="$1" '$2 == parent { print $1 }')
  kill -KILL "$1" 2>/dev/null

  while [ $# -gt 1 ]; do
    # A process of its own, because sh has no local variables.
    (killTree "$2")
    shift
  done
}

(
  trap 'kill "$sleeper" 2>/dev/null; exit' TERM
  sleep "$seconds" &
  sleeper=$!
  wait "$sleeper"
  # From here on, nothing may end this process before all of them are gone.
  trap '' TERM
  : > "$output.late"
  killTree "$child"
) < /dev/null > /dev/null 2>&1 &
timer=$!

trap 'kill "$timer"; killTree "$child"; wait "$timer"
  rm -f "$output" "$output.late"; exit 1' HUP INT TERM
wait "$child" 2>/dev/null
status=$?
kill "$timer" 2>/dev/null
wait "$timer" 2>/dev/null

if [ -f "$output.late" ]; then
  status=124
else
  cat "$output"
fi

rm -f "$output" "$output.late"
exit "$status"
