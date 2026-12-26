# The build tool of the legacy targets: writes what it gets into a log.
printf 'args=%s action=%s flag=%s setting=%s\n' "$*" "$ACTION" "$MY_FLAG" "${MY_SETTING-unset}" >> ../tool.log
[ "$1" != fail ]
