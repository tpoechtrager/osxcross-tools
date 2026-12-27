#!/bin/sh
#
# Prints the copyright notices of the sources in a directory, for the licenses
# of a release package: the BSD licenses require them with the binaries. Of
# each file with "Copyright" in the comments in front of its first code, all
# these comments are printed. A file can start with a comment of its own, such
# as a revision id, before the one with the license.
#
# Usage: source-notices.sh <directory>

set -eu

[ $# -eq 1 ] || { echo "usage: source-notices.sh <directory>" >&2; exit 2; }
cd "$1"

grep -rlI 'Copyright' . | LC_ALL=C sort | while IFS= read -r f; do
  LC_ALL=C awk -v file="${f#./}" '
    {
      line = $0
      while (1) {
        if (comment) {
          end = index(line, "*/")
          if (!end) break
          line = substr(line, end + 2)
          comment = 0
        }
        sub(/^[ \t\r\f]+/, "", line)
        if (line == "" || substr(line, 1, 2) == "//") break
        if (substr(line, 1, 2) != "/*") exit
        comment = 1
        line = substr(line, 3)
      }
      text = text $0 "\n"
    }
    END { if (text ~ /Copyright/) printf "==== %s ====\n%s\n", file, text }' "$f"
done
