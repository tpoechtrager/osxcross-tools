#!/bin/sh
#
# Checks build-info.sh and build-info.mk: the commit and the date that
# --version prints, and when make writes and compiles them again. It builds a
# small program in a temporary directory that looks like the repository.
#
# Usage: check-build-info.sh [<C++ compiler>]
#        (default: CXX, else clang++, else g++)

repo=$(cd "$(dirname "$0")/../../.." && pwd) || exit 1
cxx=${1:-${CXX:-$(command -v clang++ || echo g++)}}
if command -v gmake >/dev/null 2>&1; then gnuMake=gmake; else gnuMake=make; fi

command -v git >/dev/null 2>&1 || {
  echo "check-build-info.sh: skipped, no git"
  exit 0
}

work=$(mktemp -d "${TMPDIR:-/tmp}/build-info.XXXXXX") || exit 1
work=$(cd "$work" && pwd -P) || exit 1
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM

# Nothing of the caller's Git or build.
unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE GIT_COMMON_DIR SOURCE_DATE_EPOCH \
  MAKEFLAGS MFLAGS
HOME=$work
GIT_CONFIG_NOSYSTEM=1
GIT_AUTHOR_NAME=test GIT_AUTHOR_EMAIL=test@example.com
GIT_COMMITTER_NAME=test GIT_COMMITTER_EMAIL=test@example.com
export HOME GIT_CONFIG_NOSYSTEM GIT_AUTHOR_NAME GIT_AUTHOR_EMAIL \
  GIT_COMMITTER_NAME GIT_COMMITTER_EMAIL

url=https://github.com/tpoechtrager/osxcross-tools/commit
failures=0
checks=0

# newTree <directory>: the sources of the program.
newTree() {
  mkdir -p "$1/common/base/util" &&
    cp "$repo/common/build-info.sh" "$repo/common/build-info.mk" \
      "$repo/common/build-commit" "$1/common/" &&
    cp "$repo/common/base/util/build-info.h" \
      "$repo/common/base/util/build-info.cpp" "$1/common/base/util/" &&
    cp "$repo/.gitattributes" "$1/" || exit 1
  # In a copy made by git archive, build-commit already names a commit.
  printf '$Format:%%H$\n' > "$1/common/build-commit" || exit 1
  cat > "$1/main.cpp" <<'END'
#include <iostream>

#include "common/base/util/build-info.h"

int main() { std::cout << util::formatBuildInfo("tool"); }
END
  # The recipes are one line each, so that no tab is needed.
  cat > "$1/Makefile" <<'END'
OBJ = obj
COMMON = common
ALL_FLAGS = -std=c++11 -I. $(FLAGS)
OBJS = $(OBJ)/main.o $(OBJ)/base.o
Q = @
show = @echo "  $(1)"
.PHONY: all FORCE
all: tool
include $(COMMON)/build-info.mk
$(OBJ)/.config: export CONFIG = $(CXX)|$(ALL_FLAGS)
$(OBJ)/.config: FORCE ; @mkdir -p $(OBJ) && { printf '%s\n' "$$CONFIG" | cmp -s - $@ || printf '%s\n' "$$CONFIG" > $@; }
$(OBJ)/main.o: main.cpp $(OBJ)/.config ; @$(CXX) $(ALL_FLAGS) -c -o $@ main.cpp
$(OBJ)/base.o: common/base/util/build-info.cpp $(OBJ)/.config ; @$(CXX) $(ALL_FLAGS) -c -o $@ common/base/util/build-info.cpp
tool: $(OBJS) ; @echo "  LD  tool" && $(CXX) -o $@ $(OBJS)
END
}

# build <directory> [make arguments]; the output of make goes to $work/out.
build() {
  dir=$1
  shift
  "$gnuMake" -C "$dir" CXX="$cxx" "$@" > "$work/out" 2>&1 || {
    cat "$work/out"
    echo "check-build-info.sh: make in $dir failed" >&2
    exit 1
  }
}

check() { # title expected actual
  checks=$((checks + 1))
  if [ "$2" = "$3" ]; then
    echo "ok   $1"
  else
    echo "FAIL $1"
    printf '  expected: %s\n  got:      %s\n' "$2" "$3"
    failures=$((failures + 1))
  fi
}

# What make compiled and linked: "CXX build-info.cpp LD tool" or nothing.
done_() {
  grep '^  [A-Z]' "$work/out" | tr -s ' \n' '  ' |
    sed 's/^ *//; s/ *$//'
}

again="CXX build-info.cpp LD tool"
today=$(date -u +%Y-%m-%d)
src=$work/src
newTree "$src"

build "$src"
check "no Git" "OSXCross tool unknown commit (built $today)" "$("$src/tool")"
build "$src"
check "no Git: no change" "" "$(done_)"

