#!/usr/bin/env bash
# Build crt1.o, libc.a and libhelpers.a with Clang into build/macho-runtime/<variant>.
# libhelpers.a holds the compiler helpers (__udivsi3, __divdi3, ...) built from
# compiler-rt. A GCC test replaces it with libgcc.
set -e
. "$(dirname "$0")/../../env.sh"
# A64: AArch64 code, as arm64 (LP64) and arm64_32 (ILP32, 32-bit pointers and a 32-bit Mach-O file).
# X64: x86_64 (LP64, the simulators and Mac Catalyst); it shares the 64-bit parts of the C library with arm64.
A64=0
case $EMU_ARCH in arm64 | arm64_32) A64=1 ;; esac
X64=0
[ "$EMU_ARCH" = x86_64 ] && {
  X64=1
  A64=1
}
# I386: i386 for macOS (ILP32 like 32-bit ARM, but the 64-bit parts of the C library and libunwind like x86_64).
I386=0
[ "$EMU_ARCH" = i386 ] && I386=1
[ -d "$SDK" ] || {
  echo "build.sh: put an SDK of $SDKP with $EMU_ARCH into $EMU_SDK_DIR" >&2
  exit 1
}
# The compiler helpers come from compiler-rt, the unwinder from libunwind, of the version of Clang.
LLVM_SRC=$(llvm_src compiler-rt/lib/builtins libunwind $([ "${LIBCXX:-1}" = 1 ] && echo libcxx libcxxabi libc))
CR=$LLVM_SRC/compiler-rt/lib/builtins
export PATH=$CLANG_DIR:$PATH
[ -x "$LD" ] || ld64_build
O=$RT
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

echo "build.sh: $EMU_ARCH${EMU_LD_SDK:+ for $EMU_PLATFORM}"
echo "  SDK     $SDK"
echo "  Clang   $CLANG_DIR/clang ($(command clang --version | head -1))"
echo "  ld64    $LD"
echo "  llvm    $LLVM_SRC"
echo "  output  $O"
CF="-target ${EMU_ARCH}-apple-${EMU_OS}${EMU_RT_IOS:-$EMU_VER}${EMU_TSUF} $EMU_CPU -Wno-incompatible-sysroot -isysroot $SDK -O2 -g0 -Wall -fno-common"
# ld64 keeps no compact unwind info in a static executable: Clang has to emit the DWARF tables.
case $EMU_ARCH in
  armv7k) CF="$CF -funwind-tables -femit-dwarf-unwind=always" ;;
  arm64 | arm64_32) CF="$CF -funwind-tables -femit-dwarf-unwind=dwarf-only" ;; # "always" leaves compact unwind alone on arm64
  x86_64 | i386) CF="$CF -funwind-tables -femit-dwarf-unwind=dwarf-only" ;;
esac
# The C of the C library goes into the section that a thread is never preempted in (macho-runtime/include/emulibc.h).
CL="$CF -I$B/src/macho-runtime/include -include $B/src/macho-runtime/include/emulibc.h"
step "Start code, system calls and support code of the C library"
CRT=crt1.S
SYS=sys.S
if [ "$EMU_ARCH" = arm64 ]; then
  CRT=crt1-arm64.S
  SYS=sys-arm64.S
fi
if [ $X64 = 1 ]; then
  CRT=crt1-x86_64.S
  SYS=sys-x86_64.S
fi
if [ "$EMU_ARCH" = arm64_32 ]; then
  CRT=crt1-arm64_32.S
  SYS=sys-arm64.S
fi # sys-arm64.S: the same calls, registers and setjmp
if [ $I386 = 1 ]; then
  CRT=crt1-i386.S
  SYS=sys-i386.S
