#!/usr/bin/env bash
# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# Build crt1.o, libc.a and libhelpers.a with Clang into build/macho-runtime/<variant>.
# libhelpers.a holds the compiler helpers (__udivsi3, __divdi3, ...) built from
# compiler-rt. A GCC test replaces it with libgcc.
set -e
. "$(dirname "$0")/../../env.sh"
. "$B/src/macho-runtime/fetch.sh"
. "$B/src/macho-runtime/optlibs/optlib-names.sh"
# Stops before anything is built. CORE and OPTLIBS choose the optional libraries (optlib_selection).
optlib_selection
# A64: AArch64 code, as arm64 and arm64e (LP64, arm64e with signed pointers) and arm64_32 (ILP32, 32-bit pointers and a
# 32-bit Mach-O file).
# X64: x86_64 (LP64, the simulators and Mac Catalyst); it shares the 64-bit parts of the C library with arm64.
A64=0
case $MACHO_RUN_ARCH in arm64 | arm64e | arm64_32) A64=1 ;; esac
X64=0
[ "$MACHO_RUN_ARCH" = x86_64 ] && {
  X64=1
  A64=1
}
# I386: i386 for macOS (ILP32 like 32-bit ARM, but the 64-bit parts of the C library and libunwind like x86_64).
I386=0
[ "$MACHO_RUN_ARCH" = i386 ] && I386=1
[ -d "$SDK" ] || {
  echo "build.sh: put an SDK of $SDKP with $MACHO_RUN_ARCH into $MACHO_RUN_SDK_DIR" >&2
  exit 1
}
# The compiler helpers come from compiler-rt, the unwinder from libunwind, of the version of Clang (libc++: see
# libcxx_version).
llvm_sources
CR=$LLVM_SRC/compiler-rt/lib/builtins
export PATH=$CLANG_DIR:$PATH
[ -x "$LD" ] || ld64_build
O=$RT
. "$B/src/macho-runtime/config.sh"
CONFIG=$(runtime_config)
# Written again at the end: a runtime whose build failed counts as not built.
rm -f "$O.config" "$O.skipped"
rm -rf "$O"
mkdir -p "$O/obj" "$O/hobj"

# Print every compile, archive and link command before it runs.
clang() {
  echo "clang $*"
  command clang "$@"
}
clang++() {
  echo "clang++ $*"
  command clang++ "$@"
}

run() {
  echo "$*"
  "$@"
}

# Compile in parallel, one job per CPU. par starts a command in the background; wait_jobs waits for all
# and stops the build if one of them failed.
J=$(nproc 2>/dev/null || echo 4)
par() {
  while [ "$(jobs -rp | wc -l)" -ge "$J" ]; do
    wait -n || true
  done
  { "$@" || touch "$O/FAILED"; } &
}

wait_jobs() {
  wait
  [ ! -e "$O/FAILED" ] || {
    echo "build.sh: a compile step failed" >&2
    exit 1
  }
}

step() { echo "== $*"; }

