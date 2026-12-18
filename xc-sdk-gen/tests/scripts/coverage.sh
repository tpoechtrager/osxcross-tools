#!/usr/bin/env bash
#
# Line and branch coverage of the unit tests, per file, with Clang's
# source-based coverage (llvm-cov). The tests are built into their own
# directory, so the normal build in tests/obj is not touched.
#
# Usage: coverage.sh [-o <dir>] [-j <jobs>] [<test filter>...]
#
#   -o <dir>   where the build, the profile data and the reports go
#              (default: obj-coverage)
#   <filter>   names of tests to run, as for tests/run.sh (default: all)
#
# Needs Clang with llvm-profdata and llvm-cov of the same version (found next
# to $CXX or in the PATH). Prints a table of the files of src/ and of the
# files of ../common/ that the tool uses: lines, branches, in percent, and
# writes the same as coverage.txt, with the full llvm-cov report as
# report.txt, to the directory. The test program runs with the sanitizers of
# the normal build.

set -eu

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
root=$(cd "$here/../.." && pwd)
out=$root/obj-coverage
jobs=$(nproc 2>/dev/null || echo 4)

while getopts "o:j:" opt; do
  case $opt in
    o) out=$(mkdir -p "$OPTARG" && cd "$OPTARG" && pwd) ;;
    j) jobs=$OPTARG ;;
    *) echo "usage: coverage.sh [-o dir] [-j jobs] [filter...]" >&2; exit 2 ;;
  esac
done
shift $((OPTIND - 1))

cxx=${CXX:-$(command -v clang++ || true)}
[ -n "$cxx" ] || { echo "coverage.sh: clang++ not found" >&2; exit 1; }
bin=$(dirname "$(command -v "$cxx")")
profdata=$bin/llvm-profdata
cov=$bin/llvm-cov
[ -x "$profdata" ] || profdata=$(command -v llvm-profdata)
[ -x "$cov" ] || cov=$(command -v llvm-cov)

mkdir -p "$out"
make --no-print-directory -C "$root/tests" -j"$jobs" COVERAGE=1 \
  CXX="$cxx" OBJ_ROOT="$out/obj" all 1>&2

rm -rf "$out/prof"
mkdir -p "$out/prof"
# The test program runs in a clean environment like tests/run.sh does.
env -i HOME="$HOME" PATH=/usr/bin:/bin:/usr/sbin NO_COLOR=1 \
  LLVM_PROFILE_FILE="$out/prof/%p-%m.profraw" \
  "$out/obj/unit-tests" --no-color "$@" 1>&2 || true

"$profdata" merge -sparse "$out"/prof/*.profraw -o "$out/coverage.profdata"
"$cov" report "$out/obj/unit-tests" -instr-profile="$out/coverage.profdata" \
  -show-branch-summary \
  -ignore-filename-regex='/(tests|test-framework|third_party|obj[^/]*)/' \
  > "$out/report.txt"

python3 -I - "$out/report.txt" "$root" > "$out/coverage.txt" <<'PYTHON'
import re
import sys

report, root = sys.argv[1:3]
rows = []
total = None
for line in open(report):
    parts = line.split()
    if len(parts) < 13 or not parts[1].isdigit():
        continue
    # Filename, regions (3), functions (3), lines (3), branches (3).
    name = parts[0]
    lines_total, lines_missed = int(parts[7]), int(parts[8])
    br_total, br_missed = int(parts[10]), int(parts[11])
    row = (name, lines_total, lines_missed, br_total, br_missed)
    if name == "TOTAL":
        total = row
    else:
        rows.append(row)


def pct(total, missed):
    return "%5.1f%%" % (100.0 * (total - missed) / total) if total else "    - "


def short(name):
    name = re.sub(r"^(.*/)?(xc-sdk-gen/)?src/", "src/", name)
    return re.sub(r"^(.*/)?common/", "common/", name)


rows.sort(key=lambda r: (r[2] / r[1] if r[1] else 0), reverse=True)
print("%-34s %7s %7s %7s %7s" % ("file", "lines", "line %", "branch", "br %"))
for name, lt, lm, bt, bm in sorted(rows, key=lambda r: short(r[0])):
    print("%-34s %7d %7s %7d %7s" % (short(name), lt, pct(lt, lm), bt,
                                       pct(bt, bm)))
if total:
    print("%-34s %7d %7s %7d %7s" % ("TOTAL", total[1], pct(total[1], total[2]),
                                       total[3], pct(total[3], total[4])))
PYTHON
cat "$out/coverage.txt"
