#!/bin/sh
#
# Downloads and unpacks Mbed TLS with fetch.sh. Run by tls-check.sh, which has
# the variables, under a lock.
#
# Usage: fetch-mbedtls.sh <directory for the source> <directory for files>
#
# After a download that failed, an automatic one is not tried again for 15
# minutes: without a network that answers, every build would wait for its time
# limit. An archive that is there already and MBEDTLS_SOURCE need no download,
# and ENABLE_MBEDTLS=1 tries again at once.

source=$1
dir=$2
common=$TLS_ROOT/common
thirdParty=$common/formats/third_party
# The time of the last attempt that failed, and what it was for.
record=$TLS_OBJ/mbedtls-download-failed
key=$(printf '%s\n' "$TLS_DOWNLOAD" |
  cat - "$thirdParty/mbedtls/mbedtls.version" | cksum | tr ' ' -)
now=$(date +%s)
reason=

if [ "$TLS_ENABLE_MBEDTLS" != 1 ] &&
   read -r last which 2>/dev/null < "$record" && [ "$which" = "$key" ]; then
  minutes=$(((now - last) / 60))
  # Not with a time in the future: the clock was wrong.
  if [ "$minutes" -ge 0 ] && [ "$minutes" -lt 15 ]; then
    reason="the last download failed $minutes minutes ago, the next attempt is \
15 minutes after it (ENABLE_MBEDTLS=1 tries at once)"
  fi
fi

# With a limit of its own: a connection that hangs.
NO_DOWNLOAD=$reason MBEDTLS_SOURCE=$TLS_SOURCE MAKE=$TLS_MAKE \
  sh "$common/time-limit.sh" "$TLS_DOWNLOAD_SECONDS" "$dir" \
  sh "$thirdParty/fetch.sh" mbedtls "$TLS_DOWNLOAD" \
  "$source" 2> "$dir/fetch.log"
status=$?
cat "$dir/fetch.log" 1>&2

if [ $status = 0 ]; then
  rm -f "$record"
elif grep -q '^mbedtls: downloading ' "$dir/fetch.log" &&
     ! grep -q '^mbedtls: SHA-256 of ' "$dir/fetch.log"; then
  echo "$now $key" > "$record"
fi

exit $status