# The objects of libc.a are first collected and then compiled by compile_objects, which stops before the first compile
# if two of them have the same name: the second one would silently replace the first.
JOB_OBJ=()
JOB_CMD=()
# cc_obj <object> <compiler> <arguments>...: queue the compile of $O/obj/<object>.
cc_obj() {
  local o=$1
  shift
  JOB_OBJ[${#JOB_OBJ[@]}]=$o
  JOB_CMD[${#JOB_CMD[@]}]=$(printf '%q ' "$@" -o "$O/obj/$o")
}
# reserve_obj <object>: the name of an object that is compiled later.
reserve_obj() {
  JOB_OBJ[${#JOB_OBJ[@]}]=$1
  JOB_CMD[${#JOB_CMD[@]}]=
}
compile_objects() {
  local dup c
  dup=$(printf '%s\n' "${JOB_OBJ[@]}" | sort | uniq -d | tr '\n' ' ')
  [ -z "$dup" ] || {
    echo "build.sh: two files give the same object: $dup" >&2
    exit 1
  }
  for c in "${JOB_CMD[@]}"; do
    [ -z "$c" ] || eval "par $c"
  done
}

echo "build.sh: $MACHO_RUN_ARCH${MACHO_RUN_LD_SDK:+ for $MACHO_RUN_PLATFORM}"
echo "  SDK     $SDK"
echo "  Clang   $CLANG_DIR/clang ($(command clang --version | head -1))"
echo "  ld64    $LD"
echo "  llvm    $LLVM_SRC"
[ "$LIBCXX_SRC" = "$LLVM_SRC" ] || echo "  libc++  $LIBCXX_SRC"
echo "  output  $O"
CF="-target ${MACHO_RUN_ARCH}-apple-${MACHO_RUN_OS}${MACHO_RUN_RT_IOS:-$MACHO_RUN_VER}${MACHO_RUN_TSUF} $MACHO_RUN_CPU -Wno-incompatible-sysroot -isysroot $SDK -O2 -g0 -Wall -fno-common"
CF="$CF $(clang_compat_flags | tr '\n' ' ')"
# No paths of the build machine in __FILE__ (assert messages).
CF="$CF -ffile-prefix-map=$B/= -ffile-prefix-map=$TMPDIR/="
# ld64 keeps no compact unwind info in a static executable: Clang has to emit the DWARF tables.
case $MACHO_RUN_ARCH in
  armv7k) CF="$CF -funwind-tables -femit-dwarf-unwind=always" ;;
  arm64 | arm64e | arm64_32 | x86_64 | i386) CF="$CF -funwind-tables $(dwarf_unwind)" ;;
esac
# The i386 programs of macOS also run on a Core Duo, which has SSE3 and no more. Clang's default for i386 macOS is
# newer and emits SSSE3 and SSE4.1.
[ $I386 = 1 ] && CF="$CF -march=yonah"
# The C of the C library goes into the section that a thread is never preempted in (macho-runtime/include/mrunlibc.h).
CL="$CF -I$B/src/macho-runtime/include -include $B/src/macho-runtime/include/mrunlibc.h"
# Start code, system calls and support code of the C library
CRT=crt1.S
SYS=sys.S
if [ "$MACHO_RUN_ARCH" = arm64 ] || [ "$MACHO_RUN_ARCH" = arm64e ]; then
  CRT=crt1-arm64.S
  SYS=sys-arm64.S
fi
if [ $X64 = 1 ]; then
  CRT=crt1-x86_64.S
  SYS=sys-x86_64.S
fi
if [ "$MACHO_RUN_ARCH" = arm64_32 ]; then
  CRT=crt1-arm64_32.S
  SYS=sys-arm64.S
fi # sys-arm64.S: the same calls, registers and setjmp
if [ $I386 = 1 ]; then
  CRT=crt1-i386.S
  SYS=sys-i386.S
fi
cc_obj "sys.o" clang $CF -c "$B/src/macho-runtime/syscalls/$SYS"
# -fexceptions: pthread_once notices an exception that leaves its initializer. Not on 32-bit ARM with SjLj exceptions,
# for which compiler-rt's personality routine of C does not work.
EXC=-fexceptions
case $MACHO_RUN_ARCH in armv6 | armv7 | armv7s) EXC= ;; esac
cc_obj "pthread-stubs.o" clang $CL -ffreestanding $EXC -c "$B/src/macho-runtime/libc/thread/pthread-stubs.c"
cc_obj "mach.o" clang $CL -ffreestanding -c "$B/src/macho-runtime/libc/mach/mach.c"
# The ordinary files of libc/, by directory: each gives the object of its name (without the directory), compiled with
# the same flags. Files with other flags have commands of their own below.
for f in \
  string/errno-strings string/string-extra string/string-chk string/wchar-string \
  stdio/stdio stdio/stdio-extra stdio/stdio-wide stdio/vformat stdio/scanf \
  stdlib/tsearch stdlib/wordexp stdlib/stdlib-random stdlib/stdlib-rand48 stdlib/stdlib-sort \
  stdlib/stdlib-misc stdlib/arc4random stdlib/getsubopt stdlib/strtod stdlib/quick-exit \
  malloc/malloc-zone malloc/malloc-extra malloc/malloc-type \
  locale/locale-variants locale/locale locale/ctype-locale locale/multibyte locale/collate locale/iconv \
  time/getdate time/time-zone time/strptime time/strftime \
  thread/thread-policy thread/posix-semaphore thread/ucontext thread/thread-file-stubs thread/dispatch-aliases \
  mach/host-info mach/mach-info mach/mach-semaphore mach/mach-vm-region mach/mach-ipc mach/mach-clock \
  mach/mach-vm-map mach/mach-msg-server \
  macho/backtrace macho/getsect-main macho/fat-arch macho/getsect-framework-swap \
  file/fnmatch file/mmap-direct file/file-fs file/attrlist file/copyfile file/xattr file/fstab file/glob \
  file/fts file/removefile file/rename-clone file/filesec file/acl \
  process/libproc process/process process/fork process/sysv-ipc process/daemon process/signal-xsi \
  process/process-query process/iopolicy \
  io/terminal io/pty io/kqueue io/readpassphrase io/aio \
  net/network-databases net/sockets net/interfaces net/netdb \
  user/passwd user/utmpx user/membership \
  log/syslog log/os-log log/asl \
  crypto/crypt-des crypto/corecrypto \
  system/sysctl system/direct-calls system/posix-support system/unsupported system/sandbox system/unsupported-posix \
  system/posix-misc system/conf system/libsystem-os system/bsd-compat system/old-unix; do
  cc_obj "${f##*/}.o" clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/$f.c"
done
cc_obj "file-info.o" clang $CL -ffreestanding -c "$B/src/macho-runtime/libc/file/file-info.c"
cc_obj "file-extra.o" clang $CL -ffreestanding -c "$B/src/macho-runtime/libc/file/file-extra.c"
cc_obj "ucontext-asm.o" clang $CF -c "$B/src/macho-runtime/libc/thread/ucontext.S"
cc_obj "blocks-rt.o" clang $CL -ffreestanding -c "$B/src/macho-runtime/blocks/blocks-rt.c"
cc_obj "signals.o" clang $CL -ffreestanding -c "$B/src/macho-runtime/libc/process/signals.c"
# Strings, search and sort, BSD helpers and the atomics of before C11
# (bsd/ holds files of FreeBSD and NetBSD, see libc/bsd/README.md)
BSD_CL="$CL -ffreestanding -fno-builtin -I$B/src/macho-runtime/libc/bsd/shim -include $B/src/macho-runtime/libc/bsd/shim/compat.h -DRBTEST"
for f in \
  thread/atomic-old string/wchar-case stdlib/float-digits locale/ctype-ascii bsd/a64l bsd/l64a bsd/strfmon \
  bsd/vis bsd/unvis bsd/fmtcheck stdlib/fparseln stdlib/hsearch bsd/lsearch bsd/insque bsd/remque bsd/rb \
  stdlib/psort bsd/radixsort stdio/err-warn bsd/setmode bsd/getbsize bsd/strtofflags user/uid-names \
  file/devname file/getwd stdlib/sranddev bsd/getcap bsd/inet_lnaof bsd/inet_makeaddr bsd/inet_netof \
  bsd/inet_network bsd/inet_net_ntop bsd/inet_net_pton; do
  o=${f##*/}
  case $f in bsd/*) o=bsd-$o ;; esac
  cc_obj "$o.o" clang $BSD_CL -c "$B/src/macho-runtime/libc/$f.c"
done
if [ -f "$SDK/usr/include/netinet/ip6.h" ]; then # not in the iPhoneOS 4.2 SDK
  for f in ip6opt rthdr; do # the IPv6 option and routing header calls, with the values of RFC 2292 for the old ones
    cc_obj "bsd-$f.o" clang $BSD_CL -D__APPLE_USE_RFC_2292 -c "$B/src/macho-runtime/libc/bsd/$f.c"
  done
fi
# Berkeley DB and ndbm (libc/db/README.md)
for f in "$B"/src/macho-runtime/libc/db/*/*.c; do
  o=${f##*/}
  cc_obj "db-${o%.c}.o" clang $CL -ffreestanding -fno-builtin -D__DBINTERFACE_PRIVATE -I"$B/src/macho-runtime/libc/db/include" \
    -I"$B/src/macho-runtime/libc/db/shim" -include "$B/src/macho-runtime/libc/db/shim/compat.h" -c "$f"
done
cc_obj "notify.o" clang $CL -ffreestanding -fno-builtin -fblocks -c "$B/src/macho-runtime/libc/log/notify.c"
cc_obj "xpc-reply.o" clang $CL -ffreestanding -fno-builtin -fblocks -c "$B/src/macho-runtime/libc/system/xpc-reply.c"
# libdispatch (swift-corelibs-libdispatch, dispatch/libdispatch, built for a generic Unix: see
# dispatch/mrun-platform.h). Not compiled with -include mrunlibc.h: libdispatch spins and calls
# blocks, so a thread may be preempted in it.
LD_SRC=$B/src/macho-runtime/dispatch
LDF="$CF -w -fblocks -fno-exceptions -include $LD_SRC/mrun-platform.h -I$LD_SRC -I$LD_SRC/include -I$LD_SRC/libdispatch -I$LD_SRC/libdispatch/private -I$LD_SRC/libdispatch/src"
for f in allocator apply benchmark data init introspection io object once queue semaphore source time transform voucher shims \
  event/event event/event_kevent event/workqueue shims/lock shims/yield; do
  cc_obj "dispatch-${f//\//-}.o" clang $LDF -c "$LD_SRC/libdispatch/src/$f.c"
done
cc_obj "dispatch-block.o" clang++ $LDF -std=c++11 -nostdinc++ -fno-rtti -c "$LD_SRC/libdispatch/src/block.cpp"
cc_obj "dispatch-kevent-local.o" clang $CF -c "$LD_SRC/kevent-local.c"
cc_obj "dispatch-objc-classes.o" clang $LDF -c "$LD_SRC/objc-classes.c"
cc_obj "dispatch-mach-stubs.o" clang $CF -c "$LD_SRC/mach-stubs.c"
# CommonCrypto computes on the caller's data only, so the scheduler may preempt it (no mrunlibc.h)
cc_obj "commoncrypto.o" clang $CF -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/crypto/commoncrypto.c"
cc_obj "sha.o" clang $CF -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/crypto/sha.c"
cc_obj "commoncryptor.o" clang $CF -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/crypto/commoncryptor.c"
# libm: musl's math and complex functions (libc/libm/musl, with the assembler files of musl replaced by C), the
# floating-point environment and the functions that only Darwin has. Not compiled with -include mrunlibc.h:
# the functions compute only and may be preempted.
LM=$B/src/macho-runtime/libc/libm
LMF="$CF -ffreestanding -fno-builtin -ffp-model=strict -fno-math-errno -I$LM/shim -I$LM/musl"
case $MACHO_RUN_ARCH in
  arm64 | arm64e | arm64_32) LM_ARCH=aarch64 ;;
  x86_64) LM_ARCH=x86_64 ;;
  *) LM_ARCH=none ;;
esac
for f in "$LM"/musl/*.c; do
  b=$(basename "$f" .c)
  [ -f "$LM/musl/$LM_ARCH/$b.c" ] && f=$LM/musl/$LM_ARCH/$b.c
  cc_obj "libm-$b.o" clang $LMF -w -include "$LM/shim/libm-defs.h" -c "$f"
done
cc_obj "libm-darwin.o" clang $LMF -c "$LM/darwin.c"
if [ "$MACHO_RUN_PLATFORM" = macos ] && [ $X64$I386 != 00 ]; then
  cc_obj "libm-legacy-bsd.o" clang $LMF -c "$LM/legacy-bsd.c"
  cc_obj "nlist.o" clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/macho/nlist.c"
fi
cc_obj "libm-fenv.o" clang $LMF -c "$LM/fenv.c"
# Regular expressions: musl's TRE (libc/regex/musl) with Darwin's interface. Like libm not compiled with
# -include mrunlibc.h: a match may take long and may be preempted.
RE=$B/src/macho-runtime/libc/regex
for f in musl/regcomp musl/regexec musl/tre-mem darwin; do
  cc_obj "regex-${f#musl/}.o" clang $CF -ffreestanding -fno-builtin -c "$RE/$f.c"
done
if [ "$MACHO_RUN_ARCH" = armv6 ]; then
  cc_obj "atomic8-armv6.o" clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/thread/atomic8-armv6.c"
else # the __atomic_* functions, one object each (libc/thread/atomic.c)
  for op in locks load store exchange compare_exchange; do
    cc_obj "atomic-$op.o" clang $CL -ffreestanding -fno-builtin -DOP_$op -DSIZE=0 \
      -c "$B/src/macho-runtime/libc/thread/atomic.c"
  done
  for op in load store exchange compare_exchange fetch_add fetch_sub fetch_and fetch_or fetch_xor; do
    for size in 1 2 4 8; do
      cc_obj "atomic-${op}_$size.o" clang $CL -ffreestanding -fno-builtin -DOP_$op -DSIZE=$size \
        -c "$B/src/macho-runtime/libc/thread/atomic.c"
    done
  done
fi
if [ "$MACHO_RUN_ARCH$MACHO_RUN_PLATFORM" = x86_64macos ] || [ "$MACHO_RUN_ARCH$MACHO_RUN_PLATFORM" = x86_64macabi ] || [ $I386 = 1 ]; then # SDK of macOS
  cc_obj "macos-x86_64.o" clang $CF -c "$B/src/macho-runtime/libc/arch/macos-x86_64.c"
  cc_obj "stat-legacy-x86_64.o" clang $CF -D_DARWIN_NO_64_BIT_INODE -c "$B/src/macho-runtime/libc/file/stat-legacy-x86_64.c"
fi
if [ $I386 = 1 ]; then
  cc_obj "macos-i386.o" clang $CF -c "$B/src/macho-runtime/libc/arch/macos-i386.c"
fi
if [ $A64 = 0 ] && [ $I386 = 0 ]; then # the C++ runtime is for the 32-bit ARM programs only
  cc_obj "cxx.o" clang $CL -ffreestanding -c "$B/src/macho-runtime/cxx/cxx.c"
fi
cc_obj "tlv.o" clang $CL -ffreestanding -c "$B/src/macho-runtime/tls/tlv.c"
cc_obj "cxx-libc64.o" clang $CL -w -ffreestanding -fno-builtin -c "$B/src/macho-runtime/cxx/cxx-libc64.c"
if [ $I386 = 1 ]; then
  cc_obj "tlv-asm.o" clang $CF -c "$B/src/macho-runtime/tls/tlv-i386.S"
elif [ $A64 = 1 ]; then
  if [ $X64 = 1 ]; then
    cc_obj "tlv-asm.o" clang $CF -c "$B/src/macho-runtime/tls/tlv-x86_64.S"
  else
    cc_obj "tlv-asm.o" clang $CF -c "$B/src/macho-runtime/tls/tlv-arm64.S"
  fi
else
  cc_obj "tlv-asm.o" clang $CF -c "$B/src/macho-runtime/tls/tlv-arm32.S"
fi
if [ $X64 = 1 ]; then # arm64, arm64e and arm64_32 have ___chkstk_darwin in sys-arm64.S
  cc_obj "chkstk.o" clang $CF -c "$B/src/macho-runtime/libc/arch/chkstk-x86_64.S"
fi
cc_obj "mod-init.o" clang $CL -ffreestanding -c "$B/src/macho-runtime/crt/mod-init.c"
cc_obj "dyld-images.o" clang $CL -ffreestanding -c "$B/src/macho-runtime/dyld/dyld-images.c"
cc_obj "dlfcn.o" clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/dyld/dlfcn.c"
cc_obj "dylib-libc.o" clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/dyld/dylib-libc.c"
cc_obj "crt-externs.o" clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/dyld/crt-externs.c"
cc_obj "mach-o-sections.o" clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/dyld/mach-o-sections.c"
LU=$LLVM_SRC/libunwind
# Unwinder (libunwind)
if [ "$MACHO_RUN_ARCH" = armv7k ]; then
  # armv7k uses DWARF exceptions. libunwind finds the tables through _dyld_find_unwind_sections (macho-runtime/unwind/dyld-unwind.c).
  # Its register save and restore code for ARM is for the EHABI only and is guarded by !__APPLE__: take it for Apple too.
  # The compact unwind code of libunwind has no 32 bit ARM variant, so the tables are DWARF only.
  mkdir -p "$O/unw"
  cp -r "$LU/src" "$O/unw/src"
  sed -i '/define _LIBUNWIND_SUPPORT_COMPACT_UNWIND 1/d' "$O/unw/src/config.h"
  LU_SRC=$O/unw/src
  python3 - "$LU_SRC/AddressSpace.hpp" <<'PY'
import re, sys
t = open(sys.argv[1]).read()
t = re.sub(r'\n[^\n]*compact_unwind_section[^;]*;', '', t)
open(sys.argv[1], 'w').write(t)
PY
  for f in UnwindRegistersSave UnwindRegistersRestore; do
    sed 's/defined(__arm__) && !defined(__APPLE__)/defined(__arm__)/' "$LU/src/$f.S" >"$O/unw/$f.S"
    cc_obj "unw-$f.o" clang $CF -I"$LU/src" -I"$LU/include" -c "$O/unw/$f.S"
  done
  UF="$CF -w -DNDEBUG -D_LIBUNWIND_IS_NATIVE_ONLY -D_LIBUNWIND_BUILD_ZERO_COST_APIS -fno-exceptions -fno-rtti -I$LU/include -I$LU_SRC"
  cc_obj "unw-level1.o" clang $UF -x c -c "$LU_SRC/UnwindLevel1.c"
  cc_obj "unw-gcc-ext.o" clang $UF -x c -c "$LU_SRC/UnwindLevel1-gcc-ext.c"
  cc_obj "unw-libunwind.o" clang++ $UF -std=c++11 -nostdinc++ -c "$LU_SRC/libunwind.cpp"
  cc_obj "dyld-unwind.o" clang $CF -ffreestanding -c "$B/src/macho-runtime/unwind/dyld-unwind.c"
  cc_obj "unwind-stubs.o" clang $CF -ffreestanding -c "$B/src/macho-runtime/unwind/unwind-stubs.c"
  cc_obj "gcc-personality.o" clang $CF -ffreestanding -c "$CR/gcc_personality_v0.c" -I"$LU/include"
elif [ $A64 = 1 ] || [ $I386 = 1 ]; then
  # arm64, arm64e, arm64_32, x86_64, i386: LLVM's libunwind (compact unwind and DWARF), for GCC's and Clang's C++ exceptions.
  mkdir -p "$O/unw"
  LU_SRC=$LU/src
  if [ "$MACHO_RUN_ARCH" = arm64_32 ]; then
    # With 32-bit pointers the unwind cursor is smaller than unw_cursor_t, and a native-only build wants
    # the two to be equal: accept a cursor that fits.
    cp -r "$LU/src" "$O/unw/src"
    LU_SRC=$O/unw/src
    sed -i 's/# define COMP_OP ==/# define COMP_OP <=/' "$LU_SRC/config.h"
    # Registers saved by the DWARF unwinder are 64 bit (x19-x28 hold long long and double too): read 8 bytes
    # for them, although a pointer has 4.
    sed -i 's/^#if __SIZEOF_POINTER__ == 8 || defined(__mips64)$/#if __SIZEOF_POINTER__ == 8 || defined(__mips64) || defined(__aarch64__)/' "$LU_SRC/AddressSpace.hpp"
    grep -q 'defined(__aarch64__)$' "$LU_SRC/AddressSpace.hpp"
    sed -i -e 's/^  static pint_t getSavedRegister(A &addressSpace/  static uint64_t getSavedRegister(A \&addressSpace/' \
      -e 's/^typename A::pint_t DwarfInstructions<A, R>::getSavedRegister(/uint64_t DwarfInstructions<A, R>::getSavedRegister(/' \
      -e 's/return (pint_t)addressSpace.getRegister(cfa + (pint_t)savedReg.value);/return (uint64_t)addressSpace.getRegister(cfa + (pint_t)savedReg.value);/' "$LU_SRC/DwarfInstructions.hpp"
    grep -q 'static uint64_t getSavedRegister' "$LU_SRC/DwarfInstructions.hpp"
  fi
  for f in UnwindRegistersSave UnwindRegistersRestore; do
    cc_obj "unw-$f.o" clang $CF -I"$LU_SRC" -I"$LU/include" -c "$LU_SRC/$f.S"
  done
  UF="$CF -w -DNDEBUG -D_LIBUNWIND_IS_NATIVE_ONLY -D_LIBUNWIND_BUILD_ZERO_COST_APIS -fno-exceptions -fno-rtti -I$LU/include -I$LU_SRC"
  cc_obj "unw-level1.o" clang $UF -x c -c "$LU_SRC/UnwindLevel1.c"
  cc_obj "unw-gcc-ext.o" clang $UF -x c -c "$LU_SRC/UnwindLevel1-gcc-ext.c"
  cc_obj "unw-libunwind.o" clang++ $UF -std=c++11 -nostdinc++ -c "$LU_SRC/libunwind.cpp"
  cc_obj "dyld-unwind64.o" clang $CF -ffreestanding -c "$B/src/macho-runtime/unwind/dyld-unwind64.c"
  cc_obj "unwind-stubs.o" clang $CF -ffreestanding -c "$B/src/macho-runtime/unwind/unwind-stubs.c"
  # The personality routine of C frames with cleanups (GCC and Clang -fexceptions), part of libSystem on Apple's side.
  cc_obj "gcc-personality.o" clang $CF -ffreestanding -c "$CR/gcc_personality_v0.c" -I"$LU/include"
else
  cc_obj "unwind-sjlj.o" clang $CF -marm -w -DNDEBUG -I"$B/src/macho-runtime/fake" -I"$LU/include" -I"$LU/src" -c "$LU/src/Unwind-sjlj.c"
fi
mkdir -p "$O/src"
step "C library (one unit per function)"
CTYPE_DEF=-D_EXTERNALIZE_CTYPE_INLINES_
[ "$MACHO_RUN_ARCH" = armv6 ] && CTYPE_DEF=-D_DONT_USE_CTYPE_INLINE_
UNIT_CL="$CL -ffreestanding -fno-builtin -D_FORTIFY_SOURCE=0 $CTYPE_DEF"
# tools/split-libc.py cuts these files into one unit per function, with libc-data.c as the unit libc_data. The order of
# the files is the order of their static functions and declarations in every unit.
LIBC=$B/src/macho-runtime/libc
units=$(python3 "$B/src/macho-runtime/tools/split-libc.py" "$O/src" "$LIBC/libc-shared.h" "$LIBC/libc-data.c" \
  "$LIBC/string/string.c" "$LIBC/malloc/malloc.c" "$LIBC/stdlib/stdlib.c" "$LIBC/stdlib/exit.c" \
  "$LIBC/stdlib/environ.c" "$LIBC/locale/ctype.c" "$LIBC/stdio/printf.c" "$LIBC/stdio/stdio-misc.c" \
  "$LIBC/system/startup.c" "$LIBC/time/clock.c")
for u in $units; do
  cc_obj "$u.o" clang $UNIT_CL -c "$O/src/$u.c"
done
# The functions of <string.h> with a file of their own (libc/string/). They use vectors: up to SSSE3 on x86_64 (every
# Intel Mac has it) and SSE3 on i386, AVX2 only after a check of the CPU on x86_64, NEON on ARM. No stack protector:
# fork, signal and thread start code calls memcpy and memmove.
STR_CL="$UNIT_CL -O3 -fno-stack-protector"
if [ $X64 = 1 ] || [ $I386 = 1 ]; then STR_CL="$STR_CL -mno-avx"; fi
for f in mrun_memmove memcpy memmove memset memcmp bcmp memchr memmem memset_pattern4 memset_pattern8 memset_pattern16 \
  strlen strnlen strcpy strncpy stpcpy strcmp strncmp strchr strrchr strstr; do
  cc_obj "$f.o" clang $STR_CL -c "$LIBC/string/$f.c"
done
[ $X64 = 1 ] && cc_obj "cpu-x86_64.o" clang $STR_CL -c "$LIBC/string/cpu-x86_64.c"
[ $I386 = 1 ] && reserve_obj variants.o
step "Compiling crt1.o and the objects of libc.a"
compile_objects
par clang $CF -c "$B/src/macho-runtime/crt/$CRT" -o "$O/crt1.o"
par clang $CF -DRAW_EXIT -c "$B/src/macho-runtime/crt/$CRT" -o "$O/crt1-raw.o"
# The heap with its checks and test hooks, which the self tests link in front of libc.a.
mkdir -p "$O/heapcheck"
for u in malloc calloc free malloc_zone_statistics mrun_heap_fork mrun_heap_after_fork libc_data; do
  par clang $UNIT_CL -DHEAP_CHECK -c "$O/src/$u.c" -o "$O/heapcheck/$u.o"
done
wait_jobs
# Under their locks the __atomic_* functions call nothing else (libc/thread/atomic.c).
if [ "$MACHO_RUN_ARCH" != armv6 ]; then
  for op in load store exchange compare_exchange; do
    calls=$(llvm-nm -u "$O/obj/atomic-$op.o" | awk '{ print $NF }' | grep -vxE '_mrun_(lock|unlock|atomic_locks)' || true)
    [ -z "$calls" ] || { echo "build.sh: atomic-$op.o must not refer to" $calls >&2; exit 1; }
  done
fi
if [ $I386 = 1 ]; then
  # The variant names of the functions ($UNIX2003 and the like) that the C library does not define itself.
  llvm-nm -m -g "$O"/obj/*.o >"$O/src/variants.nm"
  run python3 "$B/src/macho-runtime/tools/symbol-variants.py" "$SDK" i386 "$O/src/variants.nm" "$O/src/variants.S"
  run clang $CF -c "$O/src/variants.S" -o "$O/obj/variants.o"
fi
echo "llvm-ar rcs $O/libc.a $O/obj/*.o"
rm -f "$O/libc.a"
llvm-ar rcs "$O/libc.a" "$O"/obj/*.o
step "Compiler helpers (compiler-rt builtins)"
# compiler-rt: every generic C file that compiles for this target. A file that does not compile is left
# out; its messages stay in hobj/<name>.err.
helper_cc() {
  local b=$1
  shift
  if clang "$@" 2>"$O/hobj/$b.err"; then
    rm -f "$O/hobj/$b.err"
  fi
}
SKIP=" atomic emutls eprintf gcc_personality_v0 clear_cache enable_execute_stack os_version_check cpu_model trampoline_setup apple_versioning "
for f in "$CR"/*.c; do
  b=$(basename "$f" .c)
  case "$SKIP" in *" $b "*) continue ;; esac
  case "$b" in *tf* | *ppc* | *x86* | *f80* | *xf* | *ti3* | *float128*)
    # x86_64 has long double (x87) and __int128: their helpers are generic C files. arm64 has __int128 too
    # (__divti3 and the like, which libc++ and Xcode's clang import).
    if [ $X64 = 1 ] || [ $I386 = 1 ]; then
      case "$b" in
        *tf* | *ppc* | *float128* | *f80*) continue ;;
      esac
    elif [ $A64 = 1 ]; then
      case "$b" in
        *ti3*) ;;
        *) continue ;;
      esac
    else
      continue
    fi
    ;;
  esac
  par helper_cc "$b" $CF -ffreestanding -fno-builtin -I"$CR" -c "$f" -o "$O/hobj/$b.o"
done
if [ $X64 = 1 ]; then # the assembler helpers of x86_64 (long double conversions)
  for f in "$CR"/x86_64/*.S; do
    b=x86_64-$(basename "$f" .S)
    case "$b" in *chkstk*) continue ;; esac
    par helper_cc "$b" $CF -I"$CR" -c "$f" -o "$O/hobj/$b.o"
  done
fi
wait_jobs
n=$(ls "$O"/hobj/*.o | wc -l)
skipped=$(for e in "$O"/hobj/*.err; do
  [ -e "$e" ] && basename "$e" .err
done | tr '\n' ' ')
echo "llvm-ar rcs $O/libhelpers.a $O/hobj/*.o"
rm -f "$O/libhelpers.a"
llvm-ar rcs "$O/libhelpers.a" "$O"/hobj/*.o
echo "  libhelpers.a: $n objects; not for this target: $skipped"
# The __int128 helpers that programs import from libSystem: division and the conversions from and to float and double.
INT128="-u ___udivti3 -u ___divti3 -u ___umodti3 -u ___modti3 -u ___floattidf -u ___floatuntidf -u ___floattisf
  -u ___floatuntisf -u ___fixdfti -u ___fixunsdfti -u ___fixsfti -u ___fixunssfti"
step "libsystem (the C library as the image that stands in for libSystem)"
# The functions of dyld/interposable.c: libc-interposable.a is libc.a with their definitions renamed to
# mrun_real_<name> and with interposable.o, which defines <name>. The units of the split among them (the heap), memcpy,
# memmove, memset and mrun_aligned also call each other under the new names, as libsystem_malloc does not reach a
# replacement itself. libc.a stays as it is for static programs.
rm -rf "$O/iobj" && mkdir -p "$O/iobj"
cp "$O/libc.a" "$O/libc-interposable.a"
IDEFS= IREN= IHEAP=mrun_aligned.o
for n in $(sed -n 's/^INTERPOSABLE(\([^,]*\), *\([a-z_]*\),.*/\2/p; s/^INTERPOSABLE_VOID(\([a-z_]*\),.*/\1/p' \
  "$B/src/macho-runtime/dyld/interposable.c"); do
  m=$(llvm-nm -A --defined-only "$O/libc.a" | sed -n "s/^.*libc\.a:\([^:]*\): [0-9a-f]* [STst] _$n\$/\1/p" | head -1)
  [ -n "$m" ] || continue
  [ -e "$O/iobj/$m" ] || (cd "$O/iobj" && llvm-ar x "$O/libc.a" "$m")
  if [ -e "$O/src/${m%.o}.c" ] || [[ " memcpy.o memmove.o memset.o " == *" $m "* ]]; then
    IHEAP="$IHEAP $m"
  else
    run llvm-objcopy --redefine-sym "_$n=_mrun_real_$n" "$O/iobj/$m"
  fi
  IDEFS="$IDEFS -DMRUN_HAS_$n"
  IREN="$IREN --redefine-sym _$n=_mrun_real_$n"
done
(cd "$O/iobj" && llvm-ar x "$O/libc.a" mrun_aligned.o)
for m in $IHEAP; do
  run llvm-objcopy $IREN "$O/iobj/$m"
done
clang $CF -ffreestanding -fno-builtin $IDEFS -c "$B/src/macho-runtime/dyld/interposable.c" -o "$O/iobj/interposable.o"
(cd "$O/iobj" && run llvm-ar r "$O/libc-interposable.a" *.o)
# arm64 and arm64e only: the C library as a static image at its own address. The loader runs dyld-linked arm64
# programs with it in place of libSystem (src/loader/core/program.cpp): it binds their imports to the
# symbols of this image, which therefore holds all of libc.a.
if [ "$MACHO_RUN_ARCH" = arm64 ] || [ "$MACHO_RUN_ARCH" = arm64e ]; then
  # The loader signs the pointers of the arm64e image, which it finds through __TEXT,__thread_starts.
  STARTS=
  [ "$MACHO_RUN_ARCH" = arm64e ] && STARTS=-threaded_starts_section
  par clang $CF -c "$B/src/macho-runtime/dyld/dyld-start-arm64.S" -o "$O/dyld-start.o"
  export SDKROOT=$SDK
  wait_jobs
  run "$LD" -arch $MACHO_RUN_ARCH -static $STARTS -e start_dyn $MACHO_RUN_LD_MIN "$MACHO_RUN_VER" $MACHO_RUN_LD_SDK -syslibroot "$SDK" \
    -pagezero_size 0 -image_base 0x200000000 "$O/dyld-start.o" -force_load "$O/libc-interposable.a" $INT128 "$O/libhelpers.a" \
    -o "$O/libsystem" 2>&1 | grep -v "directory not found for option '-F" || true
fi
# x86_64: the same, with the entry code of dyld-start-x86_64.S.
if [ $X64 = 1 ]; then
  par clang $CF -c "$B/src/macho-runtime/dyld/dyld-start-x86_64.S" -o "$O/dyld-start.o"
  export SDKROOT=$SDK
  wait_jobs
  run "$LD" -arch x86_64 -static -e start_dyn $MACHO_RUN_LD_MIN "$MACHO_RUN_VER" $MACHO_RUN_LD_SDK -syslibroot "$SDK" \
    -pagezero_size 0 -image_base 0x200000000 "$O/dyld-start.o" -force_load "$O/libc-interposable.a" $INT128 "$O/libhelpers.a" \
    -o "$O/libsystem" 2>&1 | grep -v "directory not found for option '-F" || true
fi
# arm64_32: like armv7k, with the entry code of dyld-start-arm64_32.S.
if [ "$MACHO_RUN_ARCH" = arm64_32 ]; then
  par clang $CF -c "$B/src/macho-runtime/dyld/dyld-start-arm64_32.S" -o "$O/dyld-start.o"
  export SDKROOT=$SDK
  wait_jobs
  run "$LD" -arch arm64_32 -static -e start_dyn $MACHO_RUN_LD_MIN "$MACHO_RUN_VER" -syslibroot "$SDK" \
    -pagezero_size 0 -image_base 0x10000000 "$O/dyld-start.o" -force_load "$O/libc-interposable.a" -u ___udivti3 -u ___divti3 -u ___umodti3 -u ___modti3 "$O/libhelpers.a" \
    -o "$O/libsystem" 2>&1 | grep -v "directory not found for option '-F" || true
fi
# i386: the same, with the entry code of dyld-start-i386.S. Apple's libSystem exports all compiler helpers of 32-bit code,
# so the image holds all of libhelpers.a.
if [ $I386 = 1 ]; then
  par clang $CF -c "$B/src/macho-runtime/dyld/dyld-start-i386.S" -o "$O/dyld-start.o"
  export SDKROOT=$SDK
  wait_jobs
  run "$LD" -arch i386 -static -e start_dyn $MACHO_RUN_LD_MIN "$MACHO_RUN_VER" $MACHO_RUN_LD_SDK -syslibroot "$SDK" \
    -pagezero_size 0 -image_base 0x10000000 "$O/dyld-start.o" -force_load "$O/libc-interposable.a" -force_load "$O/libhelpers.a" \
    -o "$O/libsystem" 2>&1 | grep -v "directory not found for option '-F" || true
fi
# 32-bit ARM: the same for dyld-linked 32-bit programs. The libSystem of iOS 4.2 (armv6) has no compiler helpers, a
# program gets them from libgcc_s.
case $MACHO_RUN_ARCH in armv6 | armv7 | armv7s | armv7k)
  par clang $CF -c "$B/src/macho-runtime/dyld/dyld-start-arm.S" -o "$O/dyld-start.o"
  HELPERS=-force_load
  [ $MACHO_RUN_ARCH != armv6 ] || HELPERS=
  export SDKROOT=$SDK
  wait_jobs
  run "$LD" -arch $MACHO_RUN_ARCH -static -e start_dyn $MACHO_RUN_LD_MIN "$MACHO_RUN_VER" -syslibroot "$SDK" \
    -pagezero_size 0 -image_base 0x10000000 "$O/dyld-start.o" -force_load "$O/libc-interposable.a" $HELPERS "$O/libhelpers.a" \
    -o "$O/libsystem" 2>&1 | grep -v "directory not found for option '-F" || true
  ;;
esac
# ld64's output goes through grep, so a failed link shows only as a missing file (as in dylib_link).
[ -f "$O/libsystem" ] || {
  echo "build.sh: cannot link libsystem" >&2
  exit 1
}
step "Dylibs of /usr/lib (the loader finds them in this directory by their file name)"
# dylib_link <file name> <objects>: link $O/<file name> with the install name /usr/lib/<file name>.
dylib_link() {
  local n=$1
  shift
  SDKROOT=$SDK run "$LD" -arch "$MACHO_RUN_ARCH" -dylib -install_name "/usr/lib/$n" -current_version 1 -compatibility_version 1 \
    $MACHO_RUN_LD_MIN "$MACHO_RUN_VER" $MACHO_RUN_LD_SDK -syslibroot "$SDK" ${DYLIB_LD_EXTRA:-} "$@" -lSystem -o "$O/$n" 2>&1 | grep -v "directory not found for option '-F" || true
  [ -f "$O/$n" ] || {
    echo "build.sh: cannot link $n" >&2
    exit 1
  }
}
# dylib_link_as <file name> <install name> <objects>: the same with another install name (frameworks).
dylib_link_as() {
  local n=$1 inst=$2
  shift 2
  SDKROOT=$SDK run "$LD" -arch "$MACHO_RUN_ARCH" -dylib -install_name "$inst" -current_version 1 -compatibility_version 1 \
    $MACHO_RUN_LD_MIN "$MACHO_RUN_VER" $MACHO_RUN_LD_SDK -syslibroot "$SDK" "$@" -lSystem -o "$O/$n" 2>&1 | grep -v "directory not found for option '-F" || true
  [ -f "$O/$n" ] || {
    echo "build.sh: cannot link $n" >&2
    exit 1
  }
}
mkdir -p "$O/usrlib"
run clang $CF -ffreestanding -fvisibility=hidden -c "$B/src/macho-runtime/usrlib/resolv.c" -o "$O/usrlib/resolv.o"
dylib_link libresolv.9.dylib "$O/usrlib/resolv.o"
run clang $CF -ffreestanding -fvisibility=hidden -c "$B/src/macho-runtime/usrlib/xar.c" -o "$O/usrlib/xar.o"
dylib_link libxar.1.dylib "$O/usrlib/xar.o"
run clang $CF -ffreestanding -fvisibility=hidden -c "$B/src/macho-runtime/usrlib/util.c" -o "$O/usrlib/util.o"
dylib_link libutil.dylib "$O/usrlib/util.o"
# The libraries that Xcode's ld imports besides libSystem (usrlib/objc.c): stand-ins that do nothing. Xcode's ld
# is an arm64 macOS program, but the same names serve the programs of every 64-bit variant (arm64, arm64e, arm64_32, x86_64,
# all platforms). 32-bit ARM gets libobjc only: the other three libraries are the ones that ld imports, and there are
# no 32-bit ARM programs of Xcode's tools; libobjc exists on iOS and watchOS with the same install name.
U=$B/src/macho-runtime/usrlib
run clang $CF -ffreestanding -fvisibility=hidden -c "$U/objc.c" -o "$O/usrlib/objc.o"
dylib_link libobjc.A.dylib "$O/usrlib/objc.o"
if [ $A64 = 1 ]; then
  run clang $CF -ffreestanding -fvisibility=hidden -DFOUNDATION_CLASSES='X(NSJSONSerialization) X(NSString) X(NSNumber)' -c "$U/foundation.c" -o "$O/usrlib/foundation.o"
  dylib_link_as Foundation /System/Library/Frameworks/Foundation.framework/Versions/C/Foundation "$O/usrlib/foundation.o"
  run clang $CF -ffreestanding -fvisibility=hidden -DFOUNDATION_CLASSES='X(NSArray) X(NSDictionary) X(NSInputStream)' -c "$U/foundation.c" -o "$O/usrlib/corefoundation.o"
  run clang $CF -ffreestanding -fvisibility=hidden -c "$U/corefoundation-bundle.c" -o "$O/usrlib/corefoundation-bundle.o"
  dylib_link_as CoreFoundation /System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation "$O/usrlib/corefoundation.o" "$O/usrlib/corefoundation-bundle.o"
  run clang $CF -ffreestanding -fvisibility=hidden -c "$U/coreanalytics.c" -o "$O/usrlib/coreanalytics.o"
  dylib_link_as CoreAnalytics /System/Library/PrivateFrameworks/CoreAnalytics.framework/Versions/A/CoreAnalytics "$O/usrlib/coreanalytics.o"
fi
# Frameworks that a macOS program links by default in some build systems (usrlib/systemconfiguration.c).
if [ $A64 = 1 ] && [ "$MACHO_RUN_PLATFORM" = macos ]; then
  run clang $CF -ffreestanding -fvisibility=hidden -c "$U/systemconfiguration.c" -o "$O/usrlib/systemconfiguration.o"
  dylib_link_as SystemConfiguration /System/Library/Frameworks/SystemConfiguration.framework/Versions/A/SystemConfiguration "$O/usrlib/systemconfiguration.o"
  run clang $CF -ffreestanding -fvisibility=hidden -c "$U/coreservices.c" -o "$O/usrlib/coreservices.o"
  dylib_link_as CoreServices /System/Library/Frameworks/CoreServices.framework/Versions/A/CoreServices "$O/usrlib/coreservices.o"
fi
[ "${ZLIB:-1}" = 1 ] && . "$B/src/macho-runtime/usrlib/build-zlib.sh"
[ "${LIBCXX:-1}" = 1 ] && [ "$MACHO_RUN_ARCH" != armv6 ] && . "$B/src/macho-runtime/libcxx/build-libcxx.sh"
# libstdc++ for the platforms whose SDKs had it.
case $MACHO_RUN_ARCH:$MACHO_RUN_PLATFORM in
  armv6:* | armv7:* | armv7s:* | arm64:ios | i386:macos | x86_64:macos)
    if [ "${LIBSTDCXX:-1}" = 1 ] && { [ "$MACHO_RUN_ARCH" = armv6 ] || [ -f "$O/libc++abi.dylib" ]; }; then
      . "$B/src/macho-runtime/libstdcxx/build-libstdcxx.sh"
    fi ;;
esac
# The Objective-C runtime (with libc++abi for its exceptions) of the 64-bit variants and CoreFoundation of macOS
# replace the stand-ins: OBJC=0 and COREFOUNDATION=0 keep the stand-ins.
if [ $A64 = 1 ] && [ "${OBJC:-1}" = 1 ] && [ -f "$O/libc++abi.dylib" ]; then
  . "$B/src/macho-runtime/objc/build-objc.sh"
fi
if [ $A64 = 1 ] && [ "$MACHO_RUN_PLATFORM" = macos ] && [ "${COREFOUNDATION:-1}" = 1 ]; then
  . "$B/src/macho-runtime/corefoundation/build-corefoundation.sh"
  run clang $CF -ffreestanding -fvisibility=hidden -fconstant-cfstrings \
    -c "$B/src/macho-runtime/corefoundation/systemconfiguration.c" -o "$O/usrlib/systemconfiguration.o"
  dylib_link_as SystemConfiguration \
    /System/Library/Frameworks/SystemConfiguration.framework/Versions/A/SystemConfiguration \
    "$O/usrlib/systemconfiguration.o" "$O/CoreFoundation"
  run clang $CF -fblocks -fvisibility=hidden -fconstant-cfstrings -I"$S/include" \
    -c "$B/src/macho-runtime/corefoundation/security.c" -o "$O/usrlib/security.o"
  run clang $CF -fvisibility=hidden -c "$B/src/macho-runtime/corefoundation/host-certificates.c" \
    -o "$O/usrlib/host-certificates.o"
  run clang $CF -fvisibility=hidden -fconstant-cfstrings -I"$S/include" \
    -c "$B/src/macho-runtime/corefoundation/security-verify-none.c" -o "$O/usrlib/security-verify-none.o"
  # The objects of Security but mrun_sec_verify (security-verify.h); optlibs/security.sh links them again.
  SEC_OBJS=("$O/usrlib/security.o" "$O/usrlib/host-certificates.o")
  dylib_link_as Security /System/Library/Frameworks/Security.framework/Versions/A/Security \
    "${SEC_OBJS[@]}" "$O/usrlib/security-verify-none.o" "$O/CoreFoundation"
  run clang $CF -fvisibility=hidden -fconstant-cfstrings -c "$B/src/macho-runtime/corefoundation/iokit.c" -o "$O/usrlib/iokit.o"
  dylib_link_as IOKit /System/Library/Frameworks/IOKit.framework/Versions/A/IOKit "$O/usrlib/iokit.o" "$O/CoreFoundation"
fi
# OpenCL, Metal and Metal Performance Shaders of a computer without a GPU (gpu/).
if [ $A64 = 1 ] && [ "$MACHO_RUN_PLATFORM" = macos ]; then
  # gpu_framework <name> <object> [<library>...]
  gpu_framework() {
    local f=/System/Library/Frameworks/$1.framework/Versions/A/$1
    dylib_link_as "$1" "$f" "${@:2}"
  }
  # The Open SDK has neither the headers of OpenCL nor those of Metal; Metal is built without them.
  if [ -f "$SDK/System/Library/Frameworks/OpenCL.framework/Headers/opencl.h" ]; then
    run clang $CF -fvisibility=hidden -DCL_SILENCE_DEPRECATION -c "$B/src/macho-runtime/gpu/opencl.c" \
      -o "$O/usrlib/opencl.o"
    gpu_framework OpenCL "$O/usrlib/opencl.o"
  fi
  if [ -f "$O/objc-runtime" ] && [ -f "$O/corefoundation-runtime" ]; then
    for n in metal metal-device metal-performance-shaders metal-performance-shaders-graph; do
      run clang $CF -fvisibility=hidden -c "$B/src/macho-runtime/gpu/$n.m" -o "$O/usrlib/$n.o"
    done
    gpu_framework Metal "$O/usrlib/metal.o" "$O/usrlib/metal-device.o" "$O/CoreFoundation" "$O/libobjc.A.dylib"
    gpu_framework MetalPerformanceShaders "$O/usrlib/metal-performance-shaders.o" "$O/libobjc.A.dylib"
    gpu_framework MetalPerformanceShadersGraph "$O/usrlib/metal-performance-shaders-graph.o" "$O/libobjc.A.dylib"
  fi
fi
[ -z "$OPT_LIST" ] || . "$B/src/macho-runtime/optlibs/build-optlibs.sh"
printf '%s\n' "$CONFIG" >"$O.config"
echo "Done: $O"
