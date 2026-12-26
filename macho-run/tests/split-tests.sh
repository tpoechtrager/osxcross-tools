#!/bin/sh
# Usage: split-tests.sh SOURCE-DIR OUT-DIR
# Fills OUT-DIR with the test sources of SOURCE-DIR: each part of the collections (*.split.*) as a file of its
# own, and a symlink for every other file. In a collection, a line "//--- NAME" starts the part NAME, which is
# everything up to the next such line (the format of LLVM's split-file). Text before the first part is ignored.
# OUT-DIR belongs to this script: other files in it are removed. Runs that share it may work at the same time.
[ $# = 2 ] || { echo "usage: $0 source-dir out-dir" >&2; exit 2; }
src=$(cd "$1" && pwd) && mkdir -p "$2" && out=$(cd "$2" && pwd) || exit 1
tmp=$out/.tmp.$$
rm -rf "$tmp" && mkdir "$tmp" || exit 1
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM

set --
plain=
for f in "$src"/*; do
  case $f in
    *.split.*) set -- "$@" "$f";;
    *) plain="$plain ${f##*/}";;
  esac
done

# The parts go into $tmp; $tmp/.parts lists their names.
if [ $# != 0 ]; then
  LC_ALL=C awk -v tmp="$tmp" -v plain="$plain" '
    BEGIN {
      n = split(plain, p, " ")
      for (i = 1; i <= n; i++) seen[p[i]] = "a file of its own"
      list = tmp "/.parts"
      printf "" > list
    }
    function fail(msg) { print "split-tests: " FILENAME ": " msg > "/dev/stderr"; failed = 1; exit 1 }
    FNR == 1 { if (file != "") close(file); file = "" }
    /^\/\/--- / {
      name = substr($0, 7)
      if (name !~ /^[A-Za-z0-9_][A-Za-z0-9_.+-]*$/) fail("bad part name \"" name "\"")
      if (name in seen) fail(name " is also in " seen[name])
      seen[name] = FILENAME
      if (file != "") close(file)
      file = tmp "/" name
      printf "" > file
      print name > list
      next
    }
    file != "" { print > file }
    END { if (failed) exit 1 }
  ' "$@" || exit 1
else
  : > "$tmp/.parts"
fi

# A file is replaced only when it changed, and always as a whole (mv), so that another run can read it.
keep=' '
while read -r name; do
  keep="$keep$name "
  if [ -h "$out/$name" ] || [ ! -f "$out/$name" ] || ! cmp -s "$tmp/$name" "$out/$name"; then
    mv -f "$tmp/$name" "$out/$name" || exit 1
  fi
done < "$tmp/.parts"
for name in $plain; do
  keep="$keep$name "
  if [ ! -h "$out/$name" ] || [ ! "$out/$name" -ef "$src/$name" ]; then
    ln -s "$src/$name" "$tmp/$name" && mv -f "$tmp/$name" "$out/$name" || exit 1
  fi
done

for f in "$out"/*; do
  case $keep in *" ${f##*/} "*) ;; *) rm -f "$f";; esac
done
