# Sourced by the scripts that download source archives into tmp/.
sha256_of() { (sha256sum "$1" 2>/dev/null || shasum -a 256 "$1") | cut -d' ' -f1; }

# fetch_archive <file> <sha256> <url>...: download <file> from the first URL that has it, unless it is there with this
# SHA-256. It is downloaded under a name of its own and renamed when the checksum is right, so that builds that run at
# the same time never see a partial file.
fetch_archive() {
  local f=$1 sum=$2 u t got
  shift 2
  [ -f "$f" ] && [ "$(sha256_of "$f")" = "$sum" ] && return 0
  t=$(mktemp "$f.XXXXXX") || return 1
  for u in "$@"; do
    echo "Fetching $u" >&2
    curl -fsSL -o "$t" "$u" || continue
    got=$(sha256_of "$t")
    if [ "$got" = "$sum" ]; then
      chmod 644 "$t" && mv -f "$t" "$f"
      return
    fi
    echo "build.sh: $u has the wrong checksum ($got)" >&2
  done
  rm -f "$t"
  return 1
}

# install_dir <directory> <destination> <file>: rename a complete directory, which has <file>, to <destination>.
# Builds that run at the same time may do this too: a complete destination is never removed.
install_dir() {
  chmod 755 "$1"
  # A destination without <file> is left over from an interrupted extraction.
  if [ -d "$2" ] && [ ! -f "$2/$3" ]; then rm -rf "$2"; fi
  [ -d "$2" ] || mv "$1" "$2" 2>/dev/null || true
  rm -rf "$1" "$2/${1##*/}" # mv into a destination that appeared meanwhile
  [ -f "$2/$3" ]
}