fi
par clang $CF -c "$B/src/macho-runtime/crt/$CRT" -o "$O/crt1.o"
par clang $CF -DRAW_EXIT -c "$B/src/macho-runtime/crt/$CRT" -o "$O/crt1-raw.o"
par clang $CF -c "$B/src/macho-runtime/syscalls/$SYS" -o "$O/obj/sys.o"
par clang $CL -ffreestanding -c "$B/src/macho-runtime/libc/pthread-stubs.c" -o "$O/obj/pthread-stubs.o"
par clang $CL -ffreestanding -c "$B/src/macho-runtime/libc/mach.c" -o "$O/obj/mach.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/host-info.c" -o "$O/obj/host-info.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/sysctl.c" -o "$O/obj/sysctl.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/mach-info.c" -o "$O/obj/mach-info.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/thread-policy.c" -o "$O/obj/thread-policy.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/mach-semaphore.c" -o "$O/obj/mach-semaphore.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/posix-semaphore.c" -o "$O/obj/posix-semaphore.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/locale-variants.c" -o "$O/obj/locale-variants.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/fnmatch.c" -o "$O/obj/fnmatch.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/mach-vm-region.c" -o "$O/obj/mach-vm-region.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/mmap-direct.c" -o "$O/obj/mmap-direct.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/getdate.c" -o "$O/obj/getdate.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/mach-ipc.c" -o "$O/obj/mach-ipc.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/terminal.c" -o "$O/obj/terminal.o"
par clang $CL -ffreestanding -c "$B/src/macho-runtime/libc/file-info.c" -o "$O/obj/file-info.o"
par clang $CL -ffreestanding -c "$B/src/macho-runtime/libc/file-extra.c" -o "$O/obj/file-extra.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/file-fs.c" -o "$O/obj/file-fs.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/syslog.c" -o "$O/obj/syslog.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/ucontext.c" -o "$O/obj/ucontext.o"
par clang $CF -c "$B/src/macho-runtime/libc/ucontext.S" -o "$O/obj/ucontext-asm.o"
par clang $CL -ffreestanding -c "$B/src/macho-runtime/blocks/blocks-rt.c" -o "$O/obj/blocks-rt.o"
par clang $CL -ffreestanding -c "$B/src/macho-runtime/libc/signals.c" -o "$O/obj/signals.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/posix-support.c" -o "$O/obj/posix-support.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/attrlist.c" -o "$O/obj/attrlist.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/libproc.c" -o "$O/obj/libproc.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/copyfile.c" -o "$O/obj/copyfile.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/xattr.c" -o "$O/obj/xattr.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/pty.c" -o "$O/obj/pty.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/backtrace.c" -o "$O/obj/backtrace.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/process.c" -o "$O/obj/process.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/fork.c" -o "$O/obj/fork.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/time-zone.c" -o "$O/obj/time-zone.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/strptime.c" -o "$O/obj/strptime.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/unsupported.c" -o "$O/obj/unsupported.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/malloc-zone.c" -o "$O/obj/malloc-zone.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/os-log.c" -o "$O/obj/os-log.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/passwd.c" -o "$O/obj/passwd.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/sandbox.c" -o "$O/obj/sandbox.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/fstab.c" -o "$O/obj/fstab.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/tsearch.c" -o "$O/obj/tsearch.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/wordexp.c" -o "$O/obj/wordexp.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/utmpx.c" -o "$O/obj/utmpx.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/network-databases.c" -o "$O/obj/network-databases.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/crypt-des.c" -o "$O/obj/crypt-des.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/unsupported-posix.c" -o "$O/obj/unsupported-posix.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/sysv-ipc.c" -o "$O/obj/sysv-ipc.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/thread-file-stubs.c" -o "$O/obj/thread-file-stubs.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/posix-misc.c" -o "$O/obj/posix-misc.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/sockets.c" -o "$O/obj/sockets.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/interfaces.c" -o "$O/obj/interfaces.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/kqueue.c" -o "$O/obj/kqueue.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/netdb.c" -o "$O/obj/netdb.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/errno-strings.c" -o "$O/obj/errno-strings.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/string-extra.c" -o "$O/obj/string-extra.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/string-chk.c" -o "$O/obj/string-chk.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/stdio.c" -o "$O/obj/stdio.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/stdio-extra.c" -o "$O/obj/stdio-extra.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/stdio-wide.c" -o "$O/obj/stdio-wide.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/stdlib-random.c" -o "$O/obj/stdlib-random.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/stdlib-rand48.c" -o "$O/obj/stdlib-rand48.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/stdlib-sort.c" -o "$O/obj/stdlib-sort.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/stdlib-misc.c" -o "$O/obj/stdlib-misc.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/conf.c" -o "$O/obj/conf.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/malloc-extra.c" -o "$O/obj/malloc-extra.o"
# Strings, search and sort, BSD helpers and the atomics of before C11
# (bsd/ holds files of FreeBSD and NetBSD, see libc/bsd/README.md)
BSD_CL="$CL -ffreestanding -fno-builtin -I$B/src/macho-runtime/libc/bsd/shim -include $B/src/macho-runtime/libc/bsd/shim/compat.h -DRBTEST"
for f in atomic-old wchar-case float-digits ctype-ascii bsd/a64l bsd/l64a bsd/strfmon bsd/vis bsd/unvis bsd/fmtcheck fparseln hsearch bsd/lsearch bsd/insque bsd/remque bsd/rb psort bsd/radixsort err-warn bsd/setmode bsd/getbsize bsd/strtofflags uid-names devname getwd sranddev bsd/getcap bsd/inet_lnaof bsd/inet_makeaddr bsd/inet_netof bsd/inet_network bsd/inet_net_ntop bsd/inet_net_pton; do
  par clang $BSD_CL -c "$B/src/macho-runtime/libc/$f.c" -o "$O/obj/${f//\//-}.o"