(cd "$src" && git init -q . && git add Makefile main.cpp common .gitattributes &&
  git commit -q -m first) || exit 1
head=$(cd "$src" && git rev-parse HEAD)
short=$(printf %.8s "$head")
sleep 1
build "$src"
check "new commit: built again" "$again" "$(done_)"
check "commit" "OSXCross tool $short (built $today)
$url/$head" "$("$src/tool")"
build "$src"
check "commit: no change" "" "$(done_)"

# A new day alone builds nothing: date says that it is another day.
mkdir -p "$work/bin"
printf '#!/bin/sh\necho 2099-01-01\n' > "$work/bin/date"
chmod +x "$work/bin/date"
(PATH=$work/bin:$PATH; export PATH; build "$src") || exit 1
check "another day: no change" "" "$(done_)"

: > "$src/untracked"
build "$src"
check "untracked file: no change" "" "$(done_)"

sleep 1
echo '// changed' >> "$src/main.cpp"
build "$src"
check "modified: built again" "OSXCross tool $short (modified; built $today)
$url/$head" "$("$src/tool")"
build "$src"
check "modified: no change" "" "$(done_)"

sleep 1
build "$src" FLAGS=-DOTHER
check "other options: built again" "$again" "$(done_)"
(cd "$src" && git checkout -q main.cpp) || exit 1

sleep 1
SOURCE_DATE_EPOCH=0
export SOURCE_DATE_EPOCH
build "$src"
check "SOURCE_DATE_EPOCH=0" "OSXCross tool $short (built 1970-01-01)
$url/$head" "$("$src/tool")"
build "$src"
check "SOURCE_DATE_EPOCH: no change" "" "$(done_)"

for pair in 951868799:2000-02-29 951868800:2000-03-01 \
    1700000000:2023-11-14 4102444800:2100-01-01; do
  sleep 1
  SOURCE_DATE_EPOCH=${pair%:*}
  build "$src"
  check "SOURCE_DATE_EPOCH=${pair%:*}" "OSXCross tool $short (built ${pair#*:})
$url/$head" "$("$src/tool")"
done

cp "$src/obj/build-info.cpp" "$work/first.cpp"
rm -rf "$src/obj" "$src/tool"
build "$src"
check "two builds of a commit are the same" same \
  "$(cmp -s "$work/first.cpp" "$src/obj/build-info.cpp" && echo same)"

SOURCE_DATE_EPOCH=yesterday
check "SOURCE_DATE_EPOCH that is no number" failed \
  "$("$gnuMake" -C "$src" CXX="$cxx" > "$work/out" 2>&1 || echo failed)"
unset SOURCE_DATE_EPOCH

# Git refuses or is missing: the file of the build stays ("sudo make
# install").
sleep 1
build "$src"
printf '#!/bin/sh\nexit 128\n' > "$work/bin/git"
chmod +x "$work/bin/git"
rm "$work/bin/date"
sleep 1
(PATH=$work/bin:$PATH; export PATH; build "$src") || exit 1
check "Git that fails: no change" "" "$(done_)"
rm "$work/bin/git"

# Git's variables of a caller, such as a hook, do not count.
mkdir -p "$work/other" && (cd "$work/other" && git init -q . &&
  git commit -q --allow-empty -m other) || exit 1
(GIT_DIR=$work/other/.git; export GIT_DIR; build "$src") || exit 1
check "GIT_DIR of a caller: no change" "" "$(done_)"

# A copy of the tools inside another repository does not have its commit.
mkdir -p "$work/outer" && newTree "$work/outer/tools" &&
  (cd "$work/outer" && git init -q . && git add . &&
    git commit -q -m outer) || exit 1
build "$work/outer/tools"
check "inside another repository" "OSXCross tool unknown commit (built $today)" \
  "$("$work/outer/tools/tool")"

mkdir -p "$work/root" && newTree "$work/root" && rm "$work/root/.gitattributes" &&
  (cd "$work/root" && git init -q . && git add . && git commit -q -m other) ||
  exit 1
build "$work/root"
check "repository without the tools' .gitattributes" \
  "OSXCross tool unknown commit (built $today)" "$("$work/root/tool")"

# git archive writes the commit into build-commit, which counts in another
# repository, too.
mkdir -p "$work/outer/archive" &&
  (cd "$src" && git archive HEAD) | (cd "$work/outer/archive" && tar -xf -) ||
  exit 1
build "$work/outer/archive"
check "git archive" "OSXCross tool $short (built $today)
$url/$head" "$("$work/outer/archive/tool")"

echo "check-build-info: $checks checks, $failures failed"
[ "$failures" = 0 ]
