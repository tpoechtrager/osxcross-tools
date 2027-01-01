#!/usr/bin/env bash
# Checks what the build of macho-run downloads: every URL of a source archive or file, fallbacks included, is downloaded
# and compared with its SHA-256, and every tag or branch of a Git repository and the pinned commit of dynarmic must
# exist. Of Boost, which is large, only the URL is requested. The URLs, versions and checksums are read from the build
# scripts: every call of fetch_archive or of a *_fetch function, and every git clone. A URL in a build script that none
# of them covers is a failure.
# Run: tools/check-downloads.sh. It needs the network, curl and git. The exit status is 1 if a check fails.
B=$(cd "$(dirname "$0")/.." && pwd)
. "$B/src/macho-runtime/fetch.sh"
work=$(mktemp -d "${TMPDIR:-/tmp}/check-downloads.XXXXXX") || exit 1
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM
export GIT_TERMINAL_PROMPT=0
PARALLEL=4
failed=0

fail() {
  echo "FAIL: $*"
  failed=1
}

# logical_lines <file>: its lines without comment lines, continuation lines joined.
logical_lines() {
  awk '!cont && /^[[:space:]]*#/ { next }
    { cont = sub(/\\$/, ""); buf = buf $0 }
    !cont { print buf; buf = "" }' "$1"
}

# The stubs for the download functions print "D <sha256> <url>" for every URL.
fetch_archive() {
  local sum=$2 u
  shift 2
  for u in "$@"; do echo "D $sum $u"; done
}
opt_fetch() { fetch_archive "$@"; }

# scan <file>: print the downloads of a build script (D), its Git refs (G <url> <ref> <commit or ->), its literal URLs
# (U) and what cannot be read (E). Variables in a call have the value of the last NAME=value line above it.
scan() (
  cd_file=$1 cd_name=${1#"$B"/} cd_commit=-
  cd_call='(^|[[:space:]])(fetch_archive|[a-z]+_fetch)[[:space:]]+[^|]*'
  if [ "$cd_name" = env.sh ]; then
    # llvm_src clones the tag of the host's Clang; the version that libcxx_version names is the only fixed one.
    eval "$(sed -n '/^libcxx_version() {/,/^}/p' "$cd_file")"
    clang_version() { echo 1.0.0; }
    v=$(libcxx_version)
    [ -n "$v" ] && [ "$v" != 1.0.0 ] || echo "E $cd_name: no LLVM version in libcxx_version"
  fi
  logical_lines "$cd_file" >"$work/lines"
  while IFS= read -r cd_line <&3; do
    case $cd_name in *Makefile | *.mk) cd_line=$(printf '%s\n' "$cd_line" | sed -e 's/\$(\([A-Z_]*\))/${\1}/g' -e 's/\$\$/$/g') ;; esac
    set -f
    for cd_word in $cd_line; do
      if [[ $cd_word =~ ^[A-Z][A-Z0-9_]*=[A-Za-z0-9._-]+$ ]]; then
        case $cd_word in PATH=* | IFS=* | HOME=*) continue ;; esac
        eval "$cd_word"
        [[ $cd_word =~ COMMIT=[0-9a-f]{40}$ ]] && cd_commit=${cd_word#*=}
      fi
    done
    set +f
    printf '%s\n' "$cd_line" | grep -oE "https?://[^][:space:]\"'<>()]*" | sed "s|^|U $cd_name |"

    if [[ $cd_line =~ git[[:space:]](.*[[:space:]])?clone[[:space:]] ]]; then
      cd_ref='' cd_url=''
      [[ $cd_line =~ --branch[[:space:]]+([^[:space:]]+) ]] && eval "cd_ref=${BASH_REMATCH[1]}"
      [[ $cd_line =~ https://[^[:space:]\"\']+ ]] && cd_url=${BASH_REMATCH[0]}
      if [ -n "$cd_ref" ] && [ -n "$cd_url" ]; then
        echo "G $cd_url $cd_ref $cd_commit"
      else
        echo "E $cd_name: no URL or --branch in: $cd_line"
      fi
    fi

    [[ $cd_line =~ $cd_call ]] || continue
    cd_stmt=${BASH_REMATCH[0]} cd_func=${BASH_REMATCH[2]}
    cd_stmt=${cd_stmt%% &&*}
    # Not pins: calls that pass on the arguments of a function, and the retry of build-all.sh with the URLs of a
    # skipped library.
    [[ $cd_stmt =~ \$[@1-9] || $cd_stmt == *' $urls' ]] && continue
    case $cd_func in
      fetch_archive | opt_fetch) ;;
      *) eval "$(sed -n "/^$cd_func() {/,/^}/p" "$cd_file")" ;;
    esac
    : >"$work/found"
    if [[ $cd_stmt == *'$sum'* ]]; then
      # A loop over a list of "<sha256> <file>" lines.
      cd_list=$(sed -n 's/^ *done *<"\$B\/\([^"]*\)"$/\1/p' "$cd_file")
      if [ -f "$B/$cd_list" ]; then
        # shellcheck disable=SC2034 # the call uses $f
        while read -r sum f; do eval "$cd_stmt" >>"$work/found"; done <"$B/$cd_list"
      fi
    else
      eval "$cd_stmt" >>"$work/found"
    fi
    if [ -s "$work/found" ]; then
      cat "$work/found"
    else
      echo "E $cd_name: no download from: $cd_stmt"
    fi
  done 3<"$work/lines"
)

