# Shell functions of fetch.sh and apple-roots/update-certs.sh, read with ".".
# The caller sets here (this directory), name (for messages and the
# checksum tool) and upper (the prefix of the <UPPER>_SOURCE variable).

fail() {
  echo "$name: $*" 1>&2
  exit 1
}

# Builds the checksum tool of common/tools/ and prints its path.
build_shasum() {
  sh "$here/../../tools/build-shasum.sh" "$here/download" "$name"
}

file_sha256() {
  if [ -n "${OWN_SHASUM:-}" ] && [ "$OWN_SHASUM" != 0 ]; then
    "$(build_shasum)" "$1" | cut -d ' ' -f 1
  elif command -v sha256sum >/dev/null 2>&1; then
    sha256sum "$1" | cut -d ' ' -f 1
  elif command -v shasum >/dev/null 2>&1; then
    shasum -a 256 "$1" | cut -d ' ' -f 1
  elif command -v sha256 >/dev/null 2>&1; then
    sha256 -q "$1"
  else
    "$(build_shasum)" "$1" | cut -d ' ' -f 1
  fi
}

has_download_tool() {
  command -v curl >/dev/null 2>&1 || command -v wget >/dev/null 2>&1 ||
    command -v fetch >/dev/null 2>&1 || command -v ftp >/dev/null 2>&1
}

# get <url> <file> [<what else to do>]: downloads with the first tool that
# exists. The third argument is for the message if there is none.
get() {
  if command -v curl >/dev/null 2>&1; then
    curl -fsSL -o "$2" "$1"
  elif command -v wget >/dev/null 2>&1; then
    wget -q -O "$2" "$1"
  elif command -v fetch >/dev/null 2>&1; then
    fetch -q -o "$2" "$1"
  elif command -v ftp >/dev/null 2>&1; then
    ftp -o "$2" "$1"
  else
    fail "none of curl, wget, fetch and ftp found; download $1" \
         "and ${3:-set ${upper}_SOURCE (see the README)}"
  fi
}
