# Sourced by build.sh unless LIBCXX=0: build libc++ and libc++abi of llvm-project (see libcxx_version) against the C
# library of the emulator, as /usr/lib/libc++abi.dylib and /usr/lib/libc++.1.dylib (which re-exports libc++abi, as
# on Apple platforms). It uses the variables and functions of build.sh: O, CF, LIBCXX_SRC, LU, par, wait_jobs,
# dylib_link, run, clang++.
step "libc++ and libc++abi"
LC=$LIBCXX_SRC/libcxx
LA=$LIBCXX_SRC/libcxxabi
CX=$O/libcxx
rm -rf "$CX"
mkdir -p "$CX/config" "$CX/obj" "$CX/aobj"
# What cmake would generate from libcxx/include/__config_site.in; the values are those of the SDK's libc++ (the
# libc++ of Xcode) but for the vendor availability annotations (not needed for the library itself).
cat >"$CX/config/__config_site" <<'SITE'
#ifndef _LIBCPP___CONFIG_SITE
#define _LIBCPP___CONFIG_SITE
#define _LIBCPP_ABI_VERSION 1
#define _LIBCPP_ABI_NAMESPACE __1
#define _LIBCPP_ABI_FORCE_ITANIUM 0
#define _LIBCPP_ABI_FORCE_MICROSOFT 0
#define _LIBCPP_HAS_THREADS 1
#define _LIBCPP_HAS_MONOTONIC_CLOCK 1
#define _LIBCPP_HAS_TERMINAL 1
#define _LIBCPP_HAS_MUSL_LIBC 0
#define _LIBCPP_HAS_THREAD_API_PTHREAD 1
#define _LIBCPP_HAS_THREAD_API_EXTERNAL 0
#define _LIBCPP_HAS_THREAD_API_WIN32 0
#define _LIBCPP_HAS_THREAD_API_C11 0
#define _LIBCPP_HAS_VENDOR_AVAILABILITY_ANNOTATIONS 0
#define _LIBCPP_HAS_FILESYSTEM 1
#define _LIBCPP_HAS_RANDOM_DEVICE 1
#define _LIBCPP_HAS_LOCALIZATION 1
#define _LIBCPP_HAS_UNICODE 1
#define _LIBCPP_HAS_WIDE_CHARACTERS 1
#define _LIBCPP_HAS_TIME_ZONE_DATABASE 0
#define _LIBCPP_INSTRUMENTED_WITH_ASAN 0
#define _LIBCPP_PSTL_BACKEND_SERIAL
#define _LIBCPP_LIBC_PICOLIBC 0
#define _LIBCPP_LIBC_NEWLIB 0
#define _LIBCPP_LIBC_LLVM_LIBC 0
#define _LIBCPP_HARDENING_MODE_DEFAULT _LIBCPP_HARDENING_MODE_NONE
#define _LIBCPP_ASSERTION_SEMANTIC_DEFAULT _LIBCPP_ASSERTION_SEMANTIC_IGNORE
#endif
SITE
# Until LLVM 19, what is off is not defined, and there are HAS_NO macros.
if grep -q _LIBCPP_HAS_NO_THREADS "$LC/include/__config_site.in"; then
  cat >"$CX/config/__config_site" <<'SITE'
#ifndef _LIBCPP___CONFIG_SITE
#define _LIBCPP___CONFIG_SITE
#define _LIBCPP_ABI_VERSION 1
#define _LIBCPP_ABI_NAMESPACE __1
#define _LIBCPP_HAS_THREAD_API_PTHREAD 1
#define _LIBCPP_HAS_NO_VENDOR_AVAILABILITY_ANNOTATIONS
#define _LIBCPP_HAS_NO_TIME_ZONE_DATABASE
#define _LIBCPP_PSTL_BACKEND_SERIAL
#define _LIBCPP_PSTL_CPU_BACKEND_SERIAL
#define _LIBCPP_HARDENING_MODE_DEFAULT _LIBCPP_HARDENING_MODE_NONE
#endif
SITE
fi
cp "$LC/vendor/llvm/default_assertion_handler.in" "$CX/config/__assertion_handler"
# The SDKs of old deployment targets do not declare aligned_alloc, which the runtime's C library has (libc++ uses it
# for aligned operator new). The MacOSX10.12 SDK's sys/_types/_mbstate_t.h, which libc++ includes first, needs
# __darwin_mbstate_t from sys/_types.h.
cat >"$CX/config/mrun-compat.h" <<'COMPAT'
#include <sys/_types.h>
#ifdef __cplusplus
#include <stddef.h>
extern "C" void* aligned_alloc(size_t, size_t);
#endif
COMPAT
CXXSTD=c++26
# With C++20 and later, math.h of the SDK 27 leaves INFINITY to float.h. Clang 19 to 21 define it there only without
# __STRICT_ANSI__, older versions not at all. Clang 16 calls the newest standard gnu++2b.
has_infinity() {
  printf '#include <math.h>\nfloat f = INFINITY;\n' | command clang++ $CF -std=$CXXSTD -nostdinc++ -x c++ -fsyntax-only - 2>/dev/null
}
if ! has_infinity; then
  CXXSTD=gnu++26
  if ! has_infinity; then
    command clang++ -std=$CXXSTD -x c++ -fsyntax-only /dev/null 2>/dev/null || CXXSTD=gnu++2b
    has_infinity || CXXSTD="$CXXSTD -DINFINITY=HUGE_VALF"
  fi
