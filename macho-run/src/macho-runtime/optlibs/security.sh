# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# Security again, with the evaluation of corefoundation/security-verify.c and the libcrypto of LibreSSL inside. It
# exports the Sec and kSec symbols only and replaces the Security of build.sh when it is complete. The file
# security-runtime in the runtime directory tells that it is this one. S and SEC_OBJS are those of build.sh.
. "$OPTD/libressl.sh"
SEC_B=$OPTB/security
mkdir -p "$SEC_B"
run clang $CF -Werror -fvisibility=hidden -fconstant-cfstrings -I"$S/include" -I"$SSL_P/usr/include" \
  -c "$B/src/macho-runtime/corefoundation/security-verify.c" -o "$SEC_B/security-verify.o"
SDKROOT=$SDK run "$LD" -arch "$MACHO_RUN_ARCH" -dylib \
  -install_name /System/Library/Frameworks/Security.framework/Versions/A/Security -current_version 1 -compatibility_version 1 \
  $MACHO_RUN_LD_MIN "$MACHO_RUN_VER" $MACHO_RUN_LD_SDK -syslibroot "$SDK" -dead_strip -dead_strip_dylibs \
  "${SEC_OBJS[@]}" "$SEC_B/security-verify.o" "$SSL_P/usr/lib/libcrypto.a" "$O/CoreFoundation" "$O/libhelpers.a" -lSystem \
  -exported_symbol '_Sec*' -exported_symbol '_kSec*' -o "$SEC_B/Security" 2>&1 | grep -v "directory not found for option '-F" || true
[ -f "$SEC_B/Security" ] || opt_die "cannot link Security"
ln -sf "$O/CoreFoundation" "$SEC_B/CoreFoundation" # opt_check_imports reads it next to the file
opt_check_imports Security "$SEC_B"
touch "$O/security-runtime"
mv "$SEC_B/Security" "$O/Security"