done
if [ -f "$SDK/usr/include/netinet/ip6.h" ]; then # not in the iPhoneOS 4.2 SDK
  for f in ip6opt rthdr; do # the IPv6 option and routing header calls, with the values of RFC 2292 for the old ones
    par clang $BSD_CL -D__APPLE_USE_RFC_2292 -c "$B/src/macho-runtime/libc/bsd/$f.c" -o "$O/obj/bsd-$f.o"
  done
fi
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/daemon.c" -o "$O/obj/daemon.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/getsubopt.c" -o "$O/obj/getsubopt.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/readpassphrase.c" -o "$O/obj/readpassphrase.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/signal-xsi.c" -o "$O/obj/signal-xsi.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/process-query.c" -o "$O/obj/process-query.o"
# glob, fts, removefile, renamex_np, filesec and ACLs
for f in glob fts removefile rename-clone filesec acl; do
  par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/$f.c" -o "$O/obj/$f.o"
done
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/mach-clock.c" -o "$O/obj/mach-clock.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/getsect-main.c" -o "$O/obj/getsect-main.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/fat-arch.c" -o "$O/obj/fat-arch.o"
# The dispatch names of newer SDKs, more Mach calls, I/O policies and old Unix calls
for f in dispatch-aliases mach-vm-map mach-msg-server iopolicy old-unix; do
  par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/$f.c" -o "$O/obj/$f.o"
done
# Berkeley DB and ndbm (libc/db/README.md)
for f in "$B"/src/macho-runtime/libc/db/*/*.c; do
  o=${f##*/}
  par clang $CL -ffreestanding -fno-builtin -D__DBINTERFACE_PRIVATE -I"$B/src/macho-runtime/libc/db/include" \
    -I"$B/src/macho-runtime/libc/db/shim" -include "$B/src/macho-runtime/libc/db/shim/compat.h" -c "$f" -o "$O/obj/db-${o%.c}.o"
done
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/asl.c" -o "$O/obj/asl.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/membership.c" -o "$O/obj/membership.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/getsect-framework-swap.c" -o "$O/obj/getsect-framework-swap.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/malloc-type.c" -o "$O/obj/malloc-type.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/aio.c" -o "$O/obj/aio.o"
par clang $CL -ffreestanding -fno-builtin -fblocks -c "$B/src/macho-runtime/libc/notify.c" -o "$O/obj/notify.o"
# libdispatch (swift-corelibs-libdispatch, dispatch/libdispatch, built for a generic Unix: see dispatch/emu-platform.h).
# Not compiled with -include emulibc.h: libdispatch spins and calls blocks, so a thread may be preempted in it.
LD_SRC=$B/src/macho-runtime/dispatch
LDF="$CF -w -fblocks -fno-exceptions -include $LD_SRC/emu-platform.h -I$LD_SRC -I$LD_SRC/include -I$LD_SRC/libdispatch -I$LD_SRC/libdispatch/private -I$LD_SRC/libdispatch/src"
for f in allocator apply benchmark data init introspection io object once queue semaphore source time transform voucher shims \
  event/event event/event_kevent event/workqueue shims/lock shims/yield; do
  par clang $LDF -c "$LD_SRC/libdispatch/src/$f.c" -o "$O/obj/dispatch-${f//\//-}.o"
