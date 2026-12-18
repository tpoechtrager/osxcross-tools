#!/usr/bin/env bash
#
# Shows what run-all.sh found: for each target the number of workers that
# ended, the coverage (cov: edges, ft: features) at the start and at the end,
# the runs, and any crash, oom or timeout files.
#
# Usage: summary.sh [<dir>]    (default: ~/tmp/xc-sdk-gen-fuzz)

dir=${1:-$HOME/tmp/xc-sdk-gen-fuzz}

printf '%-12s %10s %10s %12s %8s  %s\n' target cov-start cov-end runs corpus \
  findings
for run in "$dir"/run/*/; do
  t=$(basename "$run")
  logs=$(ls "$run"fuzz-*.log 2>/dev/null)
  [ -n "$logs" ] || continue
  start=$(cat $logs | grep -m1 -E '^#[0-9]+\s+(INITED|NEW|pulse)' |
          sed -E 's/.*cov: ([0-9]+).*/\1/')
  end=$(cat $logs | grep -E '^#[0-9]+\s+(DONE|NEW|REDUCE|pulse)' |
        sed -E 's/.*cov: ([0-9]+).*/\1/' | sort -n | tail -n 1)
  runs=$(cat $logs | grep -E '^Done [0-9]+ runs' |
         awk '{s += $2} END {print s + 0}')
  files=$(ls "$dir/corpus/$t" 2>/dev/null | wc -l)
  found=$(ls "$run" 2>/dev/null | grep -E '^(crash|oom|timeout|leak|slow-unit)-' |
          wc -l)
  printf '%-12s %10s %10s %12s %8s  %s\n' "$t" "${start:--}" "${end:--}" \
    "$runs" "$files" "$found"
done
