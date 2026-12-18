#!/usr/bin/env bash
#
# Runs every libFuzzer target of xc-sdk-gen for a while, all at the same time,
# with several workers each. The corpus of each target is kept in
# <dir>/corpus/<target> between runs (the start corpus of "make corpus" is
# added the first time), what is found goes to <dir>/run/<target>/ (crash-*,
# oom-*, timeout-* and the logs fuzz-*.log).
#
# Usage: run-all.sh [-f <fuzz dir>] [-d <dir>] [-t <seconds>] [-w <workers>]
#                   [<target>...]
#
#   -f <fuzz dir> the directory with the Makefile of the targets (default: the
#                 directory of this script; ../../common/fuzz has the targets
#                 of the file formats)
#   -d <dir>      default: ~/tmp/xc-sdk-gen-fuzz
#   -t <seconds>  how long each worker runs (default: 3700)
#   -w <workers>  workers for each target (default: 2)
#
# Needs "make" in the fuzz directory (builds obj/fuzz-<target> with Clang and
# libFuzzer, and the start corpus). The targets run with "nice -n 10".
# Prints the targets and where the logs are, then returns: the fuzzers run in
# the background. summary.sh shows the result.

set -eu

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
dir=$HOME/tmp/xc-sdk-gen-fuzz
seconds=3700
workers=2

while getopts "f:d:t:w:" opt; do
  case $opt in
    f) here=$(cd "$OPTARG" && pwd) || exit 1 ;;
    d) dir=$OPTARG ;;
    t) seconds=$OPTARG ;;
    w) workers=$OPTARG ;;
    *) echo "usage: run-all.sh [-f fuzz dir] [-d dir] [-t seconds] [-w workers] [target...]" >&2
       exit 2 ;;
  esac
done
shift $((OPTIND - 1))

make --no-print-directory -C "$here" V=0 -j"$(nproc)" >&2
make --no-print-directory -C "$here" V=0 corpus >&2

targets=("$@")
if [ ${#targets[@]} -eq 0 ]; then
  for f in "$here"/obj/fuzz-*; do
    targets+=("${f##*/fuzz-}")
  done
fi

mkdir -p "$dir"
for t in "${targets[@]}"; do
  mkdir -p "$dir/corpus/$t" "$dir/run/$t"
  cp -n "$here/obj/corpus/$t"/* "$dir/corpus/$t/" 2>/dev/null || true
  limit=()
  [ "$t" = tool ] && limit=(-max_len=700000)
  [ "$t" = partitions ] && limit=(-max_len=100000)
  (cd "$dir/run/$t" && nohup nice -n 10 "$here/obj/fuzz-$t" -timeout=30 \
     -rss_limit_mb=3072 -max_total_time="$seconds" -jobs="$workers" \
     -workers="$workers" -print_final_stats=1 "${limit[@]}" \
     -artifact_prefix="$dir/run/$t/" "$dir/corpus/$t" \
     > "$dir/run/$t/main.log" 2>&1 &)
  echo "started $t"
done
echo "logs: $dir/run/<target>/"