fi
# -w: the warnings of libc++ itself are not ours to fix.
CXXF="$CF -w -std=$CXXSTD -nostdinc++ -fexceptions -frtti -fvisibility=hidden -fvisibility-inlines-hidden -fsized-deallocation -faligned-allocation"
if [ "$MACHO_RUN_ARCH" = armv7k ]; then # libunwind of armv7k has no compact unwind
  CXXF="$CXXF $(dwarf_unwind)"
  # Otherwise ld64 drops the DWARF tables of the functions that also have compact unwind info.
  case $(dwarf_unwind) in *=always) export DYLIB_LD_EXTRA=-keep_dwarf_unwind ;; esac
fi
CXXF="$CXXF -include $CX/config/mrun-compat.h -isystem $CX/config -isystem $LC/include -I$LA/include -I$LU/include -I$LC/src -I$LA/src -I$LIBCXX_SRC/libc -DLIBC_NAMESPACE=__llvm_libc_common_utils"
# libc++ needs clock_gettime, openat and O_CLOEXEC in the C headers, which old iPhoneOS SDKs such as 4.2 lack. The armv6
# SDK (iOS 4.2) never has them: the headers of a newer SDK with armv7 serve, and the functions that the
# 4.2 libSystem stub lacks are looked up by name when the dylib is loaded (flat namespace): the runtime's own libSystem
# has them. Without a suitable SDK there is no libc++; libc++.skipped tells build-all.sh not to try again.
HSYS=$SDK
if [ "$MACHO_RUN_ARCH" = armv6 ]; then
  HSDK=$(python3 "$B/src/macho-runtime/tools/find-sdk.py" "$MACHO_RUN_SDK_DIR" iPhoneOS armv7) && HSYS=${HSDK%%$'\t'*}
fi
if ! grep -qs CLOCK_REALTIME "$HSYS/usr/include/time.h" "$HSYS/usr/include/_time.h"; then # _time.h: SDKs 26 and later
  echo "build.sh: no libc++ for $MACHO_RUN_ARCH: the C headers of $(basename "$HSYS") are too old for it, add a newer iPhoneOS SDK (LIBCXX=0 hides this note)" >&2
  : > "$O/libc++.skipped"
  return 0
fi
if [ "$MACHO_RUN_ARCH" = armv6 ]; then
  CXXF="$CXXF -isysroot $HSYS"
  export DYLIB_LD_EXTRA="-undefined suppress -flat_namespace"
elif ! grep -rqsw _utimensat "$SDK/usr/lib/"libSystem.B.* "$SDK/usr/lib/system"; then
  # libc++ calls utimensat where the headers have UTIME_OMIT. An SDK for iOS 10 with newer headers has only the macro.
  printf '#include <sys/stat.h>\n#undef UTIME_OMIT\n' >>"$CX/config/mrun-compat.h"
fi
CXXF="$CXXF -D_LIBCPP_BUILDING_LIBRARY -D_LIBCPP_REMOVE_TRANSITIVE_INCLUDES -D_LIBCPP_HAS_THREAD_API_PTHREAD=1"
# libc++: every file of libcxx/src that applies to Apple platforms. new.cpp is in libc++abi (stdlib_new_delete.cpp).
# The tz files of LLVM 18 belong to the time zone database, which is off.
cxx_sources="$(cd "$LC/src" && ls *.cpp filesystem/*.cpp ryu/*.cpp | grep -vE '^(new|tz|tzdb|tzdb_list)\.cpp$')"
for f in $cxx_sources; do
  o=$CX/obj/$(echo "${f%.cpp}" | tr / _).o
  par clang++ $CXXF -DLIBCXX_BUILDING_LIBCXXABI -c "$LC/src/$f" -o "$o"
done
# libc++abi: no cxa_thread_atexit.cpp on Apple platforms, and the exceptions are enabled.
abi_sources="cxa_aux_runtime cxa_default_handlers cxa_demangle cxa_exception_storage cxa_guard cxa_handlers cxa_vector
cxa_virtual stdlib_exception stdlib_stdexcept stdlib_typeinfo abort_message fallback_malloc private_typeinfo
stdlib_new_delete cxa_exception cxa_personality"
for f in $abi_sources; do
  par clang++ $CXXF -D_LIBCXXABI_BUILDING_LIBRARY -c "$LA/src/$f.cpp" -o "$CX/aobj/$f.o"
done
par clang $CF -w -fvisibility=hidden -c "$B/src/macho-runtime/libcxx/aligned-alloc.c" -o "$CX/aobj/aligned-alloc.o"
wait_jobs
# libhelpers.a: the compiler helpers (__umodsi3, __divdi3, ...) that 32-bit code calls and libSystem of the emulator lacks.
dylib_link libc++abi.dylib "$CX"/aobj/*.o "$O/libhelpers.a"
dylib_link libc++.1.dylib "$CX"/obj/*.o "$O/libhelpers.a" -reexport_library "$O/libc++abi.dylib"
