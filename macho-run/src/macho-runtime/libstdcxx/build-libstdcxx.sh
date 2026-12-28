# Sourced by build.sh for armv6 instead of build-libcxx.sh, unless LIBCXX=0: iOS before 5.0 has no libc++. Builds the
# libstdc++ 4.2.1 of iOS as /usr/lib/libstdc++.6.dylib. The sources are Apple's, downloaded into TMPDIR:
# - libstdcxx-104.1, the library without its support for exceptions and RTTI (libsupc++)
# - the files of libstdcxx-39 that are listed in libstdcxx-39.sha256: libsupc++ and the demangler
# It uses the variables and functions of build.sh: O, CF, TMPDIR, par, wait_jobs, dylib_link, run, fetch_archive,
# install_dir, clang++.
step "libstdc++"
CXV=104.1
CXSUM=64e02a77becde4e6e7d5b3dfbfe062935981d6028c890664b49a04dd47221dd4
CXSRC=$TMPDIR/libstdcxx-$CXV
if [ ! -f "$CXSRC/src/locale.cc" ]; then
  fetch_archive "$CXSRC.tar.gz" "$CXSUM" \
    "https://github.com/apple-oss-distributions/libstdcxx/archive/refs/tags/libstdcxx-$CXV.tar.gz" || {
    echo "build.sh: cannot fetch libstdcxx-$CXV.tar.gz" >&2
    exit 1
  }
  cxtmp=$(mktemp -d "$CXSRC.XXXXXX")
  tar -xzf "$CXSRC.tar.gz" -C "$cxtmp" --strip-components=1
  install_dir "$cxtmp" "$CXSRC" src/locale.cc
fi
# Only the listed files: the complete archive has all of GCC 4.0 and 4.2.
SUPV=39
SUPSRC=$TMPDIR/libstdcxx-$SUPV
if [ ! -f "$SUPSRC/COPYING" ]; then
  cxtmp=$(mktemp -d "$SUPSRC.XXXXXX")
  while read -r sum f; do
    mkdir -p "$cxtmp/$(dirname "$f")"
    par fetch_archive "$cxtmp/$f" "$sum" "https://raw.githubusercontent.com/apple-oss-distributions/libstdcxx/libstdcxx-$SUPV/libstdcxx/${f//+/%2B}"
  done <"$B/src/macho-runtime/libstdcxx/libstdcxx-39.sha256"
  wait_jobs
  install_dir "$cxtmp" "$SUPSRC" COPYING
fi
CX=$O/libstdcxx
rm -rf "$CX"
mkdir -p "$CX/supc++/bits" "$CX/obj"
cp "$SUPSRC"/libstdc++-v3/libsupc++/* "$SUPSRC"/libiberty/* "$SUPSRC"/include/* "$SUPSRC/gcc/unwind-pe.h" "$CX/supc++/"
cp "$SUPSRC/gcc/unwind-generic.h" "$CX/supc++/unwind.h"
cp "$SUPSRC/libstdc++-v3/config/cpu/generic/cxxabi_tweaks.h" "$CX/supc++/bits/"
# Clang declares __cxa_call_terminate itself, with void*.
awk '/^__cxa_call_terminate\(_Unwind_Exception\* ue_header\)$/ { sub(/_Unwind_Exception\* ue_header/, "void* v"); f = 1 }
  { print }
  f && /^{/ { print "  _Unwind_Exception* ue_header = static_cast<_Unwind_Exception*>(v);"; f = 0; n++ }
  END { exit n != 1 }' "$SUPSRC/libstdc++-v3/libsupc++/eh_call.cc" >"$CX/supc++/eh_call.cc" || {
  echo "build.sh: cannot change eh_call.cc of libstdcxx-$SUPV" >&2
  exit 1
}
# Without the DTrace probes of bits/os_defines.h: for their symbols ld64 needs libdtrace.
awk '/^#ifdef CXA_RUNTIME_CXA_EXCEPTION_/ { $0 = "#if 0"; n++ }
  { print }
  END { exit n != 2 }' "$SUPSRC/libstdc++-v3/libsupc++/eh_throw.cc" >"$CX/supc++/eh_throw.cc" || {
  echo "build.sh: cannot change eh_throw.cc of libstdcxx-$SUPV" >&2
  exit 1
}
# -w: the warnings of libstdc++ itself are not ours to fix.
CXXF="$CF -w -std=gnu++98 -nostdinc++ -DBUILDING_LIBSTDCXX -D_GLIBCXX_SJLJ_EXCEPTIONS -D_GNU_SOURCE"
CXXI="-I$CXSRC/include/c++/4.2.1 -I$CXSRC/include/c++/4.2.1/backward"
for f in "$CXSRC"/src/*.cc; do
  n=$(basename "$f" .cc)
  # 104.1 has some files of libsupc++, which need the rest of it.
  case $n in del_* | new_* | eh_* | tinfo*) continue ;; esac
  par clang++ $CXXF -fno-implicit-templates $CXXI -idirafter "$CX/supc++" -c "$f" -o "$CX/obj/$n.o"
done
for f in "$CX"/supc++/*.cc; do
  par clang++ $CXXF -I"$CX/supc++" $CXXI -c "$f" -o "$CX/obj/supc++-$(basename "$f" .cc).o"
done
par clang $CF -w -std=gnu89 -DIN_GLIBCPP_V3 -DHAVE_STDLIB_H -DHAVE_STRING_H -I"$CX/supc++" \
  -c "$CX/supc++/cp-demangle.c" -o "$CX/obj/supc++-demangle.o"
# -O0: with optimization, Clang inlines the functions of this file instead of emitting them.
par clang++ $CXXF -O0 $CXXI -c "$B/src/macho-runtime/libstdcxx/inline-functions.cc" -o "$CX/obj/inline-functions.o"
wait_jobs
# The symbols that the libstdc++ of iOS exports, but for eight that only GCC emits: instances of the concept checks and
# of a helper of bitmap_allocator, which are inline functions that no program imports.
grep '^_' "$CXSRC/exports/libstdcxx-iOS.exp" | grep -vE '19__function_requires|12_Ffit_finder' >"$CX/exports"
# libgcc_s has the unwinder on iOS. The loader takes it from libSystem of the runtime.
dylib_link libstdc++.6.dylib -exported_symbols_list "$CX/exports" -current_version 7.9 -compatibility_version 7 \
  "$CX"/obj/*.o "$O/libhelpers.a" -lgcc_s.1