done
par clang++ $LDF -std=c++11 -nostdinc++ -fno-rtti -c "$LD_SRC/libdispatch/src/block.cpp" -o "$O/obj/dispatch-block.o"
par clang $CF -c "$LD_SRC/kevent-local.c" -o "$O/obj/dispatch-kevent-local.o"
par clang $CF -c "$LD_SRC/mach-stubs.c" -o "$O/obj/dispatch-mach-stubs.o"
# digests and the other libSystem services of Xcode's ld
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/corecrypto.c" -o "$O/obj/corecrypto.o"
# CommonCrypto computes on the caller's data only, so the scheduler may preempt it (no emulibc.h)
par clang $CF -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/commoncrypto.c" -o "$O/obj/commoncrypto.o"
par clang $CF -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/commoncryptor.c" -o "$O/obj/commoncryptor.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/libsystem-os.c" -o "$O/obj/libsystem-os.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/vformat.c" -o "$O/obj/vformat.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/strtod.c" -o "$O/obj/strtod.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/scanf.c" -o "$O/obj/scanf.o"
# libm: musl's math and complex functions (libc/libm/musl, with the assembler files of musl replaced by C), the
# floating-point environment and the functions that only Darwin has. Not compiled with -include emulibc.h:
# the functions compute only and may be preempted.
LM=$B/src/macho-runtime/libc/libm
LMF="$CF -ffreestanding -fno-builtin -ffp-model=strict -fno-math-errno -I$LM/shim -I$LM/musl"
case $EMU_ARCH in
  arm64 | arm64_32) LM_ARCH=aarch64 ;;
  x86_64) LM_ARCH=x86_64 ;;
  *) LM_ARCH=none ;;
