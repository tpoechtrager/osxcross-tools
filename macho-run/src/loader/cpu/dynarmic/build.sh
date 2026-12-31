#!/usr/bin/env bash
# Fetch and build dynarmic, the fork of the Darling project: the newest commit of its default branch, or a fixed one.
#   build.sh <source directory> <build directory> <directory with the headers of Boost> <C++ compiler> <jobs> [commit]
# <build directory>/built holds the commit of the libraries there. It changes only when they do, so that make does not
# link again. V=0 hides the progress of Git.
set -e -o pipefail
src=$1 build=$2 boost=$3 cxx=$4 jobs=$5 want=$6
url=https://github.com/darlinghq/dynarmic
progress=--progress
[ "${V:-1}" = 0 ] && progress=-q

die() { echo "macho-run: $*" >&2; exit 1; }
short() { printf '%.8s' "$1"; }
have() { git -C "$src" rev-parse -q --verify "$1^{commit}" 2>/dev/null; }

[[ $want =~ ^([0-9a-f]{7,40})?$ ]] || die "DYNARMIC_COMMIT=$want is not a commit hash (7 to 40 of 0-9 and a-f)"
built=$(cat "$build/built" 2>/dev/null || true)
[ -e "$src/.git" ] || git init -q "$src"

if [ -n "$want" ]; then
  if ! commit=$(have "$want"); then
    # GitHub sends a single commit only for its full hash.
    if [ ${#want} = 40 ]; then
      git -C "$src" fetch $progress --depth 1 "$url" "$want" || die "cannot fetch dynarmic $want from $url"
    else
      deepen=
      [ "$(git -C "$src" rev-parse --is-shallow-repository)" = true ] && deepen=--unshallow
      git -C "$src" fetch $progress $deepen --filter=blob:none "$url" '+refs/heads/*:refs/remotes/origin/*' ||
        die "cannot fetch the history of dynarmic from $url"
    fi
    commit=$(have "$want") || die "$url has no commit $want"
  fi
elif commit=$(timeout 20 git ls-remote "$url" HEAD 2>/dev/null | cut -f 1) && [ -n "$commit" ]; then
  if ! have "$commit" > /dev/null; then
    git -C "$src" fetch $progress --depth 1 "$url" "$commit" || die "cannot fetch dynarmic $commit from $url"
  fi
elif commit=$(have HEAD); then
  echo "macho-run: cannot reach $url, using the dynarmic $(short "$commit") that is there" >&2
else
  die "DYNARMIC=1 needs the source of dynarmic, and $url cannot be reached"
fi

if [ "$commit" = "$built" ] && [ ! "$0" -nt "$build/built" ]; then
  exit 0
fi

# dynarmic has C files too: see c-compiler.sh.
cc=$("$(dirname "$0")/../../c-compiler.sh" "$cxx")

echo "macho-run: building dynarmic $(short "$commit")"
# A failed build leaves libraries of two commits.
mkdir -p "$build" && : > "$build/built"
git -C "$src" -c advice.detachedHead=false checkout -q -f "$commit"
# All libraries except those for its tests and for other hosts.
modules=()
while read -r _ path; do
  case $path in
    externals/catch | externals/biscuit | externals/oaknut) ;;
    *) modules+=("$path") ;;
  esac
done < <(git -C "$src" config -f .gitmodules --get-regexp '\.path$')
git -C "$src" submodule --quiet sync
git -C "$src" submodule --quiet update --init --force --depth 1 "${modules[@]}" ||
  die "cannot fetch the libraries that dynarmic $(short "$commit") contains"

if ! { cmake -S "$src" -B "$build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER="$cxx" \
         ${cc:+-DCMAKE_C_COMPILER="$cc"} -DDYNARMIC_FRONTENDS=A64 -DDYNARMIC_TESTS=OFF -DDYNARMIC_USE_BUNDLED_EXTERNALS=ON \
         -DDYNARMIC_WARNINGS_AS_ERRORS=OFF -DBoost_INCLUDE_DIR="$boost" -DCMAKE_POLICY_DEFAULT_CMP0167=OLD &&
       cmake --build "$build" -j"$jobs"; }; then
  "$(dirname "$0")/failed.sh" "$build" "$commit"
  exit 1
fi

echo "$commit" > "$build/built"