: >"$work/scan"
while IFS= read -r file; do
  [ "$file" = "$B/src/macho-runtime/fetch.sh" ] || scan "$file" >>"$work/scan"
done < <(find "$B/env.sh" "$B/Makefile" "$B/src" -type f \( -name '*.sh' -o -name Makefile -o -name '*.mk' \) | sort)

# Dynarmic is pinned to a commit without a tag: "C <url> <commit>".
url=$(sed -n 's/^url=\(https:[^ ]*\)$/\1/p' "$B/src/loader/cpu/dynarmic/build.sh")
pinned=$(sed -n 's/^pinned=\([0-9a-f]\{40\}\)$/\1/p' "$B/src/loader/cpu/dynarmic/build.sh")
if [ -n "$url" ] && [ -n "$pinned" ]; then
  echo "C $url $pinned" >>"$work/scan"
else
  echo "E src/loader/cpu/dynarmic/build.sh: no url= or pinned= line" >>"$work/scan"
fi

while read -r kind rest; do
  [ "$kind" != E ] || fail "$rest"
done <"$work/scan"

awk '$1 == "D" && !seen[$0]++ { print $2, $3 }' "$work/scan" >"$work/downloads"
awk '$1 == "G" && !seen[$0]++ { print $2, $3, $4 }' "$work/scan" >"$work/refs"
awk '$1 == "C" { print $2, $3 }' "$work/scan" >"$work/commits"
[ -s "$work/downloads" ] || fail "no download found in the build scripts"
[ -s "$work/refs" ] || fail "no Git repository found in the build scripts"

# A literal URL, up to its first variable, must be the start of a checked one.
awk '$1 == "D" { print $3 } $1 == "G" || $1 == "C" { print $2 }' "$work/scan" >"$work/urls"
while read -r kind file url; do
  [ "$kind" = U ] || continue
  prefix=${url%%\$*}
  awk -v p="$prefix" 'index($0, p) == 1 { found = 1 } END { exit !found }' "$work/urls" &&
    [[ $prefix == *://*/* ]] || fail "$file: URL that is not checked: $url"
done <"$work/scan"

# retry <command>...: up to three attempts.
retry() {
  "$@" && return
  sleep 5
  "$@" && return
  sleep 15
  "$@"
}
get() { curl -fsSL --connect-timeout 30 --speed-limit 1000 --speed-time 60 "$@"; }

# check_download <number> <sha256> <url>: print the result.
check_download() {
  local n=$1 sum=$2 url=$3 got
  if [[ ! $sum =~ ^[0-9a-f]{64}$ || $url != https://* ]]; then
    echo "FAIL: cannot read the pin: SHA-256 '$sum', URL '$url'"
    return
  fi
  case $url in
    https://archives.boost.io/*)
      if retry get --head -o /dev/null "$url"; then echo "ok: $url (not downloaded)"; else echo "FAIL: cannot request $url"; fi
      return
      ;;
  esac
  if ! retry get -o "$work/file-$n" "$url"; then
    echo "FAIL: cannot download $url"
  elif got=$(sha256_of "$work/file-$n"); [ "$got" != "$sum" ]; then
    echo "FAIL: SHA-256 of $url is $got, expected $sum"
  else
    echo "ok: $url"
  fi
  rm -f "$work/file-$n"
}

# worker <k>: check every PARALLEL-th download, from the k-th on.
worker() {
  local n=0 sum url
  while read -r sum url; do
    [ $((n % PARALLEL)) != "$1" ] || check_download $n "$sum" "$url" >"$work/result-$n" </dev/null
    n=$((n + 1))
  done <"$work/downloads"
}
for ((k = 0; k < PARALLEL; k++)); do worker $k & done
wait

downloads=$(($(wc -l <"$work/downloads")))
for ((n = 0; n < downloads; n++)); do
  result=$(cat "$work/result-$n" 2>/dev/null)
  case $result in
    "ok: "*) echo "$result" ;;
    *) fail "${result#FAIL: }" ;;
  esac
done

refs=0
while read -r url ref commit <&3; do
  refs=$((refs + 1))
  if [ "$ref" = HEAD ]; then set -- HEAD; else set -- "refs/heads/$ref" "refs/tags/$ref" "refs/tags/$ref^{}"; fi
  if ! retry git ls-remote "$url" "$@" >"$work/remote"; then
    fail "cannot list $url"
    continue
  fi
  # The last line is the peeled commit of an annotated tag.
  have=$(awk 'END { print $1 }' "$work/remote")
  if [ -z "$have" ]; then
    fail "$url has no branch or tag $ref"
  elif [ "$commit" != - ] && [ "$have" != "$commit" ]; then
    fail "$ref of $url is commit $have, expected $commit"
  else
    echo "ok: $url $ref"
  fi
done 3<"$work/refs"

# git ls-remote cannot ask for a commit: fetch it without its files.
commits=0
git init -q --bare "$work/commit.git"
while read -r url commit <&3; do
  commits=$((commits + 1))
  if retry git -C "$work/commit.git" fetch -q --depth 1 --filter=tree:0 "$url" "$commit"; then
    echo "ok: $url $commit"
  else
    fail "cannot fetch commit $commit of $url"
  fi
done 3<"$work/commits"

echo "check-downloads: $downloads URLs, $refs Git refs and $commits Git commits checked"
exit $failed