esac
for f in "$LM"/musl/*.c; do
  b=$(basename "$f" .c)
  [ -f "$LM/musl/$LM_ARCH/$b.c" ] && f=$LM/musl/$LM_ARCH/$b.c
  par clang $LMF -w -include "$LM/shim/libm-defs.h" -c "$f" -o "$O/obj/libm-$b.o"
done
par clang $LMF -c "$LM/darwin.c" -o "$O/obj/libm-darwin.o"
if [ "$EMU_PLATFORM" = macos ] && [ $X64$I386 != 00 ]; then
  par clang $LMF -c "$LM/legacy-bsd.c" -o "$O/obj/libm-legacy-bsd.o"
  par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/nlist.c" -o "$O/obj/nlist.o"
fi
par clang $LMF -c "$LM/fenv.c" -o "$O/obj/libm-fenv.o"
# Regular expressions: musl's TRE (libc/regex/musl) with Darwin's interface. Like libm not compiled with
# -include emulibc.h: a match may take long and may be preempted.
RE=$B/src/macho-runtime/libc/regex
for f in musl/regcomp musl/regexec musl/tre-mem darwin; do
  par clang $CF -ffreestanding -fno-builtin -c "$RE/$f.c" -o "$O/obj/regex-${f#musl/}.o"
done
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/bsd-compat.c" -o "$O/obj/bsd-compat.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/strftime.c" -o "$O/obj/strftime.o"
# Locales, multibyte characters and wide characters (see README, "C library notes")
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/locale.c" -o "$O/obj/locale.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/ctype-locale.c" -o "$O/obj/ctype-locale.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/multibyte.c" -o "$O/obj/multibyte.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/wchar-string.c" -o "$O/obj/wchar-string.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/collate.c" -o "$O/obj/collate.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/iconv.c" -o "$O/obj/iconv.o"
if [ "$EMU_ARCH" = armv6 ]; then
  par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/libc/atomic8-armv6.c" -o "$O/obj/atomic8-armv6.o"
fi
if [ "$EMU_ARCH$EMU_PLATFORM" = x86_64macos ] || [ "$EMU_ARCH$EMU_PLATFORM" = x86_64macabi ] || [ $I386 = 1 ]; then # SDK of macOS
  par clang $CF -c "$B/src/macho-runtime/libc/macos-x86_64.c" -o "$O/obj/macos-x86_64.o"
  par clang $CF -D_DARWIN_NO_64_BIT_INODE -c "$B/src/macho-runtime/libc/stat-legacy-x86_64.c" -o "$O/obj/stat-legacy-x86_64.o"
fi
if [ $I386 = 1 ]; then
  par clang $CF -c "$B/src/macho-runtime/libc/macos-i386.c" -o "$O/obj/macos-i386.o"
fi
if [ $A64 = 0 ] && [ $I386 = 0 ]; then # the C++ runtime is for the 32-bit ARM programs only
  par clang $CL -ffreestanding -c "$B/src/macho-runtime/cxx/cxx.c" -o "$O/obj/cxx.o"
fi
par clang $CL -ffreestanding -c "$B/src/macho-runtime/tls/tlv.c" -o "$O/obj/tlv.o"
par clang $CL -w -ffreestanding -fno-builtin -c "$B/src/macho-runtime/cxx/cxx-libc64.c" -o "$O/obj/cxx-libc64.o"
if [ $I386 = 1 ]; then
  par clang $CF -c "$B/src/macho-runtime/tls/tlv-i386.S" -o "$O/obj/tlv-asm.o"
elif [ $A64 = 1 ]; then
  if [ $X64 = 1 ]; then
    par clang $CF -c "$B/src/macho-runtime/tls/tlv-x86_64.S" -o "$O/obj/tlv-asm.o"
  else
    par clang $CF -c "$B/src/macho-runtime/tls/tlv-arm64.S" -o "$O/obj/tlv-asm.o"
  fi
else
  par clang $CF -c "$B/src/macho-runtime/tls/tlv-arm32.S" -o "$O/obj/tlv-asm.o"
fi
if [ $X64 = 1 ]; then # arm64 and arm64_32 have ___chkstk_darwin in sys-arm64.S
  par clang $CF -c "$B/src/macho-runtime/libc/chkstk-x86_64.S" -o "$O/obj/chkstk.o"
fi
par clang $CL -ffreestanding -c "$B/src/macho-runtime/crt/mod-init.c" -o "$O/obj/mod-init.o"
par clang $CL -ffreestanding -c "$B/src/macho-runtime/dyld/dyld-images.c" -o "$O/obj/dyld-images.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/dyld/dlfcn.c" -o "$O/obj/dlfcn.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/dyld/dylib-libc.c" -o "$O/obj/dylib-libc.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/dyld/crt-externs.c" -o "$O/obj/crt-externs.o"
par clang $CL -ffreestanding -fno-builtin -c "$B/src/macho-runtime/dyld/mach-o-sections.c" -o "$O/obj/mach-o-sections.o"
LU=$LLVM_SRC/libunwind
step "Unwinder (libunwind)"
if [ "$EMU_ARCH" = armv7k ]; then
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
    par clang $CF -I"$LU/src" -I"$LU/include" -c "$O/unw/$f.S" -o "$O/obj/unw-$f.o"
  done
  UF="$CF -w -DNDEBUG -D_LIBUNWIND_IS_NATIVE_ONLY -D_LIBUNWIND_BUILD_ZERO_COST_APIS -fno-exceptions -fno-rtti -I$LU/include -I$LU_SRC"
  par clang $UF -x c -c "$LU_SRC/UnwindLevel1.c" -o "$O/obj/unw-level1.o"
  par clang $UF -x c -c "$LU_SRC/UnwindLevel1-gcc-ext.c" -o "$O/obj/unw-gcc-ext.o"
  par clang++ $UF -std=c++11 -nostdinc++ -c "$LU_SRC/libunwind.cpp" -o "$O/obj/unw-libunwind.o"
  par clang $CF -ffreestanding -c "$B/src/macho-runtime/unwind/dyld-unwind.c" -o "$O/obj/dyld-unwind.o"
  par clang $CF -ffreestanding -c "$B/src/macho-runtime/unwind/unwind-stubs.c" -o "$O/obj/unwind-stubs.o"
  par clang $CF -ffreestanding -c "$CR/gcc_personality_v0.c" -I"$LU/include" -o "$O/obj/gcc-personality.o"
elif [ $A64 = 1 ] || [ $I386 = 1 ]; then
  # arm64, arm64_32, x86_64, i386: LLVM's libunwind (compact unwind and DWARF), for GCC's and Clang's C++ exceptions.
  mkdir -p "$O/unw"
  LU_SRC=$LU/src
  if [ "$EMU_ARCH" = arm64_32 ]; then
    # With 32-bit pointers the unwind cursor is smaller than unw_cursor_t, and a native-only build wants
    # the two to be equal: accept a cursor that fits.
    cp -r "$LU/src" "$O/unw/src"
    LU_SRC=$O/unw/src
    sed -i 's/# define COMP_OP ==/# define COMP_OP <=/' "$LU_SRC/config.h"
    # Registers saved by the DWARF unwinder are 64 bit (x19-x28 hold long long and double too): read 8 bytes
    # for them, although a pointer has 4.
    sed -i 's/^#if __SIZEOF_POINTER__ == 8 || defined(__mips64)$/#if __SIZEOF_POINTER__ == 8 || defined(__mips64) || defined(__aarch64__)/' "$LU_SRC/AddressSpace.hpp"
    grep -q 'defined(__aarch64__)$' "$LU_SRC/AddressSpace.hpp"
    sed -i -e 's/^  static pint_t getSavedRegister(A &addressSpace/  static typename R::reg_t getSavedRegister(A \&addressSpace/' \
      -e 's/^typename A::pint_t DwarfInstructions<A, R>::getSavedRegister(/typename R::reg_t DwarfInstructions<A, R>::getSavedRegister(/' \
      -e 's/return (pint_t)addressSpace.getRegister(cfa + (pint_t)savedReg.value);/return (typename R::reg_t)addressSpace.getRegister(cfa + (pint_t)savedReg.value);/' "$LU_SRC/DwarfInstructions.hpp"
    grep -c 'typename R::reg_t' "$LU_SRC/DwarfInstructions.hpp" >/dev/null
  fi
  for f in UnwindRegistersSave UnwindRegistersRestore; do
    par clang $CF -I"$LU_SRC" -I"$LU/include" -c "$LU_SRC/$f.S" -o "$O/obj/unw-$f.o"
  done
  UF="$CF -w -DNDEBUG -D_LIBUNWIND_IS_NATIVE_ONLY -D_LIBUNWIND_BUILD_ZERO_COST_APIS -fno-exceptions -fno-rtti -I$LU/include -I$LU_SRC"
  par clang $UF -x c -c "$LU_SRC/UnwindLevel1.c" -o "$O/obj/unw-level1.o"
  par clang $UF -x c -c "$LU_SRC/UnwindLevel1-gcc-ext.c" -o "$O/obj/unw-gcc-ext.o"
  par clang++ $UF -std=c++11 -nostdinc++ -c "$LU_SRC/libunwind.cpp" -o "$O/obj/unw-libunwind.o"
  par clang $CF -ffreestanding -c "$B/src/macho-runtime/unwind/dyld-unwind64.c" -o "$O/obj/dyld-unwind64.o"
  par clang $CF -ffreestanding -c "$B/src/macho-runtime/unwind/unwind-stubs.c" -o "$O/obj/unwind-stubs.o"
  # The personality routine of C frames with cleanups (GCC and Clang -fexceptions), part of libSystem on Apple's side.
  par clang $CF -ffreestanding -c "$CR/gcc_personality_v0.c" -I"$LU/include" -o "$O/obj/gcc-personality.o"
else
  par clang $CF -marm -w -DNDEBUG -I"$B/src/macho-runtime/fake" -I"$LU/include" -I"$LU/src" -c "$LU/src/Unwind-sjlj.c" -o "$O/obj/unwind-sjlj.o"
fi
mkdir -p "$O/src"
step "C library (macho-runtime/libc/libc.c, one unit per function)"
CTYPE_DEF=-D_EXTERNALIZE_CTYPE_INLINES_
[ "$EMU_ARCH" = armv6 ] && CTYPE_DEF=-D_DONT_USE_CTYPE_INLINE_
units=$(python3 "$B/src/macho-runtime/tools/split-libc.py" "$B/src/macho-runtime/libc/libc.c" "$O/src")
for u in $units; do
  par clang $CL -ffreestanding -fno-builtin -D_FORTIFY_SOURCE=0 $CTYPE_DEF -c "$O/src/$u.c" -o "$O/obj/$u.o"
done
wait_jobs
if [ $I386 = 1 ]; then
  # The variant names of the functions ($UNIX2003 and the like) that the C library does not define itself.
  llvm-nm -m -g "$O"/obj/*.o >"$O/variants.nm"
  run python3 "$B/src/macho-runtime/tools/symbol-variants.py" "$SDK" i386 "$O/variants.nm" "$O/src/variants.S"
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
SKIP=" atomic emutls eprintf gcc_personality_v0 clear_cache enable_execute_stack os_version_check cpu_model trampoline_setup apple_versioning int_util fp_mode "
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
    elif [ "$EMU_ARCH" = arm64 ] || [ "$EMU_ARCH" = arm64_32 ]; then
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
step "libsystem (the C library as the image that stands in for libSystem)"
# The functions of dyld/interposable.c: libc-interposable.a is libc.a with their definitions renamed to
# emu_real_<name> and with interposable.o, which defines <name>. The units of libc.c among them (the heap) and
# emu_aligned also call each other under the new names, as libsystem_malloc does not reach a replacement
# itself. libc.a stays as it is for static programs.
rm -rf "$O/iobj" && mkdir -p "$O/iobj"
cp "$O/libc.a" "$O/libc-interposable.a"
IDEFS= IREN= IHEAP=emu_aligned.o
for n in $(sed -n 's/^INTERPOSABLE(\([^,]*\), *\([a-z_]*\),.*/\2/p; s/^INTERPOSABLE_VOID(\([a-z_]*\),.*/\1/p' \
  "$B/src/macho-runtime/dyld/interposable.c"); do
  m=$(llvm-nm -A --defined-only "$O/libc.a" | sed -n "s/^.*libc\.a:\([^:]*\): [0-9a-f]* [STst] _$n\$/\1/p" | head -1)
  [ -n "$m" ] || continue
  [ -e "$O/iobj/$m" ] || (cd "$O/iobj" && llvm-ar x "$O/libc.a" "$m")
  [ -e "$O/src/${m%.o}.c" ] && IHEAP="$IHEAP $m" || run llvm-objcopy --redefine-sym "_$n=_emu_real_$n" "$O/iobj/$m"
  IDEFS="$IDEFS -DEMU_HAS_$n"
  IREN="$IREN --redefine-sym _$n=_emu_real_$n"
done
(cd "$O/iobj" && llvm-ar x "$O/libc.a" emu_aligned.o)
for m in $IHEAP; do
  run llvm-objcopy $IREN "$O/iobj/$m"
done
clang $CF -ffreestanding -fno-builtin $IDEFS -c "$B/src/macho-runtime/dyld/interposable.c" -o "$O/iobj/interposable.o"
(cd "$O/iobj" && run llvm-ar r "$O/libc-interposable.a" *.o)
# arm64 only: the C library as a static image at its own address. The loader runs dyld-linked arm64
# programs with it in place of libSystem (src/loader/core/program.cpp): it binds their imports to the
# symbols of this image, which therefore holds all of libc.a.
if [ "$EMU_ARCH" = arm64 ]; then
  par clang $CF -c "$B/src/macho-runtime/dyld/dyld-start-arm64.S" -o "$O/dyld-start.o"
  export SDKROOT=$SDK
  wait_jobs
  run "$LD" -arch arm64 -static -e start_dyn $EMU_LD_MIN "$EMU_VER" $EMU_LD_SDK -syslibroot "$SDK" \
    -pagezero_size 0 -image_base 0x200000000 "$O/dyld-start.o" -force_load "$O/libc-interposable.a" -u ___udivti3 -u ___divti3 -u ___umodti3 -u ___modti3 "$O/libhelpers.a" \
    -o "$O/libsystem" 2>&1 | grep -v "directory not found for option '-F" || true
fi
# x86_64: the same, with the entry code of dyld-start-x86_64.S.
if [ $X64 = 1 ]; then
  par clang $CF -c "$B/src/macho-runtime/dyld/dyld-start-x86_64.S" -o "$O/dyld-start.o"
  export SDKROOT=$SDK
  wait_jobs
  run "$LD" -arch x86_64 -static -e start_dyn $EMU_LD_MIN "$EMU_VER" $EMU_LD_SDK -syslibroot "$SDK" \
    -pagezero_size 0 -image_base 0x200000000 "$O/dyld-start.o" -force_load "$O/libc-interposable.a" -u ___udivti3 -u ___divti3 -u ___umodti3 -u ___modti3 "$O/libhelpers.a" \
    -o "$O/libsystem" 2>&1 | grep -v "directory not found for option '-F" || true
fi
# arm64_32: like armv7k, with the entry code of dyld-start-arm64_32.S.
if [ "$EMU_ARCH" = arm64_32 ]; then
  par clang $CF -c "$B/src/macho-runtime/dyld/dyld-start-arm64_32.S" -o "$O/dyld-start.o"
  export SDKROOT=$SDK
  wait_jobs
  run "$LD" -arch arm64_32 -static -e start_dyn $EMU_LD_MIN "$EMU_VER" -syslibroot "$SDK" \
    -pagezero_size 0 -image_base 0x10000000 "$O/dyld-start.o" -force_load "$O/libc-interposable.a" -u ___udivti3 -u ___divti3 -u ___umodti3 -u ___modti3 "$O/libhelpers.a" \
    -o "$O/libsystem" 2>&1 | grep -v "directory not found for option '-F" || true
fi
# i386: the same, with the entry code of dyld-start-i386.S.
if [ $I386 = 1 ]; then
  par clang $CF -c "$B/src/macho-runtime/dyld/dyld-start-i386.S" -o "$O/dyld-start.o"
  export SDKROOT=$SDK
  wait_jobs
  run "$LD" -arch i386 -static -e start_dyn $EMU_LD_MIN "$EMU_VER" $EMU_LD_SDK -syslibroot "$SDK" \
    -pagezero_size 0 -image_base 0x10000000 "$O/dyld-start.o" -force_load "$O/libc-interposable.a" "$O/libhelpers.a" \
    -o "$O/libsystem" 2>&1 | grep -v "directory not found for option '-F" || true
fi
# 32-bit ARM: the same for dyld-linked 32-bit programs.
case $EMU_ARCH in armv6 | armv7 | armv7s | armv7k)
  par clang $CF -c "$B/src/macho-runtime/dyld/dyld-start-arm.S" -o "$O/dyld-start.o"
  export SDKROOT=$SDK
  wait_jobs
  run "$LD" -arch $EMU_ARCH -static -e start_dyn $EMU_LD_MIN "$EMU_VER" -syslibroot "$SDK" \
    -pagezero_size 0 -image_base 0x10000000 "$O/dyld-start.o" -force_load "$O/libc-interposable.a" "$O/libhelpers.a" \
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
  SDKROOT=$SDK run "$LD" -arch "$EMU_ARCH" -dylib -install_name "/usr/lib/$n" -current_version 1 -compatibility_version 1 \
    $EMU_LD_MIN "$EMU_VER" $EMU_LD_SDK -syslibroot "$SDK" ${DYLIB_LD_EXTRA:-} "$@" -lSystem -o "$O/$n" 2>&1 | grep -v "directory not found for option '-F" || true
  [ -f "$O/$n" ] || {
    echo "build.sh: cannot link $n" >&2
    exit 1
  }
}
# dylib_link_as <file name> <install name> <objects>: the same with another install name (frameworks).
dylib_link_as() {
  local n=$1 inst=$2
  shift 2
  SDKROOT=$SDK run "$LD" -arch "$EMU_ARCH" -dylib -install_name "$inst" -current_version 1 -compatibility_version 1 \
    $EMU_LD_MIN "$EMU_VER" $EMU_LD_SDK -syslibroot "$SDK" "$@" -lSystem -o "$O/$n" 2>&1 | grep -v "directory not found for option '-F" || true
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
# is an arm64 macOS program, but the same names serve the programs of every 64-bit variant (arm64, arm64_32, x86_64,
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
if [ $A64 = 1 ] && [ "$EMU_PLATFORM" = macos ]; then
  run clang $CF -ffreestanding -fvisibility=hidden -c "$U/systemconfiguration.c" -o "$O/usrlib/systemconfiguration.o"
  dylib_link_as SystemConfiguration /System/Library/Frameworks/SystemConfiguration.framework/Versions/A/SystemConfiguration "$O/usrlib/systemconfiguration.o"
  run clang $CF -ffreestanding -fvisibility=hidden -c "$U/coreservices.c" -o "$O/usrlib/coreservices.o"
  dylib_link_as CoreServices /System/Library/Frameworks/CoreServices.framework/Versions/A/CoreServices "$O/usrlib/coreservices.o"
fi
[ "${ZLIB:-1}" = 1 ] && . "$B/src/macho-runtime/usrlib/build-zlib.sh"
[ "${LIBCXX:-1}" = 1 ] && . "$B/src/macho-runtime/libcxx/build-libcxx.sh"
# The Objective-C runtime (with libc++abi for its exceptions) of the 64-bit variants and CoreFoundation of macOS
# replace the stand-ins: OBJC=0 and COREFOUNDATION=0 keep the stand-ins.
if [ $A64 = 1 ] && [ "${OBJC:-1}" = 1 ] && [ -f "$O/libc++abi.dylib" ]; then
  . "$B/src/macho-runtime/objc/build-objc.sh"
fi
if [ $A64 = 1 ] && [ "$EMU_PLATFORM" = macos ] && [ "${COREFOUNDATION:-1}" = 1 ]; then
  . "$B/src/macho-runtime/corefoundation/build-corefoundation.sh"
  run clang $CF -ffreestanding -fvisibility=hidden -fconstant-cfstrings \
    -c "$B/src/macho-runtime/corefoundation/systemconfiguration.c" -o "$O/usrlib/systemconfiguration.o"
  dylib_link_as SystemConfiguration \
    /System/Library/Frameworks/SystemConfiguration.framework/Versions/A/SystemConfiguration \
    "$O/usrlib/systemconfiguration.o" "$O/CoreFoundation"
fi
[ -n "${OPTLIBS:-}" ] && . "$B/src/macho-runtime/optlibs/build-optlibs.sh"
echo "Done: $O"
