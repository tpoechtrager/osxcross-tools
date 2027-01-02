#!/bin/sh
#
# Prints the copyright notices of the sources in a directory, for the licenses
# of a release package: the BSD licenses require them with the binaries. Of
# each file with "Copyright" in the comments in front of its first code, all
# these comments are printed. A file can start with a comment of its own, such
# as a revision id, before the one with the license.
#
# Our own notice does not count: the LICENSE of the runtime covers it. A file
# that has no other one is left out.
#
# Usage: source-notices.sh <directory>

set -eu

[ $# -eq 1 ] || { echo "usage: source-notices.sh <directory>" >&2; exit 2; }
cd "$1"

# Not in a pipe, which would hide a failure of grep or sort. grep exits with 1
# if no file matches and with more on an error.
list=$(mktemp "${TMPDIR:-/tmp}/source-notices.XXXXXX")
trap 'rm -f "$list"' EXIT
status=0
grep -rlI 'Copyright' . >"$list" || status=$?
[ "$status" -le 1 ] || exit "$status"
LC_ALL=C sort -o "$list" "$list"

while IFS= read -r f; do
  LC_ALL=C awk -v file="${f#./}" '
    {
      line = $0
      seen = comment
      while (1) {
        if (comment) {
          end = index(line, "*/")
          if (!end) break
          line = substr(line, end + 2)
          comment = 0
        }
        sub(/^[ \t\r\f]+/, "", line)
        if (line == "" || substr(line, 1, 2) == "//") break
        if (substr(line, 1, 2) != "/*") {
          # Code. Keep a comment in front of it on the same line.
          if (seen) text = text substr($0, 1, length($0) - length(line)) "\n"
          exit
        }
        seen = 1
        comment = 1
        line = substr(line, 3)
      }
      text = text $0 "\n"
    }
    END {
      others = text
      gsub(/Copyright \(C\) [0-9]+ by Thomas Poechtrager/, "", others)
      if (others ~ /Copyright/) printf "==== %s ====\n%s\n", file, text
    }' "$f"
done <"$list"
