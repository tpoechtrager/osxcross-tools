#!/usr/bin/env bash
# Self test of the emulator: every program of selftest/ in ARM and Thumb mode must end
# the way the table says. Run: selftest.sh [-v]
# Without MACHO_RUN_ARCH it tests the architecture of the host (see env.sh), in native mode on Linux.
if [ -z "${MACHO_RUN_ARCH:-}" ] && [ "$(uname -s)" = Linux ]; then
  export MACHO_RUN_NATIVE=${MACHO_RUN_NATIVE:-1}
fi
# Every test program runs in a directory of its own: the paths that env.sh and the loader take from these must not
# depend on the current directory.
for v in MACHO_RUN_TMP MACHO_RUN_BUILD_DIR MACHO_RUN_SDK_DIR MACHO_RUN_CODE_CACHE_DIR; do
  [ -z "${!v:-}" ] || [[ ${!v} == /* ]] || export "$v=$PWD/${!v}"
done
. "$(dirname "$0")/../env.sh" || exit
export MACHO_RUN_CODE_CACHE_DIR=${MACHO_RUN_CODE_CACHE_DIR:-$TMPDIR/code-cache} # of dynarmic, not that of the user
# arm64e has the tests of arm64, linked for arm64e: under Unicorn with checked signatures.
KIND=$MACHO_RUN_ARCH; [ $MACHO_RUN_ARCH = arm64e ] && KIND=arm64
# MACHO_RUN_LOADER is the loader to test (default macho-run); a relative path is relative to the macho-run
# directory.
MACHO_RUN_LOADER=${MACHO_RUN_LOADER:-macho-run}; case $MACHO_RUN_LOADER in /*) ;; *) MACHO_RUN_LOADER=$B/$MACHO_RUN_LOADER;; esac
# MACHO_RUN_NATIVE=1 runs the programs with macho-run --native (a host thread for every guest thread); with MACHO_RUN_GREEN=1 also
# --green-threads (the threads take turns on one CPU).
NATIVE_OPT=; NSUF=; [ "${MACHO_RUN_NATIVE:-0}" = 1 ] && { NATIVE_OPT=--native; NSUF=-native; }   # NSUF only names the output directory
[ "${MACHO_RUN_NATIVE:-0}" = 1 ] && [ "${MACHO_RUN_GREEN:-0}" = 1 ] && { NATIVE_OPT="--native --green-threads"; NSUF=-native-green; }
EMULATOR=--unicorn
# MACHO_RUN_DYNARMIC=1 runs them with the dynarmic backend, where the loader has it;
# with MACHO_RUN_GREEN=1 also --green-threads.
if [ "${MACHO_RUN_DYNARMIC:-0}" = 1 ]; then
  [ -z "$NATIVE_OPT" ] && { [ $KIND = arm64 ] || [ $KIND = arm64_32 ]; } ||
    { echo "selftest: skipped, dynarmic runs only arm64, arm64e and arm64_32 programs"; exit 0; }
  case $("$MACHO_RUN_LOADER" --dynarmic 2>&1) in *"without dynarmic"*) echo "selftest: skipped, $MACHO_RUN_LOADER has no dynarmic"; exit 0;; esac
  EMULATOR=--dynarmic; NSUF=-dynarmic
  [ "${MACHO_RUN_GREEN:-0}" = 1 ] && { EMULATOR="--dynarmic --green-threads"; NSUF=-dynarmic-green; }
fi
# Whether every thread of a program has a thread of the host. Unicorn has only green threads.
REAL=0; [ "${MACHO_RUN_GREEN:-0}" != 1 ] && { [ -n "$NATIVE_OPT" ] || [ "$EMULATOR" = --dynarmic ]; } && REAL=1
# The mode and the environment of the program do not depend on the host.
MODE_OPT="${NATIVE_OPT:-$EMULATOR} --clean-env"
# Tests that count how often a waiting program wakes up need to know about green threads.
GREEN_OPT=; [ $REAL = 1 ] || GREEN_OPT=" --env GREEN=1"
RUN_OPT="$MODE_OPT --timeout 60"   # a later --timeout replaces this one
RUN_ARGS=   # the arguments of the program in objc_cf_check
OUT=${SELFTEST_OUT:-$TMPDIR/selftest-$MACHO_RUN_ARCH$NSUF}; mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd) || exit 1
if [ -n "${MACHO_RUN_JOBS:-}" ] && ! [[ $MACHO_RUN_JOBS =~ ^[1-9][0-9]*$ ]]; then
  echo "selftest: MACHO_RUN_JOBS must be a positive number, not '$MACHO_RUN_JOBS'" >&2
  exit 2
fi
# The sources of the tests: the parts of the collections (selftest/*.split.*) and links to the other files there.
TS=$OUT/src; "$B/tests/split-tests.sh" "$B/tests/selftest" "$TS" || exit 1
# A static or non-PIE i386 program starts at 0x1000, below vm.mmap_min_addr of most x86_64 hosts (65536): the native
# runs link them above it (MACHO_RUN_LDFLAGS and PAGEZERO). The loader moves PIE programs up itself.
PAGEZERO=
if [ -n "$NATIVE_OPT" ] && [ $MACHO_RUN_ARCH = i386 ] && [ "$(cat /proc/sys/vm/mmap_min_addr 2>/dev/null || echo 0)" -gt 4096 ]; then
  PAGEZERO=-Wl,-pagezero_size,0x10000; export MACHO_RUN_LDFLAGS="${MACHO_RUN_LDFLAGS--pagezero_size 0x10000}"
fi
# MACHO_RUN_PREBUILT=1: the test programs in $OUT were built on another host (a Linux run of this script, copied over, for
# example to a Mac, where there are no SDKs and no ld64). Nothing is compiled or linked; every build command is a no-op.
CLANG_REF=$B/tests/clang-ref; LINK_STATIC=$B/tests/link-static
if [ "${MACHO_RUN_PREBUILT:-0}" = 1 ]; then CLANG_REF=true; LINK_STATIC=true; LD=true; fi
# Without an SDK nothing can be built; env.sh has already said which one is missing.
if [ "${MACHO_RUN_PREBUILT:-0}" != 1 ] && [ ! -d "$SDK" ]; then
  echo "selftest: $MACHO_RUN_ARCH skipped, no SDK"
  exit 0
fi
# A prebuilt run links nothing and needs no libc.a.
if [ ! -f "$RT/libsystem" ] || { [ "${MACHO_RUN_PREBUILT:-0}" != 1 ] && [ ! -f "$RT/libc.a" ]; }; then
  echo "selftest: no runtime for $MACHO_RUN_ARCH $MACHO_RUN_PLATFORM in $RT, run make" >&2
  exit 1
fi
# The tests of the table run in three groups, one after the other: those that are in no list below many at a time, the
# ones in TIMED_TESTS a few at a time and the ones in ALONE_TESTS one at a time (see the loop over the rows), also the
# repeated runs of MACHO_RUN_REPEAT. A list may name a test that only other architectures have. When in doubt, a test
# belongs into a later group.
#
# What these tests measure or use up is shared by all processes.
ALONE_TESTS=(
  # up to 4095 threads, until EAGAIN: the limit counts all threads of the user
  thr-live thr-create-limit
  # counts the queued signals of the user
  sigq
  # expect a refused connection to a port that they have just released
  net connectx
  # values of the whole system
  sysinfo
)
# These tests would fail, hang or no longer test what they are meant to if a thread got the CPU 100 ms late.
TIMED_TESTS=(
  # clocks, timers and time limits of waits
  clock clock-macos clock-fixed kqueue kqueue-clear kqueue-clear-green long-waits dispatch-after dispatch-queues
  dispatch-exit dispatch-mach timer-threads signals-alarm libc-process-aio libc-process-mac libc-process-notify
  # timers with intervals of a few milliseconds or less
  fork-signals fork-timer short-transfer ymm-state ymm-state-green zmm-state zmm-state-green
  # measures CPU time; gives a child 3 s
  cpu-time thr-fork-locks
  # waits that a signal, a wake or another call has to find in progress
  sig-eintr sig-eintr-threads kqueue-eintr kqueue-eintr-threads kqueue-fork wake-without-waiters pselect-signal
  sigwait-outside sigwait-none sigflags sigdefault signal-mask-jumps sig-locks net-connect-signal select-hangup
  poll-sibling flock-signal open-fifo spawn-fifo stdio-pipe stdio-locks close-waiting read-no-descriptors
  direct-calls direct-file-calls upper upper+green
  # the order of threads and processes follows from how long they sleep
  thread-frequent-calls thread-suspend thread-waits thread-calls mach-sem mach-sets mach-ipc mach-ipc-moved
  mach-ipc-blocked mach-threads thr-wait thr-signal-state thr-sleep thr-thread-api thr-sync-api thr-end
  thr-once-cancel thr-cancel thr-files sleep-child libsystem-extra pthread-introspection nocldwait-reap pthread-exit
  pthread-shared sem-posix sysv-ipc exec-children wait-group vfork sock-darwin
)
# id source expected-exit-codes (space separated alternatives) [-- loader options]
# 116~0: should fault, but Unicorn does not (known limit, reported, not a failure)
TABLE='
wrong wrong 1
exit0 exit0 0
exit3 exit3 3
retmain retmain 5
abort abort 134
undef undef 111
nullread nullread 112
nullwrite nullwrite 113
jump0 jump0 114
writetext writetext 115
loop loop 117 -- --timeout 1
stackoverflow stackoverflow 112 113
guards guards 112
vfp vfp 0
unaligned unaligned 0
ldrd ldrd 116~0
ldm ldm 116~0
vldm vldm 116~0
ldrd+align ldrd 116 -- --check-align
ldm+align ldm 116 -- --check-align
vldm+align vldm 116 -- --check-align
strd+align strd 116 -- --check-align
stm+align stm 116 -- --check-align
vstm+align vstm 116 -- --check-align
ldrexd+align ldrexd 116 -- --check-align
aligned-multi+align aligned-multi 0 -- --check-align
it-access it-access 0
it-access+align it-access 0 -- --check-align
hint+align hint 116 -- --check-align
hint-store+align hint-store 116 -- --check-align
hint-ok+align hint-ok 0 -- --check-align
hint-ok hint-ok 0
unaligned+align unaligned 0 -- --check-align
bkpt bkpt 121
print print 0
vm vm 0
'
if [ $MACHO_RUN_ARCH = armv6 ]; then
  TABLE=$(echo "$TABLE" | grep -vE '^(hint|aligned-multi|it-access)')
  for i in movw ubfx dmb sdiv neon rbit mls; do TABLE="$TABLE
v7-$i v7-$i 111"; done
  TABLE="$TABLE
v6-ok v6-ok 0"
fi
case $MACHO_RUN_ARCH in armv7*)
  TABLE="$TABLE
yield v7-yield 0
yield-undef v7-yield-undef 111
yield-wide-undef v7-yield-wide-undef 111"
esac
if [ $MACHO_RUN_ARCH = armv7k ]; then
  # Cortex-A7: integer divide, 16 byte aligned stack, DWARF unwinding (forced unwind with cleanups).
  TABLE="$TABLE
idiv idiv 0
stack16 stack16 0
unwind unwind 0"
fi
if [ $KIND = arm64 ] || [ $KIND = arm64_32 ]; then
  # arm64, arm64_32 (Darwin): one mode, no Thumb. The same exit codes as for 32-bit ARM, where they apply.
  TABLE='
exit0 exit0 0
exit3 exit3 3
retmain retmain 5
abort abort 134
undef a64-undef 111
bkpt a64-bkpt 121
nullread nullread 112
nullwrite nullwrite 113
jump0 jump0 114
writetext writetext 115
loop loop 117 -- --timeout 1
stackoverflow stackoverflow 112 113
guards guards 112
print print 0
vm a64-vm 0
vfp a64-fp 0
neon a64-neon 0
movi a64-movi 0
sp a64-sp 0
setjmp a64-setjmp 0
varargs a64-varargs 0
unaligned a64-unaligned 0
exclusive a64-exclusive 116
exclusive+align a64-exclusive 116 -- --check-align
ldar a64-ldar 116~0
ldar+align a64-ldar 116 -- --check-align
unaligned+align a64-unaligned 0 -- --check-align
sp+align a64-sp 0 -- --check-align
'
fi
if [ $KIND = arm64 ]; then
  TABLE="$TABLE
tlv a64-tlv 0
mem-huge mem-huge 0"
fi
# The atomic maximum and minimum of LSE, which a CPU without LSE cannot run natively.
if [ $KIND = arm64 ] && [ -z "$NATIVE_OPT" ]; then
  TABLE="$TABLE
a64-lse-minmax a64-lse-minmax 0 -- --timeout 120
a64-lse-minmax+slice a64-lse-minmax 0 -- --timeout 120 --slice 1"
fi
# The instructions of the Apple M1 that --native emulates on a CPU without them.
if [ -n "$NATIVE_OPT" ]; then
  case $MACHO_RUN_ARCH in arm64 | arm64_32)
    TABLE="$TABLE
a64-m1-insns a64-m1-insns 0
a64-m1-half a64-m1-half 0"
    M1=
    for i in atomics:LSE lrcpc:RCpc ilrcpc:RCpc2 asimddp:DotProd sha3:SHA3 jscvt:JSCVT asimdrdm:RDM fcma:FCMA asimdhp:FP16 \
             asimdfhm:FHM; do
      grep -m1 ^Features /proc/cpuinfo 2>/dev/null | grep -qw "${i%:*}" && M1="$M1 ${i#*:}"
    done
    [ -z "$M1" ] || echo "limit a64-m1: the CPU has$M1, so the tests run these instructions without the emulation";;
  esac
  [ $MACHO_RUN_ARCH = arm64 ] && TABLE="$TABLE
a64-pauth-fail a64-pauth-fail 0
a64-m1-faults a64-m1-faults 0
a64-m1-threads a64-m1-threads 0 -- --timeout 120
a64-m1-threads+green a64-m1-threads 0 -- --green-threads --timeout 120"
fi
case $MACHO_RUN_ARCH in armv6 | armv7 | armv7s | armv7k)
  # The thread-local variables of Darwin on 32-bit ARM: ld64 needs iOS 9 (watchOS 2) for them.
  TABLE="$TABLE
tlv a64-tlv 0
thr-sjlj thr-sjlj 0 -- --timeout 60"
  if [ $MACHO_RUN_ARCH = armv7k ]; then TLV_TARGET=armv7k-apple-watchos2.0 TLV_MIN=2.0; else TLV_TARGET=$MACHO_RUN_ARCH-apple-ios9.0 TLV_MIN=9.0; fi;;
esac
if [ $MACHO_RUN_ARCH = arm64_32 ]; then
  # ILP32 on AArch64: the checks that only apply to 4 byte pointers.
  TABLE="$TABLE
ilp32 a32-ilp32 0
highfetch a32-highfetch 0
tls a32-tls 0"
  # The helper of --native does not cut these arguments.
  [ -n "$NATIVE_OPT" ] || TABLE="$TABLE
upper a32-upper 0
upper+green a32-upper 0 -- --green-threads"
fi
if [ $MACHO_RUN_ARCH = x86_64 ]; then
  # x86_64 (simulators and Mac Catalyst): one mode. 121 is a CPU exception that is no memory fault.
  TABLE='
exit0 exit0 0
exit3 exit3 3
retmain retmain 5
abort abort 134
undef x86-undef 111
bkpt x86-bkpt 121
div0 x86-div0 121
nullread nullread 112
nullwrite nullwrite 113
jump0 jump0 114
writetext writetext 115
loop loop 117 -- --timeout 1
stackoverflow stackoverflow 112 113
guards guards 112
print print 0
vm x86-vm 0
sse x86-sse 0
int128 x86-int128 0
setjmp a64-setjmp 0
varargs a64-varargs 0
fp a64-fp 0
x87 x86-x87 0
tls x86-tls 0
spawn-self spawn-self 51
commpage x86-commpage 0
movaps x86-movaps 121~0 112
'
  if [ -n "$NATIVE_OPT" ]; then   # a fault is a signal: SIGSEGV is 112 for every kind of memory fault
    TABLE=$(echo "$TABLE" | sed -E 's/^((nullwrite|jump0|writetext) [^ ]+) [0-9]+/\1 112/')
  fi
fi
if [ $MACHO_RUN_ARCH = i386 ]; then
  # i386 (macOS): the x86_64 tests without __int128, the comm page and ___chkstk_darwin (Clang calls no stack
  # probe on i386).
  TABLE='
exit0 exit0 0
exit3 exit3 3
retmain retmain 5
abort abort 134
undef x86-undef 111
bkpt x86-bkpt 121
div0 x86-div0 121
nullread nullread 112
nullwrite nullwrite 113
jump0 jump0 114
writetext writetext 115
loop loop 117 -- --timeout 1
stackoverflow stackoverflow 112 113
guards guards 112
print print 0
vm x86-vm 0
sse x86-sse 0
setjmp a64-setjmp 0
varargs a64-varargs 0
fp a64-fp 0
tls x86-tls 0
spawn-self spawn-self 51
movaps x86-movaps 121~0
i386-stack i386-stack 0
i386-cpu i386-cpu 0
i386-cpu-coreduo i386-cpu 0 -- --cpu coreduo --env CPU=coreduo
libc-posix-misc libc-posix-misc 0
i386-tsd i386-tsd 0 -- --timeout 60
'
  # Natively the host CPU runs the program: a misaligned movaps faults (SIGSEGV), and --cpu does not change cpuid.
  if [ -n "$NATIVE_OPT" ]; then
    TABLE=$(echo "$TABLE" | sed -E 's/^(movaps x86-movaps) 121~0$/\1 112/' | grep -v '^i386-cpu-coreduo ')
  fi
fi
if [ $KIND = arm64 ] || [ $KIND = arm64_32 ] || [ $KIND = x86_64 ]; then
  TABLE="$TABLE
libc-posix-misc libc-posix-misc 0
chkstk chkstk 0
chkstk-plain chkstk 0 -- --env MODE=plain
chkstk-hole chkstk 112 -- --env MODE=hole"
fi
# Output compared with what macOS 26 printed (<name>.expected). The programs print long values of 64 bits.
if [ $KIND = arm64 ] || [ $KIND = x86_64 ]; then
  TABLE="$TABLE
number-parse number-parse 0
printf-scanf printf-scanf 0
sock-darwin sock-darwin 0
mb-codesets mb-codesets 0 -- --timeout 600
mb-classes mb-classes 0 -- --timeout 600
char-rdev char-rdev 0
mincore-pages mincore-pages 0
malloc-classes malloc-classes 0
stack-sizes stack-sizes 0
mmap-fixed-replace mmap-fixed-replace 0
pty pty 0 -- --timeout 60
pty-fork pty-fork 0 -- --timeout 60
pty-ctty pty-ctty 0 -- --timeout 60
pty-pgrp pty-pgrp 0 -- --timeout 60
attrlist attrlist 0 -- --timeout 60
attrlist-volume attrlist-volume 0 -- --timeout 60
attrlist-bulk attrlist-bulk 0 -- --timeout 60
sysv-ipc sysv-ipc 0 -- --timeout 60
libc-darwin-io libc-darwin-io 0 -- --timeout 60"
fi
# MAP_JIT memory and the JIT write-protection functions (GCC's heap trampolines for nested functions).
if [ $KIND = arm64 ] || [ $KIND = x86_64 ]; then
  TABLE="$TABLE
jit-write jit-write 0"
fi
# Threads (the loader switches between the guest threads, see README).
TABLE="$TABLE
abort-flush abort-flush 134
arc4random arc4random 0
fmt fmt 0 -- --timeout 300
libc-rand libc-rand 0
libc-sort libc-sort 0
readdir readdir 0
spawn-host spawn-host 0 -- --timeout 60
exec-long-args exec-long-args 0 -- --timeout 60
exec-e2big exec-e2big 0 -- --timeout 60 --env PAGE=@PAGE@
fork-exec fork-exec 0 -- --timeout 60
exec-children exec-children 0 -- --timeout 60
open-limit open-limit 0 -- --timeout 120
mkstemp mkstemp 0
libc-posix-extra libc-posix-extra 0
libc-match-uuid libc-match-uuid 0
libc-getdate libc-getdate 0
bsd-compat bsd-compat 0
getopt-long getopt-long 0
args-layout args-layout 0 -- --env A=1 --env BB=22
stack-min stack-min 0
netdb-services netdb-services 0
posix-ids-netdb posix-ids-netdb 0
posix-fileproc posix-fileproc 0
sock-reset sock-reset 0
waitid-nowait waitid-nowait 0
thr-id-fork thr-id-fork 0
sockatmark sockatmark 0
mach-wait mach-wait 0
flock-signal flock-signal 0
exec-shebang exec-shebang 0
cpu-time cpu-time 0
exec-path-chdir exec-path-chdir 0
children-time children-time 0 -- --timeout 120
timer-exit timer-exit 0
opendir-fifo opendir-fifo 0 -- --timeout 30
pipe-writer-eof pipe-writer-eof 0
poll-closed poll-closed 0 -- --timeout 30
open-fifo open-fifo 0 -- --timeout 30
fd-upper-bits fd-upper-bits 0
shm-processes shm-processes 0
pipe2 pipe2 0
unix-shutdown unix-shutdown 0
unix-reset unix-reset 0
udp-options udp-options 0
exec-reused-stdin exec-reused-stdin 0 -- --timeout 60
fd-getpath fd-getpath 0
loader-fds loader-fds 0 -- --timeout 60
interfaces interfaces 0
thread-policy thread-policy 0
spawn-chdir spawn-chdir 0 -- --timeout 60
strftime strftime 0
chdir chdir 0
fs-stat fs-stat 0
fs-at fs-at 0
fs-fcntl fs-fcntl 0
fs-close-std fs-close-std 0
fs-std-seek fs-std-seek 0
libc-passwd-zone libc-passwd-zone 0
libc-shell-calls libc-shell-calls 0
fs-dir fs-dir 0
fs-errno fs-errno 0
mach-host mach-host 0
libc-malloc libc-malloc 0
free-zero free-zero 0
mincore mincore 0
libc-conf libc-conf 0
qsort-order qsort-order 0
qsort-calls qsort-calls 0
host-cpu-type host-cpu-type 0
stubs stubs 0
net net 0 -- --timeout 60
kqueue kqueue 0 -- --timeout 60
kqueue-clear kqueue-clear 0 -- --timeout 120
kqueue-eintr kqueue-eintr 0 -- --timeout 60
kqueue-eintr-threads kqueue-eintr 0 -- --timeout 60 --env THREADS=1
kqueue-fork kqueue-fork 0 -- --timeout 60
kqueue-turns kqueue-turns 0 -- --timeout 20
thr-mutex thr-mutex 0 -- --timeout 60
libc-pthread libc-pthread 0 -- --timeout 60
thr-cond thr-cond 0 -- --timeout 60
thr-barrier thr-barrier 0 -- --timeout 60
thr-cas thr-cas 0 -- --timeout 60
thr-excl thr-excl 0 -- --timeout 60
thr-join thr-join 0 -- --timeout 60
thr-tls thr-tls 0 -- --timeout 60
tls-table tls-table 0 -- --timeout 60
thr-key-dtor thr-key-dtor 0 -- --timeout 60
tlv-dtor-order tlv-dtor-order 0 -- --timeout 60
thr-fp thr-fp 0 -- --timeout 60
thr-preempt thr-preempt 0 -- --timeout 60 --env ROUNDS=400 --slice 1500
thr-many thr-many 0 -- --timeout 60
thr-deadlock thr-deadlock 122 -- --timeout 60
thr-end thr-end 0 -- --timeout 60
thr-signal-state thr-signal-state 0 -- --timeout 60
thr-wait thr-wait 0 -- --timeout 60
thr-fds thr-fds 0 -- --timeout 60
pthread-shared pthread-shared 0 -- --timeout 60
sig-locks sig-locks 0 -- --timeout 60
thr-sleep thr-sleep 0 -- --timeout 60
thr-sync-api thr-sync-api 0 -- --timeout 60
thr-thread-api thr-thread-api 0 -- --timeout 60
thr-cancel thr-cancel 0 -- --timeout 60
thr-once-cancel thr-once-cancel 0 -- --timeout 30
thr-stress thr-stress 0 -- --timeout 120
thr-libc-turns thr-libc-turns 0 -- --timeout 30 --slice 1000
thr-atfork thr-atfork 0 -- --timeout 60
thr-create-fail thr-create-fail 0 -- --timeout 60
thr-create-limit thr-create-limit 0 -- --timeout 60
thr-fork-locks thr-fork-locks 0 -- --timeout 120
thr-fork-tls thr-fork-tls 0 -- --timeout 30
thr-zones thr-zones 0 -- --timeout 120
time-zone time-zone 0 -- --timeout 60 --env WINTER=@WINTER@ --env SUMMER=@SUMMER@
time-format time-format 0 -- --timeout 60
time-calendar time-calendar 0
time-zonefile time-zonefile 0
clock-macos clock-macos 0
os-version os-version 0 -- --timeout 60
system-version system-version 0 -- --timeout 60
clock clock 0 -- --timeout 60 --env NOW=@NOW@
commoncrypto-digest commoncrypto-digest 0 -- --timeout 120
commoncrypto-cryptor commoncrypto-cryptor 0 -- --timeout 300
commoncrypto-gcm commoncrypto-gcm 0 -- --timeout 300
commoncrypto-gcm-stream commoncrypto-gcm-stream 0 -- --timeout 300
xattr xattr 0 -- --timeout 60 --env XDIR=@OUT@
proc-sysctl proc-sysctl 0 -- --timeout 60
copyfile-fsstat copyfile-fsstat 0 -- --timeout 60 --env XDIR=@OUT@
clock-fixed clock 0 -- --timeout 60 --fixed-clock --env FIXED=1
cpus cpus 0 -- --timeout 60 --env CPUS=@CPUS@
sysinfo sysinfo 0 -- --timeout 60 --env CPUS=@CPUS@@HOSTENV@
mach-info mach-info 0 -- --timeout 120 --env CPUS=@CPUS@
sysctl-lookup sysctl-lookup 0 -- --timeout 120 --max-insns 100000000
mach-sem mach-sem 0 -- --timeout 60
sem-posix sem-posix 0 -- --timeout 60
thr-exit-fault thr-exit 112 -- --timeout 60 --env MODE=fault
thr-exit-abort thr-exit 134 -- --timeout 60 --env MODE=abort
thr-exit-exit thr-exit 3 -- --timeout 60 --env MODE=exit
thr-exit-main thr-exit 0 -- --timeout 60 --env MODE=main
thr-exit-mainexit thr-exit 7 -- --timeout 60 --env MODE=mainexit
pthread-exit pthread-exit 0 -- --timeout 60
dispatch-exit dispatch-exit 0 -- --timeout 120
thr-malloc thr-malloc 0 -- --timeout 120
bigheap bigheap 0 -- --timeout 300
madvise madvise 0
thr-atomic thr-atomic 0 -- --timeout 120
thr-tlsmany thr-tlsmany 0 -- --timeout 120
thr-live thr-live 0 -- --timeout 300 --env N=@LIVE@ @LIMIT@
dispatch-many dispatch-many 0 -- --timeout 300 --env N=64"
# Process, terminal and system functions (libc/process/daemon.c, signal-xsi.c, process-query.c and others).
TABLE="$TABLE
libc-process-bsd libc-process-bsd 0 -- --timeout 60
libc-process-mac libc-process-mac 0 -- --timeout 60
libc-process-aio libc-process-aio 0 -- --timeout 60
libc-process-notify libc-process-notify 0 -- --timeout 60
libc-process-darwin libc-process-darwin 0 -- --timeout 60
libc-aio-darwin libc-aio-darwin 0 -- --timeout 60"
# libdispatch (dispatch/libdispatch) and the libSystem functions of Xcode's ld
TABLE="$TABLE
thr-dispatch thr-dispatch 0 -- --timeout 120
thr-blocks thr-blocks 0 -- --timeout 120
dispatch-queues dispatch-queues 0 -- --timeout 120
dispatch-mach dispatch-mach 0 -- --timeout 120
dispatch-fds dispatch-fds 0 -- --timeout 120
poll-timeout poll-timeout 0 -- --timeout 30
ld-libc ld-libc 0
errno-strings errno-strings 0
string-funcs string-funcs 0
string-words string-words 0
string-mem string-mem 0 -- --timeout 120@CPUFEATURES@
string-str string-str 0 -- --timeout 120@CPUFEATURES@
string-own-memmove string-own-memmove 0
string-own-memcpy string-own-memcpy 0
sha-blocks sha-blocks 0 -- --timeout 300@CPUFEATURES@
stdio-file stdio-file 0 -- --timeout 60
stdio-pipe stdio-pipe 0 -- --timeout 60
stdio-exit stdio-exit 0 -- --timeout 60
stdio-thread stdio-thread 0 -- --timeout 120
stdio-locks stdio-locks 0 -- --timeout 60
thr-files thr-files 0 -- --timeout 60"
# thr-fork-tls and tls-table have __thread variables, which these targets have from iOS 9 on only (the test tlv).
case $MACHO_RUN_ARCH in armv6 | armv7 | armv7s | armv7k) TABLE=$(echo "$TABLE" | grep -vE '^(thr-fork-tls|tls-table) ');; esac
# The iPhoneOS 4.2 SDK (armv6) lacks most of what dispatch-queues uses (block objects, queue-specific data).
[ $MACHO_RUN_ARCH = armv6 ] && TABLE=$(echo "$TABLE" | grep -v '^dispatch-queues \|^dispatch-mach \|^dispatch-fds ')
# Processes without fork (both modes): descriptor inheritance, posix_spawn, wait, ids and limits
TABLE="$TABLE
proc-fds proc-fds 0 -- --timeout 60
proc-spawn proc-spawn 0 -- --timeout 60
proc-wait proc-wait 0 -- --timeout 60
wait-group wait-group 0 -- --timeout 30
nocldwait-reap nocldwait-reap 0 -- --timeout 120
proc-ids proc-ids 0 -- --env UID=@UID@ --env EUID=@EUID@ --env GID=@GID@ --env EGID=@EGID@ --env GROUPS=@GROUPS@ --env NOFILE=@NOFILE@ --env NOFILE_MAX=@NOFILE_MAX@ --env CPU=@CPU@"
# Mach IPC (libc/mach/mach-ipc.c): in one process, and between a parent and its child (posix_spawn, or fork).
TABLE="$TABLE
mach-ipc mach-ipc 0 -- --timeout 60
mach-ipc-proc mach-ipc-proc 0 -- --timeout 60
mach-ipc-fork mach-ipc-proc 0 -- --timeout 60 --env MODE=fork
mach-ipc-rights mach-ipc-rights 0
mach-ipc-blocked mach-ipc-blocked 0 -- --timeout 120
mach-ipc-moved mach-ipc-moved 0
mach-ipc-destroy mach-ipc-destroy 0
mach-sets mach-sets 0 -- --timeout 120$GREEN_OPT
mach-timeout mach-timeout 0"
# The watchOS SDK marks mach_msg unavailable.
case $MACHO_RUN_ARCH in armv7k|arm64_32) TABLE=$(echo "$TABLE" | grep -v '^mach-ipc\|^mach-sets\|^mach-timeout\|^dispatch-mach');; esac
# Signals to handlers of the guest (src/loader/signals/signals.cpp). signals-term ends by SIGTERM: 128 + 15.
TABLE="$TABLE
signals signals 0 -- --timeout 60
signals-alarm signals 0 -- --timeout 60 --env MODE=alarm
signals-fault signals 0 -- --timeout 60 --env MODE=fault
signals-altstack signals 0 -- --timeout 60 --env MODE=altstack
signals-host signals 0 -- --timeout 60 --env MODE=host
signals-term signals 143 -- --timeout 60 --env MODE=term
signals-threadkill signals 0 -- --timeout 120 --env MODE=threadkill
sigflags sigflags 0 -- --timeout 60
sigdefault sigdefault 0 -- --timeout 300
sigwait-outside sigwait-outside 0 -- --timeout 60
vector-io vector-io 0 -- --timeout 60
mmap-lock mmap-lock 0 -- --timeout 60
pselect-signal pselect-signal 0 -- --timeout 60
select-hangup select-hangup 0 -- --timeout 60
poll-sibling poll-sibling 0 -- --timeout 90
accept-nosigpipe accept-nosigpipe 0 -- --timeout 60
pwrite-append pwrite-append 0 -- --timeout 60
datagram-full datagram-full 0 -- --timeout 60
getpath-deleted getpath-deleted 0 -- --timeout 60
vm-large vm-large 0 -- --timeout 120
kevent-turns kevent-turns 0 -- --timeout 60
large-transfer large-transfer 0 -- --timeout 120
sigchld sigchld 0 -- --timeout 60
nocldwait nocldwait 9 -- --timeout 60
sleep-child sleep-child 0 -- --timeout 60
sigpipe sigpipe 0 -- --timeout 60
sigpipe-default sigpipe 141 -- --timeout 60 --env MODE=default"
# Waits of hours and days: only where the clock of the program jumps to the end of them.
if [ $REAL = 0 ] && [ $MACHO_RUN_ARCH != armv6 ]; then
  TABLE="$TABLE
long-waits long-waits 0 -- --timeout 120
long-waits-fixed long-waits 0 -- --timeout 120 --fixed-clock --env FIXED=1"
fi
# Calls that wait for another thread of the program, also after a part of their work (core/call-workers.cpp).
TABLE="$TABLE
spawn-fifo spawn-fifo 0 -- --timeout 30
thread-waits thread-waits 0 -- --timeout 60
close-waiting close-waiting 0 -- --timeout 60
short-transfer short-transfer 0 -- --timeout 120"
# A sigwait that no signal can end. Real threads wait for ever.
if [ $REAL = 0 ]; then
  TABLE="$TABLE
sigwait-none sigwait-outside 122 -- --timeout 60 --env MODE=none"
fi
# Signals that interrupt blocking calls: EINTR, or a restart with SA_RESTART, compared with macOS 26
# (sig-eintr.expected). THREADS=1 keeps a second thread alive, so that the green threads take turns.
TABLE="$TABLE
sig-eintr sig-eintr 0 -- --timeout 120
sig-eintr-threads sig-eintr 0 -- --timeout 120 --env THREADS=1
sig-nowait sig-nowait 0"
# The math library (libc/libm) and the floating-point environment
TABLE="$TABLE
libm-math libm-math 0
libm-fenv libm-fenv 0
libm-complex libm-complex 0
libm-macos libm-macos 0"
# Regular expressions (libc/regex).
TABLE="$TABLE
regex regex 0"
# Memory (syscalls/memory/): mprotect, file mappings, MAP_FIXED, and accesses that the protection forbids. Unicorn
# reports them as protection faults (115), --native as SIGSEGV (112).
TABLE="$TABLE
mem-protect mem-protect 0
mem-file mem-file 0
mem-file-offset mem-file-offset 0
mem-guard-ok mem-guard 0 -- --env MODE=ok
mem-guard-read mem-guard 115 -- --env MODE=read
mem-guard-write mem-guard 115 -- --env MODE=write
mem-guard-none mem-guard 115 -- --env MODE=none
mem-guard-exec mem-guard 115 -- --env MODE=exec
fault-again fault-again 0 -- --timeout 120
fault-border fault-border 0
protected-buffers protected-buffers 0
file-ends file-ends 0
private-file private-file 0
private-file-kept private-file-kept 0
code-again code-again 0
many-mappings many-mappings 0 -- --timeout 120
host-mappings host-mappings 0 -- --timeout 120"
[ -n "$NATIVE_OPT" ] && TABLE=$(echo "$TABLE" | sed -E 's/^(mem-guard-[a-z]+ mem-guard) 115 /\1 112 /')
# The address space as AddressSanitizer sees it (syscalls/memory/vm-region.cpp): mach_vm_region_recurse, the limits of
# task_info, MAP_FIXED far from the range of mmap. vm-region-far reserves a terabyte as the shadow memory of ASan
# does.
TABLE="$TABLE
vm-region vm-region 0
vm-region-far vm-region 0 -- --timeout 60 --env FAR=40"
# A reservation of 4 TB, parts of which are mapped, protected and unmapped (the allocator of ASan).
TABLE="$TABLE
vm-reserve vm-reserve 0 -- --timeout 30"
# The mappings of ThreadSanitizer (100 TB), and access to parts of those without access.
if [ $KIND = x86_64 ]; then
  TABLE="$TABLE
mmap-reserve mmap-reserve 0 -- --timeout 60"
fi
# Where mmap puts the mappings of a 64-bit program, and a MAP_FIXED mapping that crosses the end of its range.
TABLE="$TABLE
mem-layout mem-layout 0 -- --timeout 60"
# The memfds that the memory of --native comes from: several with real threads, one with green threads.
TABLE="$TABLE
mem-backings mem-backings 0 -- --timeout 60 --env EXPECT=$([ -z "$NATIVE_OPT" ] && echo 0 || { [ $REAL = 1 ] && echo 16 || echo 1; })
huge-pages huge-pages 0 -- --timeout 60 --env EXPECT=$([ -z "$NATIVE_OPT" ] && echo 0 || echo 1)"
# Thread lists and thread_suspend for LeakSanitizer (libc/mach/mach.c).
TABLE="$TABLE
mach-threads mach-threads 0
thread-suspend thread-suspend 0 -- --timeout 120"
# thread_set_state on a thread that waits in a call: which registers the call still writes.
TABLE="$TABLE
thread-state-waits thread-state-waits 0
raise-yields raise-yields 0 -- --timeout 60"
# A signal handler for a fault inside an IT block of 32-bit ARM.
TABLE="$TABLE
it-block-fault it-block-fault 0"
# The direction flag of x86 where a signal handler starts.
TABLE="$TABLE
signal-direction-flag signal-direction-flag 0"
# File offsets that do not fit into a 32-bit page number.
TABLE="$TABLE
mmap-far-offset mmap-far-offset 0"
# Where the reservation of an arm64 exclusive load ends. The native helper of arm64 emulates it where unaligned.
TABLE="$TABLE
exclusive-reservation exclusive-reservation 0 -- --timeout 60 --env UNALIGNED=$([ -z "$NATIVE_OPT" ] && [ "$EMULATOR" = --unicorn ] && echo 0 || echo 1) --env FOREIGN=$([ $REAL = 1 ] && [ "$EMULATOR" = --dynarmic ] && echo 0 || echo 1)$([ -n "$NATIVE_OPT" ] && echo " --env MACHO_RUN_PATCH=0")"
# Instruction aborts of arm64.
TABLE="$TABLE
exec-fault exec-fault 0"
# Many first writes to private mappings at one address.
TABLE="$TABLE
mmap-write-again mmap-write-again 0"
# thread_suspend, signals and fork with threads that read the clock, yield or wake without a pause.
TABLE="$TABLE
thread-frequent-calls thread-frequent-calls 0 -- --timeout 120"
# A signal of the host for a child of fork and for its child.
TABLE="$TABLE
fork-chain fork-chain 0"
# Private file mappings of a process that the child of a vfork forks.
TABLE="$TABLE
vfork-fork-maps vfork-fork-maps 0"
# mmap of a vfork child beside one of its parent.
TABLE="$TABLE
vfork-mmap-files vfork-mmap-files 0"
# open() with O_TRUNC and a lock.
TABLE="$TABLE
open-lock-truncate open-lock-truncate 0"
# Options of a socket that its copies share.
TABLE="$TABLE
socket-copies socket-copies 0"
# The file actions of POSIX_SPAWN_SETEXEC, and a call that fails.
TABLE="$TABLE
spawn-setexec spawn-setexec 0"
# Sizes in system calls that no buffer can have.
TABLE="$TABLE
huge-sizes huge-sizes 0"
# The two forms of the errors of __ulock_wait and __ulock_wake.
TABLE="$TABLE
ulock-errno ulock-errno 0"
# EV_CLEAR: the end of a TCP connection is one event.
TABLE="$TABLE
kqueue-eof-once kqueue-eof-once 0 -- --timeout 120"
# A signal that a thread which blocks it takes from the host first.
TABLE="$TABLE
signal-masked-collect signal-masked-collect 0 -- --timeout 60"
# The functions of the native helper that replace system calls (mrun_direct). Only the x86_64 runtime has the pointers to
# them, and they are set for programs with real threads.
if [ $KIND = x86_64 ]; then
  TABLE="$TABLE
direct-calls direct-calls 0 -- --timeout 120$([ $REAL = 1 ] && echo " --env EXPECT=direct")"
fi
# The same: the process id, and the copy of the signal mask for setjmp and longjmp.
TABLE="$TABLE
process-id process-id 0 -- --timeout 120
signal-mask-jumps signal-mask-jumps 0 -- --timeout 120$([ $KIND = x86_64 ] && [ $REAL = 1 ] && echo " --env EXPECT=shared")"
# arc4random is a generator in the program.
TABLE="$TABLE
random-numbers random-numbers 0 -- --timeout 120"
# No wake calls for nobody, and no lost wakeup.
TABLE="$TABLE
wake-without-waiters wake-without-waiters 0 -- --timeout 120 --env FORK_IN_WAIT=1$([ $KIND = x86_64 ] && [ $REAL = 1 ] && echo " --env EXPECT=direct")"
# File calls without SIGSYS and the socket, also with a handler, new registers or a wait in the middle. With one CPU the
# loader does not poll, and all calls raise SIGSYS.
TABLE="$TABLE
direct-file-calls direct-file-calls 0 -- --timeout 120$([ $KIND = x86_64 ] && [ $REAL = 1 ] && [ "$(env -u OMP_NUM_THREADS -u OMP_THREAD_LIMIT nproc)" != 1 ] && echo " --env EXPECT=direct")"
# Threads that ask for a mutex get it, although another one locks and unlocks it without a pause.
TABLE="$TABLE
mutex-fairness mutex-fairness 0 -- --timeout 120"
# A thread that makes calls back to back does not keep the others from running (--native --green-threads).
TABLE="$TABLE
thread-calls thread-calls 0 -- --timeout 120"
# fork while the timer thread of the loader holds its locks.
TABLE="$TABLE
fork-timer fork-timer 0 -- --timeout 120"
# A fast timer while the program is mostly in the C library.
TABLE="$TABLE
timer-threads timer-threads 0 -- --timeout 60"
# Atomic accesses that are not aligned. Unicorn reports most of them as an alignment fault.
if [ $KIND = arm64 ] && { [ -n "$NATIVE_OPT" ] || [ "$EMULATOR" != --unicorn ]; }; then
  TABLE="$TABLE
unaligned-atomics unaligned-atomics 0 -- --timeout 60$([ -n "$NATIVE_OPT" ] || echo " --env NOBORDER=1")"
fi
# An unaligned access that ends in SIGBUS. The native helper of arm64 emulates it where the CPU has no LSE2.
if [ $KIND = arm64 ]; then
  TABLE="$TABLE
sigbus-unaligned sigbus-unaligned 0"
fi
# MAP_SHARED memory of a parent and its children; the copy that a child gets; fork with threads and signals.
TABLE="$TABLE
fork-shared-memory fork-shared-memory 0 -- --timeout 60
fork-copy fork-copy 0 -- --timeout 60
fork-many fork-many 0 -- --timeout 120
fork-signals fork-signals 0 -- --timeout 120
wait-signals wait-signals 0 -- --timeout 60
fork-threads fork-threads 0 -- --timeout 120
exec-format exec-format 0 -- --timeout 60
sigq sigq 0 -- --timeout 60
signal-blocked signal-blocked 0 -- --timeout 60"
# execve that fails in the host. BUSY=1 makes only the call of Linux fail, which native mode with real threads does not
# survive (the helper has ended by then).
BUSY=; [ "$(uname -s)" = Linux ] && { [ -z "$NATIVE_OPT" ] || [ $REAL = 0 ]; } && BUSY=" --env BUSY=1"
TABLE="$TABLE
exec-fails exec-fails 0 -- --timeout 60$BUSY"
# A read that waits while the descriptor limit is 0. Green threads need a descriptor to wait.
[ $REAL = 1 ] && TABLE="$TABLE
read-no-descriptors read-no-descriptors 0 -- --timeout 30"
# vfork shares the memory with --native, with green threads only while the program has one thread.
VFORK=copy; [ -n "$NATIVE_OPT" ] && { VFORK=real; [ "${MACHO_RUN_GREEN:-0}" = 1 ] && VFORK=green; }
TABLE="$TABLE
vfork vfork 0 -- --timeout 120 --env EXPECT=$VFORK"
# The wait status of a child that a fault or a signal ends, for fork and posix_spawn (Machine::exitWith).
TABLE="$TABLE
wait-fault wait-fault 0 -- --timeout 120"
# The memory of setenv, unsetenv and putenv.
TABLE="$TABLE
setenv-memory setenv-memory 0 -- --timeout 120 --env KEEP=original"
# The watchOS SDK marks these calls unavailable.
case $MACHO_RUN_ARCH in armv7k|arm64_32) TABLE=$(echo "$TABLE" | grep -vE '^(mach-threads|thread-suspend|thread-state-waits|thread-frequent-calls|thread-policy) ');; esac
# The guard exception setting that AddressSanitizer turns off at startup (libc/mach/mach.c).
TABLE="$TABLE
mach-exc-guard mach-exc-guard 0"
# Read or write in the exception state of a SIGSEGV (signals/signals.cpp), which ASan reports.
TABLE="$TABLE
fault-access fault-access 0"
# The calls of the ASan runtime of Xcode's clang that LLVM's does not import (libc/system/sandbox.c and others).
TABLE="$TABLE
asan-ios-calls asan-ios-calls 0"
# syslog with LOG_PERROR (libc/log/syslog.c).
TABLE="$TABLE
syslog syslog 0"
# getcontext, makecontext and swapcontext (libc/thread/ucontext.c).
TABLE="$TABLE
ucontext ucontext 0"
# Threads on stacks of the program: SA_ONSTACK and contexts (mrun_tself in libc/thread/pthread-stubs.c).
TABLE="$TABLE
thr-foreign-stack thr-foreign-stack 0 -- --timeout 60"
# IP_PKTINFO and IPV6_PKTINFO in sendmsg and recvmsg.
TABLE="$TABLE
udp-pktinfo udp-pktinfo 0"
# connectx (libc/net/sockets.c).
TABLE="$TABLE
connectx connectx 0"
# The short path of strtod (libc/stdlib/strtod.c) against the long one.
TABLE="$TABLE
strtod-short strtod-short 0 -- --timeout 120$([ "$MODE_OPT" = "--unicorn --clean-env" ] && echo " --env UNICORN=1")"
# getaddrinfo of a numeric address of the other family (src/loader/syscalls/network/name-lookup.cpp).
TABLE="$TABLE
gai-numeric gai-numeric 0"
# Descriptors in flight above the descriptor limit (src/loader/cpu/native).
TABLE="$TABLE
fd-inflight fd-inflight 0 -- --timeout 60"
# The signal mask that execv passes on (src/loader/signals/signals.cpp).
TABLE="$TABLE
exec-sigmask exec-sigmask 0 -- --timeout 60"
if [ $MACHO_RUN_ARCH = x86_64 ]; then   # Darwin's thread data at %gs (libc/thread/pthread-stubs.c, the helper, cpu/unicorn)
  TABLE="$TABLE
x86_64-tsd x86_64-tsd 0 -- --timeout 60"
fi
# Locales, multibyte characters, wide characters and iconv (libc/locale/locale.c and the files next to it). locale-wide is
# compared with the output of the same program on the host, locale-mac1 and locale-mac2 with what macOS 26 prints
# (locale-mac1 except the LC_TIME strings of de_DE).
if [ $MACHO_RUN_ARCH != armv6 ]; then
  TABLE="$TABLE
locale-api locale-api 0
locale-env-lang locale-env 0 -- --env MODE=lang --env LANG=en_US.UTF-8 --env LC_CTYPE=C
locale-env-all locale-env 0 -- --env MODE=all --env LC_ALL=C.UTF-8 --env LANG=de_DE.UTF-8 --env LC_CTYPE=C
locale-env-bad locale-env 0 -- --env MODE=bad --env LANG=xx_YY.ISO8859-1
locale-env-empty locale-env 0 -- --env MODE=empty --env LANG=
locale-env-category locale-env 0 -- --env MODE=category --env LANG=en_US.UTF-8
locale-mb locale-mb 0
locale-mac1 locale-mac1 0
locale-mac2 locale-mac2 0
locale-numeric locale-numeric 0
locale-time locale-time 0 -- --env TZ=UTC
locale-iconv locale-iconv 0
locale-wide locale-wide 0
locale-coll locale-coll 0 -- --timeout 120
locale-xfrm locale-xfrm 0 -- --timeout 120
wprintf wprintf 0
wide-printf wide-printf 0
wide-scanf wide-scanf 0
wide-stream wide-stream 0
wide-memstream wide-memstream 0
wide-locale wide-locale 0"
fi
# The code sets of iconv (libc/locale/iconv.c). The .expected files are compared with macOS 26, see the sources for the
# differences.
TABLE="$TABLE
iconv-cases iconv-cases 0
iconv-utf8mac iconv-utf8mac 0
iconv-map iconv-map 0 -- --timeout 900"
# malloc: the limits of the size classes, threads that share a cache, blocks that another thread frees, fork and signals.
# malloc-stress has more threads than there are caches.
# With +heapcheck, the objects of $RT/heapcheck replace the heap: malloc_zone_statistics checks all its lists there, and
# malloc-held stops a thread while it holds a cache.
# With SHARED_CACHES=1, no thread has a cache for itself, as on a host without membarrier.
TABLE="$TABLE
malloc-blocks malloc-blocks 0
malloc-blocks+heapcheck malloc-blocks 0
malloc-held+heapcheck malloc-held 0 -- --timeout 120"
for i in malloc-handoff malloc-collision malloc-fork malloc-signal malloc-stress; do TABLE="$TABLE
$i $i 0 -- --timeout 120
$i+heapcheck $i 0 -- --timeout 120"; done
# The end of a thread with thread-local variables, seen through a hook of these objects.
[ $MACHO_RUN_ARCH = x86_64 ] && TABLE="$TABLE
tls-end+heapcheck tls-end 0 -- --timeout 60"
[ $REAL = 1 ] && for i in malloc-held malloc-collision malloc-fork malloc-stress; do TABLE="$TABLE
$i+shared+heapcheck $i 0 -- --timeout 120 --env SHARED_CACHES=1"; done
# The malloc zones and the other libSystem calls that the sanitizer runtimes import (libc/malloc/malloc-zone.c and the files
# named by content next to it). The .expected files are the output on macOS 26.
TABLE="$TABLE
malloc-zone malloc-zone 0
pthread-introspection pthread-introspection 0 -- --timeout 60
os-log os-log 0
libsystem-tsan libsystem-tsan 0
xpc-reply xpc-reply 0 -- --timeout 60
dispatch-after dispatch-after 0 -- --timeout 60
passwd-group passwd-group 0 -- --env PWNAME=@PWNAME@ --env PWDIR=@PWDIR@ --env PWSHELL=@PWSHELL@ --env GRNAME=@GRNAME@
libsystem-extra libsystem-extra 0 -- --timeout 60"
if [ $MACHO_RUN_ARCH = x86_64 ] && [ "$MACHO_RUN_PLATFORM" = macos ]; then   # the names without $INODE64
  TABLE="$TABLE
stat-legacy stat-legacy 0"
fi
if [ "$MACHO_RUN_PLATFORM" = macos ]; then   # wordexp is unavailable in the other SDKs
  TABLE="$TABLE
wordexp wordexp 0 -- --timeout 60"
fi
# Strings, search and sort, BSD helpers and the atomics of before C11.
TABLE="$TABLE
libc-atomic-old libc-atomic-old 0 -- --timeout 60
libc-wchar-digits libc-wchar-digits 0
libc-strfmon libc-strfmon 0
libc-vis libc-vis 0
libc-fparseln libc-fparseln 0
libc-search libc-search 0
libc-sort-more libc-sort-more 0
libc-err libc-err 0
libc-bsd-helpers libc-bsd-helpers 0
libc-getcap libc-getcap 0"
# The __atomic_* functions of libSystem. iOS 4.2 (armv6) has none.
[ $MACHO_RUN_ARCH != armv6 ] && TABLE="$TABLE
atomic-library atomic-library 0 -- --timeout 120"
# Calls that behave differently on Darwin and Linux, or that Darwin adds. The .expected files are the output on macOS 27.
TABLE="$TABLE
time-local time-local 0
fnmatch-multibyte fnmatch-multibyte 0
printf-grouping printf-grouping 0
file-darwin file-darwin 0
stdio-darwin stdio-darwin 0
stdio-line-full stdio-line-full 0
thr-key-order thr-key-order 0
private-socket private-socket 0
quick-exit quick-exit 3
exec-argv0 exec-argv0 0
peer-closed peer-closed 0
sysctl-values sysctl-values 0"
# MACHO_RUN_HOSTTESTS=1 adds the checks of the host interface (file information, errno values, process creation). They
# are not part of the default run.
if [ "${MACHO_RUN_HOSTTESTS:-0}" = 1 ]; then
  TABLE="$TABLE
hostio hostio 0
process process 0 -- --env INHERITED=guest
fork-exit fork-exit 0 -- --timeout 20
pipe pipe 0 -- --timeout 60
net-fork net-fork 0 -- --timeout 60
exec-env exec-env 0 -- --timeout 60 --env INHERITED=guest
asan-ios-calls-fork asan-ios-calls 0 -- --timeout 60 --env FORK=1"
fi
if [ $MACHO_RUN_ARCH = x86_64 ] || [ $MACHO_RUN_ARCH = i386 ]; then   # no ldxr: lock cmpxchg
  TABLE=$(echo "$TABLE" | grep -v '^thr-excl ')
  TABLE="$TABLE
thr-lock x86-lock 0 -- --timeout 60"
fi
# --native on ARM: a fault is a signal, and SIGSEGV and SIGBUS are 112 (alignment faults are SIGBUS, and the
# kernel does not fault where Unicorn is told to, so the table accepts what the CPU does)
if [ -n "$NATIVE_OPT" ] && [ $MACHO_RUN_ARCH != x86_64 ]; then
  TABLE=$(echo "$TABLE" | sed -E 's/^((nullwrite|jump0|writetext) [^ ]+) [0-9]+/\1 112/; s/ 116~0/ 112 0/; s/ 116( |$)/ 112\1/')
fi
# Unicorn and the green threads of the native mode run on one CPU: fewer rounds for the stress tests.
if [ $REAL = 0 ]; then
  TABLE=$(echo "$TABLE" | sed -E 's/^(thr-malloc thr-malloc 0 -- --timeout 120)$/\1 --env ROUNDS=300/; s/^(thr-atomic thr-atomic 0 -- --timeout 120)$/\1 --env ROUNDS=3000/; s/^(thr-tlsmany thr-tlsmany 0 -- --timeout 120)$/\1 --env ITER=100/; s/^(thr-dispatch thr-dispatch 0 -- --timeout 120)$/\1 --env ROUNDS=300/; s/^(thr-blocks thr-blocks 0 -- --timeout 120)$/\1 --env ROUNDS=1000/; s/^open-limit .*/& --env ROUNDS=300/')
fi
# With real threads: more than 2 GB of blocks that one thread allocates and another one frees, and longer runs.
if [ $REAL = 1 ]; then
  TABLE=$(echo "$TABLE" | sed -E 's/^malloc-handoff malloc-handoff 0 .*/& --env BLOCKS=2500000/; s/^malloc-collision.*/& --env ROUNDS=200000/; s/^malloc-fork.*/& --env ROUNDS=100/; s/^malloc-stress.*/& --env ROUNDS=10 --env STEPS=2000/')
fi
# The threads of Unicorn take turns on one CPU.
if [ $REAL = 0 ]; then
  TABLE=$(echo "$TABLE" | sed -E 's/^(thr-end|thr-fds|thr-foreign-stack|pthread-shared|stdio-locks) .*/& --env TURNS=1/')
fi
# The green threads of the native mode are not switched inside the C library: the threads of thr-create-fail that spend
# their time in pthread_create keep the CPU for too long.
[ "${MACHO_RUN_GREEN:-0}" = 1 ] && TABLE=$(echo "$TABLE" | grep -v '^thr-create-fail ')
# Real threads cannot detect a deadlock: the time limit ends the run (117).
if [ $REAL = 1 ]; then
  TABLE=$(echo "$TABLE" | sed -E 's/^(thr-deadlock thr-deadlock) 122 -- --timeout 60/\1 117 -- --timeout 3/; s/^(thr-sleep thr-sleep 0 -- --timeout 60)$/\1 --env REAL=1/')
fi
# Natively the timer ends the turns of the green threads: shorter turns and more work than under Unicorn.
if [ -n "$NATIVE_OPT" ]; then
  TABLE=$(echo "$TABLE" | sed -E 's/^(thr-preempt thr-preempt 0 -- --timeout 60) .*/\1 --env ROUNDS=20000 --slice-us 100/; s/^(thr-many thr-many 0 -- --timeout 60)$/\1 --env ROUNDS=2000 --slice-us 200/')
fi
# i386 does not have what these tests need yet: net, the 80-bit long double of libm-math, and mem-protect fails with an
# unmapped read. fault-access and libsystem-extra are not checked on i386 yet.
[ $MACHO_RUN_ARCH = i386 ] && TABLE=$(echo "$TABLE" | grep -vE '^(net|libm-math|mem-protect|libsystem-extra|fault-access) ')
# Older SDKs do not declare quick_exit.
grep -qs at_quick_exit "$SDK"/usr/include/{,_}stdlib.h || TABLE=$(echo "$TABLE" | grep -v '^quick-exit ')
# watchOS has no execv and popen.
case $MACHO_RUN_ARCH in armv7k|arm64_32) TABLE=$(echo "$TABLE" | grep -vE '^(exec-sigmask|exec-argv0|exec-e2big|stdio-darwin|stdio-line-full) ');; esac
# fork with --native works as vfork for 64-bit programs only.
case $KIND in arm64|x86_64) ;; *) [ -n "$NATIVE_OPT" ] && TABLE=$(echo "$TABLE" | grep -vE '^(fork-exec|exec-reused-stdin|waitid-nowait|thr-id-fork|exec-shebang|exec-path-chdir) ');; esac
# watchOS marks fork and exec unavailable.
case $MACHO_RUN_ARCH in armv7k|arm64_32) TABLE=$(echo "$TABLE" | grep -vE '^(waitid-nowait|thr-id-fork|exec-shebang|exec-path-chdir) ');; esac
# iOS 4.2 (armv6) has neither pthread_threadid_np() nor clock_gettime(), and its headers lack what regex, connectx and
# udp-pktinfo call.
[ $MACHO_RUN_ARCH = armv6 ] && TABLE=$(echo "$TABLE" | grep -vE '^(thr-id-fork|cpu-time|regex|connectx|udp-pktinfo) ')
# libproc.h exists in the macOS SDK only
[ "$MACHO_RUN_PLATFORM" = macos ] && [ $MACHO_RUN_ARCH != i386 ] && TABLE="$TABLE
libproc libproc 0 -- --timeout 60"
# The clock test compares the real time with the host's. The program sees the CPUs that the loader may run on with
# --native and real threads, else one.
CPUS=1
[ $REAL = 1 ] && CPUS=$(env -u OMP_NUM_THREADS -u OMP_THREAD_LIMIT nproc)
# 1000 threads at once with real threads, fewer where they take turns on one CPU. 64-bit programs also run into the
# limit of 4096 threads (the stacks of the others come from 1 GB of address space).
LIVE=200; LIMIT=
[ "$CPUS" != 1 ] && LIVE=1000
# The 1 GB below 4 GB that the other programs take their 1 MB stacks from holds about 900 of them.
[ "$CPUS" != 1 ] && [ $KIND != arm64 ] && [ $KIND != x86_64 ] && LIVE=800
[ "$CPUS" != 1 ] && { [ $KIND = arm64 ] || [ $KIND = x86_64 ]; } && LIMIT="--env LIMIT=1"
# time-zone: the host's zone as "+hhmm/abbreviation" in winter and summer of 2023/2024 ("-" when date cannot tell).
WINTER=$(env -u TZ date -d @1700000000 +%z/%Z 2>/dev/null) || WINTER=-; SUMMER=$(env -u TZ date -d @1720000000 +%z/%Z 2>/dev/null) || SUMMER=-
TABLE=$(echo "$TABLE" | sed "s/@CPUS@/$CPUS/; s/@LIVE@/$LIVE/; s|@WINTER@|$WINTER|; s|@SUMMER@|$SUMMER|; s/@LIMIT@/$LIMIT/")
# The page size that limits an argument of execve, on Linux only.
PAGE=0; [ "$(uname -s)" = Linux ] && PAGE=$(getconf PAGE_SIZE)
TABLE=$(echo "$TABLE" | sed "s/@PAGE@/$PAGE/")
# The ids and limits of the host for proc-ids.
# The loader keeps the upper half of the descriptors, at most those from 32768 on, for itself (support/own-descriptors.cpp).
nofile() {
  local n h; n=$(ulimit $1); h=$(ulimit -Hn)
  [ $h = unlimited ] || [ $h -gt 65536 ] && h=65536
  if [ $n = unlimited ] || [ $n -gt $((h / 2)) ]; then n=$((h / 2)); fi; echo $n
}
TABLE=$(echo "$TABLE" | sed "s/@UID@/$(id -ru)/; s/@EUID@/$(id -u)/; s/@GID@/$(id -rg)/; s/@EGID@/$(id -g)/; s/@GROUPS@/$(id -G | tr ' ' ,)/; s/@NOFILE@/$(nofile -Sn)/; s/@NOFILE_MAX@/$(nofile -Hn)/; s/@CPU@/$(ulimit -St)/")
# What the host has, for the sysinfo test: the memory and host name that sysctl reports, and with --native the CPU
# features of /proc/cpuinfo.
HOSTENV=
memkb=$(awk '/^MemTotal:/ {print $2}' /proc/meminfo 2>/dev/null)
[ -n "$memkb" ] && HOSTENV="$HOSTENV --env MEMKB=$memkb"
hn=$(hostname 2>/dev/null)
[ -n "$hn" ] && HOSTENV="$HOSTENV --env HOST=$hn"
[ -n "$NATIVE_OPT" ] && HOSTENV="$HOSTENV --env NATIVE=1"
TABLE=$(echo "$TABLE" | sed "s/@HOSTENV@/$HOSTENV/")
if [ "${EMULATOR%% *}" = --dynarmic ]; then
  echo "limit --check-align and --max-insns: dynarmic has neither"
  echo "limit vm-reserve: dynarmic has no memory above 64 TB"
  TABLE=$(echo "$TABLE" | grep -vE -- '--(check-align|max-insns)|^vm-reserve ' | sed 's/^exclusive a64-exclusive 116$/&~0/')
fi
# A native x86 run takes the AVX2 and SHA code when the host has the instructions: the tests require it then.
CPUFEATURES=
if [ -n "$NATIVE_OPT" ]; then
  case $MACHO_RUN_ARCH in x86_64 | i386)
    CPUFEATURES=" --env NATIVE=1"
    grep -qw avx2 /proc/cpuinfo 2>/dev/null && [ $MACHO_RUN_ARCH = x86_64 ] && CPUFEATURES="$CPUFEATURES --env HOST_AVX2=1"
    if [ "$MACHO_RUN_ARCH" = x86_64 ] && grep -qw avx512f /proc/cpuinfo &&
       grep -qw avx512bw /proc/cpuinfo && grep -qw avx512vl /proc/cpuinfo; then
      CPUFEATURES="$CPUFEATURES --env HOST_AVX512=1"
    fi
    grep -qw sha_ni /proc/cpuinfo 2>/dev/null && CPUFEATURES="$CPUFEATURES --env HOST_SHA=1" ;;
  esac
fi
[ -n "$NATIVE_OPT" ] && TABLE="$TABLE
kqueue-turns-green kqueue-turns 0 -- --green-threads --timeout 20
kqueue-clear-green kqueue-clear 0 -- --green-threads --timeout 120"
if [ $MACHO_RUN_ARCH = x86_64 ]; then
  TABLE="$TABLE
zmm-state zmm-state 0 -- --timeout 60@CPUFEATURES@
ymm-state ymm-state 0 -- --timeout 60@CPUFEATURES@"
  [ -n "$NATIVE_OPT" ] && TABLE="$TABLE
zmm-state-green zmm-state 0 -- --green-threads --timeout 60@CPUFEATURES@
ymm-state-green ymm-state 0 -- --green-threads --timeout 60@CPUFEATURES@"
fi
TABLE=$(echo "$TABLE" | sed "s/@CPUFEATURES@/$CPUFEATURES/")
# passwd-group: the entries of the user and the group in the files of the host ("-" if there are none).
PWLINE=$(awk -F: -v u="$(id -ru)" '$3 == u { print; exit }' /etc/passwd 2>/dev/null)
GRNAME=$(awk -F: -v g="$(id -rg)" '$3 == g { print $1; exit }' /etc/group 2>/dev/null)
IFS=: read -r PWNAME _ _ _ _ PWDIR PWSHELL <<< "${PWLINE:--::::-:-}"
TABLE=$(echo "$TABLE" | sed "s|@PWNAME@|${PWNAME:--}|; s|@PWDIR@|${PWDIR:--}|; s|@PWSHELL@|${PWSHELL:--}|; s|@GRNAME@|${GRNAME:--}|")
# glob, fts, removefile, ACLs and filesec_t, creat and renamex_np (libc/file/glob.c, fts.c, removefile.c, acl.c,
# filesec.c, rename-clone.c).
TABLE="$TABLE
fs-glob fs-glob 0
fs-glob-print fs-glob-print 0
fs-fts fs-fts 0
fs-fts-print fs-fts-print 0
fs-removefile fs-removefile 0
fs-removefile-print fs-removefile-print 0
fs-acl fs-acl 0
fs-acl-print fs-acl-print 0
fs-filesec-print fs-filesec-print 0
fs-rename fs-rename 0"
# More of libSystem: the $V2 names of libdispatch, Mach VM and mach_msg_server, threads, processes,
# I/O policies and old Unix calls, network numbers, Berkeley DB, asl, membership.
TABLE="$TABLE
libc-more-mach libc-more-mach 0 -- --timeout 600
libc-more-system libc-more-system 0 -- --timeout 120
libc-more-intel libc-more-intel 0 -- --timeout 60
libc-more-inet libc-more-inet 0 -- --timeout 60
libc-more-db libc-more-db 0 -- --timeout 300
libc-more-asl libc-more-asl 0 -- --timeout 60
libc-more-membership libc-more-membership 0 -- --timeout 60"
# Tests of single calls of macOS programs, with the output of macOS 27.
if [ "$MACHO_RUN_PLATFORM" = macos ] && [ $KIND != i386 ]; then
  TABLE="$TABLE
stack-guard stack-guard 0 -- --timeout 60
fs-preallocate fs-preallocate 0
copyfile-state copyfile-state 0
copyfile-existing copyfile-existing 0
copyfile-link copyfile-link 0
mach-vm-map mach-vm-map 0
net-connect-signal net-connect-signal 0 -- --timeout 60"
fi
# arm64e: Unicorn needs about 0.7 us for the signature of a call. Without the tests that make more than 100 million calls
# to compare the tables of the C library.
[ $MACHO_RUN_ARCH = arm64e ] && TABLE=$(echo "$TABLE" | grep -vE '^(mb-classes|mb-codesets|iconv-map) ')
# MACHO_RUN_ONLY=<regex of test ids> runs only those tests and skips the checks after the table. MACHO_RUN_REPEAT=N runs each
# of them N times (MACHO_RUN_JOBS at a time, default 6), for stress runs of the thread tests; a run counts as a failure
# when its exit code or its output is not one the table accepts.

# run_jobs needs "wait -n -p", which names the job that ended: Bash 5.1. Older versions run one job after the other.
PARALLEL=0
if [ "${BASH_VERSINFO[0]}" -gt 5 ] || { [ "${BASH_VERSINFO[0]}" = 5 ] && [ "${BASH_VERSINFO[1]}" -ge 1 ]; }; then
  PARALLEL=1
elif [ -n "${MACHO_RUN_JOBS:-}" ]; then
  echo "selftest: MACHO_RUN_JOBS is ignored, running more than one test at a time needs Bash 5.1"
fi
INTERRUPTED=0
JOB_PIDS=()   # of the running jobs, by key
# The processes $@ and their descendants.
process_tree() {
  ps -A -o pid= -o ppid= | awk -v roots="$*" '
    { parent[$1] = $2 }
    END {
      n = split(roots, r, " ")
      for (i = 1; i <= n; i++) found[r[i]] = 1
      do {
        more = 0
        for (p in parent) if (!(p in found) && (parent[p] in found)) { found[p] = 1; more = 1 }
      } while (more)
      for (p in found) print p
    }'
}
# Stops the processes $@ and their descendants and sets tree to them. A child that was forked while the list was taken
# would leave the tree when its parent ends, so this looks again until there is no new one.
stop_tree() {
  local count=0
  tree=$*
  while :; do
    tree=$(process_tree $tree)
    set -- $tree
    [ $# != $count ] || return 0
    count=$#
    kill -STOP $tree 2> /dev/null
  done
}
# The processes that run a program below $JOBDIR. The path goes in the environment to keep awk out of its own result.
job_programs() {
  ps -A -ww -o pid= -o args= | JOB_PATH="$JOBDIR/" awk 'index($0, ENVIRON["JOB_PATH"]) { print $1 }'
}
# Ends the running jobs and everything that they have started. Not the process group, which can hold the caller.
end_jobs() {
  [ ${#JOB_PIDS[@]} != 0 ] || return 0
  local tree all p i left
  stop_tree "${JOB_PIDS[@]}"
  all=$tree
  kill -TERM $all 2> /dev/null
  kill -CONT $all 2> /dev/null
  for i in 1 2 3 4 5 6 7 8 9 10; do
    left=
    for p in $all; do kill -0 $p 2> /dev/null && left="$left $p"; done
    [ -n "$left" ] || break
    sleep 0.1
  done
  if [ -n "$left" ]; then
    stop_tree $left
    kill -KILL $tree 2> /dev/null
  fi
  # A program whose parent ended after it was forked during the grace time is in no tree.
  for i in 1 2 3; do
    left=$(job_programs)
    [ -n "$left" ] || return 0
    kill -KILL $left 2> /dev/null
  done
}
interrupted() { INTERRUPTED=$1; end_jobs; }

# job_body <function> <key>: one job. It runs "<function> <key>", which counts in n and fail, and writes both to the
# result file of the key. The exit status of the function means nothing.
job_body() {
  n=0; fail=0
  "$1" "$2"
  echo "$n $fail" > "$JOBDIR/$2.tmp" && mv -f "$JOBDIR/$2.tmp" "$JOBDIR/$2.result"
  exit 0
}
# run_jobs <max> <function> <key>...: runs the jobs of the keys (small numbers, each used once per JOBDIR), at most <max>
# at a time, with their output in $JOBDIR/<key>.report. Prints the reports in the order of the keys and adds up n and
# fail. A job that does not end with exit status 0 and a valid result may have left processes behind: nothing more is
# started then, the failure is reported with JOB_LABEL[key], and the status is 1. After INT or TERM it is 1 as well.
run_jobs() {
  local max=$1 func=$2 keys key next=0 shown=0 running=0 done_count=0 got status result early=0
  local ended=()
  shift 2
  keys=("$@")
  JOB_PIDS=()
  while :; do
    while [ $early = 0 ] && [ $INTERRUPTED = 0 ] && [ $running -lt "$max" ] && [ $next -lt ${#keys[@]} ]; do
      key=${keys[$next]}; next=$((next+1))
      if [ $PARALLEL = 1 ]; then
        # A background job ignores INT and QUIT and reads /dev/null; the programs must get neither of that. After INT
        # the job stays until its processes have ended, so that end_jobs finds them below it.
        ( trap 'wait; exit 130' INT; trap 'wait; exit 131' QUIT; job_body "$func" "$key" ) \
          <&0 > "$JOBDIR/$key.report" 2>&1 &
        JOB_PIDS[$key]=$!
        running=$((running+1))
      else
        ( job_body "$func" "$key" ) > "$JOBDIR/$key.report" 2>&1
        ended[$key]=$?
        break
      fi
    done
    [ $INTERRUPTED = 0 ] || break
    if [ $PARALLEL = 1 ]; then
      [ $running != 0 ] || break
      got=
      wait -n -p got "${JOB_PIDS[@]}"; status=$?
      [ $INTERRUPTED = 0 ] || break   # a signal interrupts wait
      if [ -z "${got:-}" ]; then   # wait did not name a job: wait for the first one
        for got in "${JOB_PIDS[@]}"; do break; done
        wait "$got"; status=$?
        [ $INTERRUPTED = 0 ] || break
      fi
      for key in "${!JOB_PIDS[@]}"; do [ "${JOB_PIDS[$key]}" != "$got" ] || break; done
      unset "JOB_PIDS[$key]"
      running=$((running-1))
      ended[$key]=$status
    fi
    result=
    [ -f "$JOBDIR/$key.result" ] && result=$(cat "$JOBDIR/$key.result" 2> /dev/null)
    case ${ended[$key]}:$result in
      '0:1 0' | '0:1 1' | '0:0 1')
        done_count=$((done_count+1))
        n=$((n + ${result% *})); fail=$((fail + ${result#* })) ;;
      *)
        early=1
        echo "FAIL ${JOB_LABEL[$key]}: the test run ended early" ;;
    esac
    while [ $shown -lt ${#keys[@]} ] && [ -n "${ended[${keys[$shown]}]:-}" ]; do
      cat "$JOBDIR/${keys[$shown]}.report"
      rm -f "${JOBDIR:?}/${keys[$shown]:?}.report" "${JOBDIR:?}/${keys[$shown]:?}.result"
      shown=$((shown+1))
    done
    [ $PARALLEL = 1 ] || { [ $early = 0 ] && [ $next -lt ${#keys[@]} ]; } || break
  done
  if [ $INTERRUPTED != 0 ]; then
    end_jobs
    wait
    JOB_PIDS=()
    return 1
  fi
  # Reports behind a job that was never started.
  for key in "${keys[@]:$shown}"; do
    [ -z "${ended[$key]:-}" ] || cat "$JOBDIR/$key.report"
  done
  [ $early = 0 ] || return 1
  if [ $done_count != ${#keys[@]} ]; then
    echo "FAIL selftest: $done_count results for ${#keys[@]} tests"
    return 1
  fi
}

# A directory for this run of a program, in $1, with a copy of the program under its name. The program runs there, so
# that the files that it creates next to itself or in the current directory are its own.
run_dir() { # dir program
  mkdir "$1" && cp "$2" "$1/" && return
  echo "FAIL ${2##*/}: cannot set up $1"
  return 1
}
# run_program <dir> <program name> <opts> <out> <err>: the exit status is in rc. Fails if the output cannot be written
# (the status of the redirection could pass for an expected one).
run_program() {
  local dir=$1 name=$2 opts=${3//@OUT@/$1} out=$4 err=$5
  if ! { : > "$out" && : > "$err"; } 2> /dev/null; then
    echo "FAIL $name: cannot write $out or $err"
    return 1
  fi
  ( cd "$dir" || exit 125; exec "$MACHO_RUN_LOADER" $RUN_OPT $opts "$dir/$name" arg1 ) > "$out" 2> "$err"
  rc=$?
}
# verify <id> <mode> <name> <want> <opts> <out> <err>: whether the run that ended with status rc is what the table
# accepts. Prints why not, and the limits of the run.
verify() {
  local id=$1 mode=$2 name=$3 want=$4 opts=$5 out=$6 err=$7 ok=0 w
  for w in $want; do
    if [[ $w == *~* ]]; then
      [ "$rc" = "${w%~*}" ] && ok=1
      if [ "$rc" = "${w#*~}" ]; then echo "limit $id $mode: not detected (Unicorn does not fault)"; ok=1; fi
    else
      [ "$rc" = "$w" ] && ok=1
    fi
  done
  [ $ok = 1 ] || return 1
  if [ $id = thr-malloc ]; then   # every line of every thread arrived whole
    local r=2000 lines; [[ $opts =~ ROUNDS=([0-9]+) ]] && r=${BASH_REMATCH[1]}
    lines=$((8 * ((r + 99) / 100)))
    if [ "$(grep -cE '^thread [1-8] line [0-9]+ ok$' "$out")" != $lines ] || [ $(wc -l < "$out") != $lines ]; then
      echo "  output of $id is not $lines whole lines"; return 1
    fi
  fi
  local exp=$TS/$name.expected   # the output of the program on a Mac; .expected32 for 32-bit long
  case $MACHO_RUN_ARCH in armv6|armv7|armv7s|armv7k|arm64_32|i386) [ -f "$exp"32 ] && exp=$exp"32";; esac
  # "limit: ..." as the first line: the host lacks a feature, and the program has checked what it can.
  if [ -f "$exp" ] && [[ $(head -n 1 "$out") == "limit: "* ]]; then
    echo "limit $id $mode: $(head -n 1 "$out" | cut -c8-)"; exp=
  fi
  if [ -f "$exp" ] && ! diff -q "$exp" "$out" >/dev/null; then
    echo "  output differs from ${exp##*/}:"; diff "$exp" "$out" | head; return 1
  fi
  if [ $id = os-log ] && [ -s "$err" ]; then echo "  os-log wrote to stderr:"; head -3 "$err"; return 1; fi
  if [ $id = locale-wide ]; then
    if [ -s "$OUT/locale-wide.host.out" ] && ! grep -q '^no en_US.UTF-8' "$OUT/locale-wide.host.out"; then
      if ! diff -q "$OUT/locale-wide.host.out" "$out" >/dev/null; then
        echo "  output differs from the host:"; diff "$OUT/locale-wide.host.out" "$out" | head; return 1
      fi
    else echo "limit $id $mode: not compared, the host has no en_US.UTF-8 locale"; fi
  fi
  if [ $id = print ] && ! diff -q "$OUT/print.host.out" "$out" >/dev/null; then
    echo "  output differs:"; diff "$OUT/print.host.out" "$out" | head; return 1
  fi
}
# One of the MACHO_RUN_REPEAT runs of a test, for stress (whose variables it uses).
stress_run() { # i
  local i=$1 s=$OUT/$id$mode.s$1 said rc
  n=1
  run_dir "$JOBDIR/$i" "$OUT/$id$mode" && run_program "$JOBDIR/$i" "$id$mode" "$opts" "$s.out" "$s.err" || { fail=1; return; }
  if said=$(verify "$id" "$mode" "$name" "$want" "$opts" "$s.out" "$s.err"); then
    [ $i != 1 ] || [ -z "$said" ] || echo "$said"
    rm -rf "${s:?}".out "${s:?}".err "${JOBDIR:?}/${i:?}"
  else
    [ -z "$said" ] || echo "$said"
    echo "FAIL $id $mode run $i: exit $rc: $(tail -1 "$s.err")"; fail=1
  fi
}
# Runs in the job of a row of the table.
stress() { # id mode name want opts row
  local id=$1 mode=$2 name=$3 want=$4 opts=$5 i bad keys=() JOB_LABEL=()
  local JOBDIR=$JOBDIR/stress$6
  mkdir "$JOBDIR" || { fail=$((fail+1)); return; }
  for ((i = 1; i <= MACHO_RUN_REPEAT; i++)); do keys[$((i-1))]=$i; JOB_LABEL[$i]="$id $mode run $i"; done
  local jobs=${MACHO_RUN_JOBS:-6}
  case " ${ALONE_TESTS[*]} " in *" $id "*) jobs=1;; esac # not beside a copy of itself either
  run_jobs "$jobs" stress_run "${keys[@]}" || exit 1
  bad=$fail; n=1; fail=0
  [ $bad = 0 ] && echo "stress $id $mode: $MACHO_RUN_REPEAT runs ok" || fail=1
}
fail=0; n=0
MODES='-marm -mthumb'; [ $MACHO_RUN_ARCH = armv6 ] && MODES=-marm
[ $KIND = arm64 ] || [ $KIND = arm64_32 ] || [ $KIND = x86_64 ] || [ $KIND = i386 ] && MODES=none
check() { # id mode name want opts row
  local id=$1 mode=$2 name=$3 want=$4 opts=$5 row=$6 src=$TS/$3.c modeflags=$2 built=1
  [ "$mode" = none ] && modeflags=
  opts=${opts//@NOW@/$(date +%s)}   # of this test: clock allows 120 s, and the tests before it can take longer
  local cflags=; [ "$name" = unwind -o "$name" = thr-sjlj ] && cflags=-fexceptions
  case $name in thr-dispatch | thr-blocks | dispatch-queues | dispatch-after | dispatch-mach | dispatch-fds | long-waits | libc-sort-more | libc-err | libc-process-mac | libc-process-notify) cflags=-fblocks;; esac
  [ "$name" = stat-legacy ] && cflags=-D_DARWIN_NO_64_BIT_INODE
  [ "$name" = a64-m1-half ] && cflags="-O3 -ffast-math -mcpu=apple-m1"
  [[ $name == libm-* ]] && cflags="-fno-builtin -ffp-contract=off"   # the library computes, not the compiler
  [ "$name" = libc-malloc ] && cflags=-fno-builtin-aligned_alloc   # Clang 17 and older remove the unused call
  local tenv=(env); [ "$id" = tlv ] && [ -n "$TLV_TARGET" ] && tenv=(env MACHO_RUN_TARGET=$TLV_TARGET MACHO_RUN_VERSION_MIN=$TLV_MIN)
  local heap=(); [[ $id == *+heapcheck ]] && heap=("$RT"/heapcheck/*.o)
  # A program of an earlier run must not run when this source no longer builds.
  [ "${MACHO_RUN_PREBUILT:-0}" = 1 ] || rm -f "$OUT/$id$mode" "$OUT/$id$mode.o"
  "${tenv[@]}" "$CLANG_REF" -O2 $modeflags $cflags -c "$src" -o "$OUT/$id$mode.o" 2> "$OUT/$id$mode.cc.log" \
    && "${tenv[@]}" "$LINK_STATIC" -o "$OUT/$id$mode" "$OUT/$id$mode.o" "${heap[@]}" 2> "$OUT/$id$mode.ld.log" || built=0
  [ "${MACHO_RUN_PREBUILT:-0}" != 1 ] || built=1   # nothing is built
  if [ $built = 0 ] || [ ! -x "$OUT/$id$mode" ]; then echo "FAIL $id $mode: does not build"; fail=$((fail+1)); return; fi
  if [ "${MACHO_RUN_REPEAT:-1}" -gt 1 ]; then stress "$id" "$mode" "$name" "$want" "$opts" "$row"; return; fi
  local dir=$JOBDIR/$row out=$OUT/$id$mode.out err=$OUT/$id$mode.err rc
  n=$((n+1))
  run_dir "$dir" "$OUT/$id$mode" && run_program "$dir" "$id$mode" "$opts" "$out" "$err" || { fail=$((fail+1)); return; }
  if verify "$id" "$mode" "$name" "$want" "$opts" "$out" "$err"; then
    [ "$VERBOSE" = 1 ] && echo "ok   $id $mode (exit $rc): $(tail -1 "$err")"
    rm -rf "${dir:?}"
  else echo "FAIL $id $mode: exit $rc, expected $want: $(tail -1 "$err")"; fail=$((fail+1)); fi
}
# The instructions that --native replaces (native-runner/patch-aarch64.c), only in dyld-linked programs, and the switch
# MACHO_RUN_PATCH. The programs that the table runs as static ones, and dylibs that take turns at an address.
patch_check() {
local D=$OUT/patch S=$TS i t rc replaced programs="a64-patch a64-m1-faults"
[ -n "$NATIVE_OPT" ] || return 0
case $MACHO_RUN_ARCH in arm64) programs="$programs a64-m1-threads";; arm64_32) programs=a64-patch;; *) return 0;; esac
if [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
  rm -rf "$D"; mkdir -p "$D"
  for t in $programs a64-patch-dl; do
    "$CLANG_REF" -O2 -fuse-ld="$LD" "$S/$t.c" -o "$D/$t" >> "$D.ld.log" 2>&1
  done
  for i in 1 2; do
    "$CLANG_REF" -O2 -fuse-ld="$LD" -DSTEP=$i -dynamiclib -install_name @loader_path/lib$i.dylib "$S/a64-patch-lib.c" \
      -o "$D/lib$i.dylib" >> "$D.ld.log" 2>&1
  done
fi
for t in $programs "a64-patch-dl $D/lib1.dylib $D/lib2.dylib 40"; do
  if [ ! -x "$D/${t%% *}" ]; then
    echo "FAIL ${t%% *}: does not build (see $D.ld.log)"; n=$((n+1)); fail=$((fail+1)); continue
  fi
  for i in 1 0; do
    n=$((n+1))
    MACHO_RUN_INSN_COUNTS=1 MACHO_RUN_PATCH=$i "$MACHO_RUN_LOADER" $RUN_OPT --timeout 120 "$D/"$t > "$D/out" 2> "$D/err"; rc=$?
    grep -q ' replaced\.LSE=' "$D/err"; replaced=$((1 - $?))
    grep -m1 ^Features /proc/cpuinfo | grep -qw atomics && replaced=$i
    [ $rc = 0 ] && [ $replaced = $i ] ||
      { echo "FAIL ${t%% *} MACHO_RUN_PATCH=$i: exit $rc: $(cat "$D/out" "$D/err" | tail -2)"; fail=$((fail+1)); }
  done
done
}
# The loader's MACHO_RUN_OS_VERSION sets the version of macOS programs (os-version.c, built for the table) and is checked at
# the start.
os_version_check() {
local exe=$OUT/os-version${MODES%% *} v rc
[ -x "$exe" ] || return 0
for v in 15.5 10.15.6 27; do
  n=$((n+1))
  local want=$v; [ $v = 27 ] && want=27.0
  MACHO_RUN_OS_VERSION=$v "$MACHO_RUN_LOADER" $RUN_OPT --timeout 60 --env WANT_MAC=$want "$exe" > "$OUT/os-version-$v.out" 2>&1; rc=$?
  [ $rc = 0 ] || { echo "FAIL os-version MACHO_RUN_OS_VERSION=$v: exit $rc: $(tail -1 "$OUT/os-version-$v.out")"; fail=$((fail+1)); }
done
for v in 26. 9.0 26.100 1.2 26.0.0.1 ' 26' macOS; do
  n=$((n+1))
  MACHO_RUN_OS_VERSION=$v "$MACHO_RUN_LOADER" $RUN_OPT "$exe" > "$OUT/os-version-bad.out" 2>&1; rc=$?
  if [ $rc != 2 ] || ! grep -q "MACHO_RUN_OS_VERSION: invalid macOS version '$v'" "$OUT/os-version-bad.out"; then
    echo "FAIL os-version MACHO_RUN_OS_VERSION='$v': exit $rc: $(tail -1 "$OUT/os-version-bad.out")"; fail=$((fail+1))
  fi
done
}
# The SystemVersion.plist of macOS programs: with MACHO_RUN_OS_VERSION (system-version.c, built for the table), and as
# compiler-rt's __isOSVersionAtLeast reads it, which needs CoreFoundation.
system_version_check() {
local exe=$OUT/system-version${MODES%% *} rc v
if [ -x "$exe" ]; then
  n=$((n+1))
  MACHO_RUN_OS_VERSION=15.5 "$MACHO_RUN_LOADER" $RUN_OPT --timeout 60 "$exe" > "$OUT/system-version-15.out" 2>&1; rc=$?
  [ $rc = 0 ] || { echo "FAIL system-version MACHO_RUN_OS_VERSION=15.5: exit $rc: $(tail -1 "$OUT/system-version-15.out")"; fail=$((fail+1)); }
fi
local src=$(ls "$B"/tmp/llvm-project-*/compiler-rt/lib/builtins/os_version_check.c 2>/dev/null | head -1)
[ -f "$RT/corefoundation-runtime" ] && [ "$MACHO_RUN_PLATFORM" = macos ] && [ -n "$src" ] || return 0
n=$((n+1))
if [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
  rm -f "$OUT/system-version-rt"
  "$CLANG_REF" -O1 -fuse-ld="$LD" -fblocks "$TS/system-version-rt.c" "$src" -framework CoreFoundation \
    -o "$OUT/system-version-rt" > "$OUT/system-version-rt.ld.log" 2>&1
fi
if [ ! -x "$OUT/system-version-rt" ]; then echo "FAIL system-version-rt: does not build"; fail=$((fail+1)); return; fi
for v in '26 0 0' '15 5 0'; do
  local os=; [ "$v" = '15 5 0' ] && os=15.5
  MACHO_RUN_OS_VERSION=$os "$MACHO_RUN_LOADER" $RUN_OPT --timeout 120 "$OUT/system-version-rt" $v > "$OUT/system-version-rt.out" 2>&1; rc=$?
  [ $rc = 0 ] || { echo "FAIL system-version-rt $v: exit $rc: $(tail -1 "$OUT/system-version-rt.out")"; fail=$((fail+1)); }
done
}
# The frameworks that programs link by default (usrlib/systemconfiguration.c, usrlib/coreservices.c).
preflight_check() {
# dlopen_preflight (selftest/libc-preflight.c): a dylib that loads, one whose dependency is missing.
local D=$OUT/preflight S=$TS rc
dlcc() { "$CLANG_REF" -O2 -fuse-ld="$LD" "$@" >> "$D.ld.log" 2>&1; }
if [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
  rm -rf "$D"; mkdir -p "$D"; : > "$D.ld.log"
  dlcc -dynamiclib -install_name @loader_path/libpreflight.dylib "$S/libc-preflight-lib.c" -o "$D/libpreflight.dylib"
  dlcc -dynamiclib -DGONE -install_name @loader_path/libpreflight-gone.dylib "$S/libc-preflight-lib.c" -o "$D/libpreflight-gone.dylib"
  dlcc -dynamiclib -DMISSING -install_name @loader_path/libpreflight-broken.dylib "$S/libc-preflight-lib.c" \
    "$D/libpreflight-gone.dylib" -o "$D/libpreflight-broken.dylib"
  dlcc "$S/libc-preflight.c" -o "$D/preflight"
  rm -f "$D/libpreflight-gone.dylib"
fi
n=$((n+1))
if [ ! -x "$D/preflight" ]; then echo "FAIL preflight: does not build (see $D.ld.log)"; fail=$((fail+1)); return; fi
"$MACHO_RUN_LOADER" $RUN_OPT "$D/preflight" > "$D.out" 2> "$D.err"; rc=$?
[ $rc = 0 ] || { echo "FAIL preflight: check $rc failed: $(tail -1 "$D.err")"; fail=$((fail+1)); }
}
getsect_framework_check() {
# selftest/libc-more-getsect.c: a program and the framework whose section it reads.
local D=$OUT/getsect S=$TS rc
if [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
  rm -rf "$D"; mkdir -p "$D/Probe.framework"
  "$CLANG_REF" -O2 -fuse-ld="$LD" -dynamiclib -DPROBE -install_name @executable_path/Probe.framework/Probe \
    "$S/libc-more-getsect.c" -o "$D/Probe.framework/Probe" > "$D.ld.log" 2>&1
  "$CLANG_REF" -O2 -fuse-ld="$LD" "$S/libc-more-getsect.c" "$D/Probe.framework/Probe" -o "$D/getsect" >> "$D.ld.log" 2>&1
fi
n=$((n+1))
if [ ! -x "$D/getsect" ]; then echo "FAIL getsect-framework: does not build (see $D.ld.log)"; fail=$((fail+1)); return; fi
"$MACHO_RUN_LOADER" $RUN_OPT "$D/getsect" > "$D.out" 2> "$D.err"; rc=$?
[ $rc = 0 ] || { echo "FAIL getsect-framework: check $rc failed: $(tail -1 "$D.err")"; fail=$((fail+1)); }
}
framework_standin_check() {
[ "$MACHO_RUN_PLATFORM" = macos ] && [ -f "$RT/SystemConfiguration" ] || return 0
n=$((n+1))
if [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
  rm -f "$OUT/framework-standins"
  "$CLANG_REF" -O1 -fuse-ld="$LD" "$TS/framework-standins.c" -framework CoreServices \
    -framework SystemConfiguration -framework CoreFoundation -o "$OUT/framework-standins" > "$OUT/framework-standins.ld.log" 2>&1
fi
if [ ! -x "$OUT/framework-standins" ]; then echo "FAIL framework-standins: does not build"; fail=$((fail+1)); return; fi
"$MACHO_RUN_LOADER" $RUN_OPT "$OUT/framework-standins" > "$OUT/framework-standins.out" 2>&1 || {
  echo "FAIL framework-standins: $(tail -1 "$OUT/framework-standins.out")"; fail=$((fail+1)); }
}
# A script given to macho-run runs the Mach-O program of its #! line, with the arguments that execve passes on macOS.
script_check() {
  local P=$OUT/script-args S=$OUT/script-args.sh want got rc
  [ "${MACHO_RUN_PREBUILT:-0}" = 1 ] ||
    "$CLANG_REF" -O2 -fuse-ld="$LD" "$B/tests/selftest/script-args.c" -o "$P" > "$P.ld.log" 2>&1
  n=$((n+1))
  printf '#!%s -a  b # c\n' "$P" > "$S"
  want=$(printf '[%s]\n' "$P" -a b "$S" x 'y z')
  got=$("$MACHO_RUN_LOADER" $RUN_OPT "$S" x 'y z' 2> "$S.err")   # standard error can have a warning about the CPU
  [ "$got" = "$want" ] || { echo "FAIL script: $got$(cat "$S.err")"; fail=$((fail+1)); return; }
  printf '#!%s.missing\n' "$P" > "$S"
  got=$("$MACHO_RUN_LOADER" $RUN_OPT "$S" 2>&1); rc=$?
  [ $rc = 118 ] && echo "$got" | grep -q "interpreter $P.missing: " || { echo "FAIL script, no interpreter: $rc $got"; fail=$((fail+1)); return; }
  printf '#!%s\n' "$B/tests/have-runtime.sh" > "$S"   # a host script; /bin/sh is a Mach-O file on a macOS host
  got=$("$MACHO_RUN_LOADER" $RUN_OPT "$S" 2>&1); rc=$?
  [ $rc = 118 ] && echo "$got" | grep -q 'is not a macOS program' || { echo "FAIL script, host interpreter: $rc $got"; fail=$((fail+1)); }
}
# fat_ready NAME ARCH...: whether the universal program NAME with these parts can be built (or was, on another host).
fat_ready() {
  local name=$1 why
  shift
  [ "${MACHO_RUN_PREBUILT:-0}" = 1 ] || why=$("$B/tests/have-runtime.sh" "$@") || { echo "limit $name: skipped, $why"; return 1; }
}
[ "$1" = -v ] && VERBOSE=1
# Reference output of print.c from the host compiler.
rm -f "$OUT/print.host.out" "$OUT/locale-wide.host.out"
${HOSTCC:-cc} -w -o "$OUT/print.host" "$TS/print.c" && env -i "$OUT/print.host" arg1 > "$OUT/print.host.out"
# Reference output of locale-wide.c from the host's C library (empty without a host compiler or locale).
${HOSTCC:-cc} -w -o "$OUT/locale-wide.host" "$TS/locale-wide.c" 2>/dev/null && env -i "$OUT/locale-wide.host" > "$OUT/locale-wide.host.out" 2>/dev/null
# Real threads run at the same time: 4 busy threads take about as long as 1 (not 4 times as long). Only with --native
# without --green-threads, and with at least 4 CPUs.
parallel_check() {
# Built in every run, so that a native run with MACHO_RUN_PREBUILT=1 on another host has it.
hm=${MODES%% *}; [ "$hm" = none ] && hm=
"$CLANG_REF" -O2 $hm -c "$TS/thr-parallel.c" -o "$OUT/thr-parallel.o" 2> "$OUT/thr-parallel.cc.log" \
  && "$LINK_STATIC" -o "$OUT/thr-parallel" "$OUT/thr-parallel.o" 2> "$OUT/thr-parallel.ld.log"
if [ $REAL = 1 ] && [ "$(nproc)" -ge 4 ]; then
  n=$((n+1))
  if [ ! -x "$OUT/thr-parallel" ]; then echo "FAIL thr-parallel: does not build"; fail=$((fail+1)); else
    # The seconds that the program takes with $1 threads. The environment of the host does not reach it (--clean-env).
    tm() {
      local t0=$(date +%s.%N)
      "$MACHO_RUN_LOADER" $RUN_OPT --timeout 120 --env THREADS=$1 "$OUT/thr-parallel" > "$OUT/thr-parallel.out" 2>&1 &&
        grep -qx "done $1" "$OUT/thr-parallel.out" || return 1
      echo "$t0 $(date +%s.%N)" | awk '{printf "%.3f", $2 - $1}'
    }
    # Several tries: the CPUs of a phone or a build host may be busy.
    best=; t1=; t4=
    for try in 1 2 3; do
      t1=$(tm 1) && t4=$(tm 4) || { best=; break; }
      ratio=$(awk -v a=$t1 -v b=$t4 'BEGIN {printf "%.2f", b / a}')
      [ -z "$best" ] || awk -v a=$ratio -v b=$best 'BEGIN {exit !(a < b)}' && best=$ratio
      awk -v r=$best 'BEGIN {exit !(r < 2.5)}' && break
    done
    if [ -z "$best" ]; then
      echo "FAIL thr-parallel: the program fails: $(tail -1 "$OUT/thr-parallel.out")"; fail=$((fail+1))
    elif ! awk -v r=$best 'BEGIN {exit !(r < 2.5)}'; then
      echo "FAIL thr-parallel: 4 threads took $best times as long as 1 (1: ${t1}s, 4: ${t4}s)"; fail=$((fail+1))
    elif [ "${VERBOSE:-0}" = 1 ]; then echo "ok   thr-parallel: 4 threads took $best times as long as 1"; fi
  fi
fi
}
libstdcxx_check() {
# Apple's libstdc++ 4.2.1 of the runtime (LIBSTDCXX=1). Its headers and the stub are those of the SDK, or, without them,
# the headers that the runtime was built with and its dylib. cxxabi.h is in libstdc++ or in libc++abi.
[ -f "$RT/libstdc++.6.dylib" ] && [ "${MACHO_RUN_PREBUILT:-0}" != 1 ] || return 0
local opt mode m x rc inc d lib=-lstdc++.6 more=() h=$SDK/usr/include/c++/4.2.1
if [ -d "$h" ]; then
  inc=(-isystem "$h")
  # The headers that depend on the architecture are the same for all of them.
  for d in "$h"/*-apple-darwin*; do [ ! -f "$d/bits/c++config.h" ] || { inc+=(-isystem "$d"); break; }; done
else
  inc=(-isystem "$(ls -d "$TMPDIR"/libstdcxx-*/include/c++/4.2.1 | tail -1)")
  lib=$RT/libstdc++.6.dylib
  if [ $MACHO_RUN_ARCH = armv6 ]; then inc+=(-idirafter "$RT/libstdcxx/supc++")
  else inc+=(-idirafter "$(ls -d "$TMPDIR"/llvm-project-*/libcxxabi/include | tail -1)"); fi
fi
[ $MACHO_RUN_ARCH != armv6 ] || more=(-lgcc_s.1)
for mode in $MODES; do
  m=$mode; [ $m = none ] && m=
  for opt in -O0 -O2; do
    x=$OUT/libstdcxx$mode$opt
    rm -f "$x"
    "$CLANG_REF" --driver-mode=g++ $opt -std=gnu++98 $m -nostdinc++ -nostdlib++ "${inc[@]}" -fuse-ld="$LD" \
      "$TS/libstdcxx.cpp" "$lib" "${more[@]}" -o "$x" > "$x.ld.log" 2>&1
    n=$((n+1))
    if [ ! -x "$x" ]; then echo "FAIL libstdcxx $mode $opt: does not build"; fail=$((fail+1)); continue; fi
    "$MACHO_RUN_LOADER" $RUN_OPT --timeout 120 "$x" > "$x.out" 2> "$x.err"; rc=$?
    [ $rc = 0 ] || { echo "FAIL libstdcxx $mode $opt: exit $rc: $(grep FAIL "$x.out" | tr '\n' ' ')$(tail -1 "$x.err")"; fail=$((fail+1)); }
  done
done
}
atomic_library_check() {
# The same __atomic_* functions in a program that links libSystem, not libc.a.
[ $MACHO_RUN_ARCH = armv6 ] && return
if [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
  "$CLANG_REF" -O2 -fuse-ld="$LD" $MACHO_RUN_LDFLAGS "$TS/atomic-library.c" -o "$OUT/atomic-library-dyn" > "$OUT/atomic-library-dyn.ld.log" 2>&1
fi
if [ -x "$OUT/atomic-library-dyn" ] || [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
  n=$((n+1))
  if [ ! -x "$OUT/atomic-library-dyn" ]; then echo "FAIL atomic-library-dyn: does not build"; fail=$((fail+1)); else
    "$MACHO_RUN_LOADER" $RUN_OPT --timeout 120 "$OUT/atomic-library-dyn" > "$OUT/atomic-library-dyn.out" 2> "$OUT/atomic-library-dyn.err"; rc=$?
    if [ $rc != 0 ]; then echo "FAIL atomic-library-dyn: exit $rc: $(head -3 "$OUT/atomic-library-dyn.out" | tr '\n' ' ')$(tail -1 "$OUT/atomic-library-dyn.err")"; fail=$((fail+1)); fi
  fi
fi
# An interposed memcpy that uses the atomic that is being copied (selftest/atomic-interpose.c).
if [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
  "$CLANG_REF" -O2 -fuse-ld="$LD" -dynamiclib -install_name @rpath/libatomicinterpose.dylib \
    "$TS/atomic-interpose-lib.c" -o "$OUT/libatomicinterpose.dylib" > "$OUT/atomic-interpose.ld.log" 2>&1
  "$CLANG_REF" -O2 -fuse-ld="$LD" $MACHO_RUN_LDFLAGS "$TS/atomic-interpose.c" "$OUT/libatomicinterpose.dylib" \
    -Wl,-rpath,@loader_path -o "$OUT/atomic-interpose" >> "$OUT/atomic-interpose.ld.log" 2>&1
fi
if [ -x "$OUT/atomic-interpose" ] || [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
  n=$((n+1))
  if [ ! -x "$OUT/atomic-interpose" ]; then echo "FAIL atomic-interpose: does not build"; fail=$((fail+1)); else
    "$MACHO_RUN_LOADER" $RUN_OPT --timeout 30 "$OUT/atomic-interpose" > "$OUT/atomic-interpose.out" 2> "$OUT/atomic-interpose.err"; rc=$?
    if [ $rc != 0 ]; then echo "FAIL atomic-interpose: exit $rc: $(cat "$OUT/atomic-interpose.out")$(tail -1 "$OUT/atomic-interpose.err")"; fail=$((fail+1)); fi
  fi
fi
# std::atomic of a large struct (LIBCXX=1). Clang refuses it for the iOS of armv7 and armv7s.
case $MACHO_RUN_ARCH in armv7|armv7s) return;; esac
[ -f "$RT/libc++.1.dylib" ] || return
if [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
  "$CLANG_REF" --driver-mode=g++ -O1 -std=c++20 -fuse-ld="$LD" $MACHO_RUN_CXXFLAGS "$TS/atomic-library-cxx.cpp" \
    -o "$OUT/atomic-library-cxx" > "$OUT/atomic-library-cxx.ld.log" 2>&1
fi
if [ -x "$OUT/atomic-library-cxx" ] || [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
  n=$((n+1))
  if [ ! -x "$OUT/atomic-library-cxx" ]; then echo "FAIL atomic-library-cxx: does not build"; fail=$((fail+1)); else
    "$MACHO_RUN_LOADER" $RUN_OPT --timeout 120 "$OUT/atomic-library-cxx" > "$OUT/atomic-library-cxx.out" 2> "$OUT/atomic-library-cxx.err"; rc=$?
    if [ $rc != 0 ]; then echo "FAIL atomic-library-cxx: exit $rc: $(cat "$OUT/atomic-library-cxx.out")$(tail -1 "$OUT/atomic-library-cxx.err")"; fail=$((fail+1)); fi
  fi
fi
}
cxx_threads_check() {
# Threads with libc++ (LIBCXX=1): std::thread, mutex and condition variable, exceptions and statics in several threads.
# The test uses thread_local, which armv6, armv7 and armv7s do not have.
case $MACHO_RUN_ARCH in armv6|armv7|armv7s) return;; esac
if [ -f "$RT/libc++.1.dylib" ]; then
  if [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
    "$CLANG_REF" --driver-mode=g++ -O1 -std=c++20 -fuse-ld="$LD" $MACHO_RUN_CXXFLAGS "$TS/thr-cxx.cpp" -o "$OUT/thr-cxx" > "$OUT/thr-cxx.ld.log" 2>&1
  fi
  if [ -x "$OUT/thr-cxx" ] || [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
    n=$((n+1))
    if [ ! -x "$OUT/thr-cxx" ]; then echo "FAIL thr-cxx: does not build"; fail=$((fail+1)); else
      "$MACHO_RUN_LOADER" $RUN_OPT --timeout 120 "$OUT/thr-cxx" > "$OUT/thr-cxx.out" 2> "$OUT/thr-cxx.err"; rc=$?
      if [ $rc != 0 ]; then echo "FAIL thr-cxx: exit $rc: $(grep FAIL "$OUT/thr-cxx.out" | tr '\n' ' ')$(tail -1 "$OUT/thr-cxx.err")"; fail=$((fail+1)); fi
    fi
  fi
fi
}
# backtrace_symbols names the frames with dladdr, which a static program does not have: a program that links libSystem
# dynamically. The expected output is that of macOS 26 (the 64-bit format of the lines).
backtrace_check() {
[ $KIND = arm64 ] || [ $KIND = x86_64 ] || return 0
local rc
if [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
  rm -f "$OUT/backtrace-dyn"
  "$CLANG_REF" -O2 -fuse-ld="$LD" "$TS/backtrace.c" -o "$OUT/backtrace-dyn" > "$OUT/backtrace-dyn.ld.log" 2>&1
fi
n=$((n+1))
if [ ! -x "$OUT/backtrace-dyn" ]; then echo "FAIL backtrace: does not build"; fail=$((fail+1)); return; fi
"$MACHO_RUN_LOADER" $RUN_OPT --timeout 60 "$OUT/backtrace-dyn" arg1 > "$OUT/backtrace-dyn.out" 2>&1; rc=$?
if [ $rc != 0 ]; then echo "FAIL backtrace: exit $rc: $(tail -1 "$OUT/backtrace-dyn.out")"; fail=$((fail+1))
elif ! diff -q "$TS/backtrace.expected" "$OUT/backtrace-dyn.out" > /dev/null; then
  echo "FAIL backtrace: output differs from backtrace.expected:"
  diff "$TS/backtrace.expected" "$OUT/backtrace-dyn.out" | head; fail=$((fail+1))
fi
}
# The runtime's initializers run before the program's: the program starts without floating point exception flags.
fp_start_check() {
[ $KIND != arm64_32 ] && [ $KIND != i386 ] || return 0
local rc
if [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
  rm -f "$OUT/fp-start-dyn"
  "$CLANG_REF" -O2 -fuse-ld="$LD" "$TS/fp-start.c" -o "$OUT/fp-start-dyn" > "$OUT/fp-start-dyn.ld.log" 2>&1
fi
n=$((n+1))
if [ ! -x "$OUT/fp-start-dyn" ]; then echo "FAIL fp-start: does not build"; fail=$((fail+1)); return; fi
"$MACHO_RUN_LOADER" $RUN_OPT --timeout 60 "$OUT/fp-start-dyn" > "$OUT/fp-start-dyn.out" 2>&1; rc=$?
[ $rc = 0 ] || { echo "FAIL fp-start: check $rc failed"; fail=$((fail+1)); }
}
# The same for libdispatch, whose initializer is one of them.
dispatch_start_check() {
local rc
if [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
  rm -f "$OUT/dispatch-start-dyn"
  "$CLANG_REF" -O2 -fblocks -fuse-ld="$LD" "$TS/dispatch-start.c" -o "$OUT/dispatch-start-dyn" > "$OUT/dispatch-start-dyn.ld.log" 2>&1
fi
n=$((n+1))
if [ ! -x "$OUT/dispatch-start-dyn" ]; then echo "FAIL dispatch-start: does not build"; fail=$((fail+1)); return; fi
"$MACHO_RUN_LOADER" $RUN_OPT --timeout 60 "$OUT/dispatch-start-dyn" > "$OUT/dispatch-start-dyn.out" 2>&1; rc=$?
[ $rc = 0 ] || { echo "FAIL dispatch-start: exit $rc: $(tail -1 "$OUT/dispatch-start-dyn.out")"; fail=$((fail+1)); }
}
personality_check() {
# C++ exceptions through C frames with cleanups (___gcc_personality_v0), dynamically linked against the SDK. The C
# library has it for the 64-bit targets and i386.
case $KIND in arm64|arm64_32|x86_64|i386) ;; *) return;; esac
[ -f "$RT/libc++.1.dylib" ] || return
if [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
  rm -f "$OUT/personality"
  "$CLANG_REF" -O2 -fexceptions -c "$TS/personality-c.c" -o "$OUT/personality-c.o" > "$OUT/personality.ld.log" 2>&1 \
    && "$CLANG_REF" --driver-mode=g++ -O2 -fuse-ld="$LD" "$TS/personality-main.cpp" "$OUT/personality-c.o" \
      -o "$OUT/personality" >> "$OUT/personality.ld.log" 2>&1
fi
n=$((n+1))
if [ ! -x "$OUT/personality" ]; then echo "FAIL personality: does not build"; fail=$((fail+1)); return; fi
"$MACHO_RUN_LOADER" $RUN_OPT "$OUT/personality" > "$OUT/personality.out" 2> "$OUT/personality.err"; rc=$?
if [ $rc != 0 ]; then echo "FAIL personality: exit $rc: $(tail -1 "$OUT/personality.err")"; fail=$((fail+1))
elif ! diff "$TS/personality.expected" "$OUT/personality.out" > /dev/null; then
  echo "FAIL personality: output differs from personality.expected"; fail=$((fail+1)); fi
}
dlfcn_check() {
# dlopen, dlsym, dlclose, dlerror, dladdr, weak imports and the image callbacks: the dylibs of
# selftest/dlfcn-*.c in $OUT/dl (see dlfcn-main.c), then the program, also with DYLD_LIBRARY_PATH; interposing.
local D=$OUT/dl L=$OUT/dl.ld.log S=$TS tlv= rc
case $MACHO_RUN_ARCH in armv6|armv7|armv7s) tlv=-DNO_TLV;; esac
dlcc() { "$CLANG_REF" -O2 -fuse-ld="$LD" "$@" >> "$L" 2>&1; }
if [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
  rm -rf "$D"; mkdir -p "$D/sub" "$D/envdir" "$D/link" "$D/sreal" "$D/slink"; : > "$L"
  dlcc -dynamiclib -install_name @rpath/libdltlv.dylib "$S/dlfcn-tlv.c" -o "$D/sub/libdltlv.dylib" 2> /dev/null
  dlcc -dynamiclib -install_name @rpath/libdldep.dylib "$S/dlfcn-dep.c" -o "$D/sub/libdldep.dylib"
  dlcc -dynamiclib $tlv -install_name @rpath/libdlplugin.dylib "$S/dlfcn-plugin.c" -L"$D/sub" -ldldep \
    -Wl,-rpath,@loader_path -o "$D/sub/libdlplugin.dylib"
  dlcc -bundle $tlv -DSECOND -DFLAT "$S/dlfcn-plugin.c" -L"$D/sub" -ldldep \
    -Wl,-rpath,@loader_path -undefined dynamic_lookup -o "$D/sub/libdlplugin2.dylib"
  dlcc -dynamiclib $tlv -DSECOND -install_name libdlenv.dylib "$S/dlfcn-plugin.c" -L"$D/sub" -ldldep \
    -Wl,-rpath,@loader_path/../sub -o "$D/envdir/libdlenv.dylib"
  dlcc -dynamiclib -DWITH_SYM -install_name @loader_path/libdlweak.dylib "$S/dlfcn-weak.c" -o "$D/link/libdlweak.dylib"
  dlcc -dynamiclib -install_name @loader_path/libdlweak.dylib "$S/dlfcn-weak.c" -o "$D/libdlweak.dylib"
  dlcc -dynamiclib -DGONE -install_name @loader_path/libdlgone.dylib "$S/dlfcn-weak.c" -o "$D/link/libdlgone.dylib"
  dlcc -dynamiclib -install_name @rpath/libdlmissing.dylib "$S/dlfcn-weak.c" -o "$D/link/libdlmissing.dylib"
  dlcc -dynamiclib -install_name @rpath/libdlbroken.dylib "$S/dlfcn-broken.c" "$D/link/libdlmissing.dylib" \
    -o "$D/sub/libdlbroken.dylib"
  dlcc -dynamiclib -install_name @rpath/libdlinterpose.dylib "$S/dlfcn-interpose-lib.c" -o "$D/sub/libdlinterpose.dylib"
  dlcc "$S/dlfcn-interpose.c" "$D/sub/libdlinterpose.dylib" -Wl,-rpath,@loader_path/sub -o "$D/dlfcn-interpose"
  dlcc -dynamiclib -install_name @rpath/libinterposelibc.dylib "$S/interpose-libc-lib.c" -o "$D/sub/libinterposelibc.dylib"
  dlcc "$S/interpose-libc.c" "$D/sub/libinterposelibc.dylib" -Wl,-rpath,@loader_path/sub -o "$D/interpose-libc"
  dlcc -DMRUN_ONLY "$S/dyld-queries.c" -o "$D/dyld-queries"
  dlcc "$S/dyld-callbacks.c" -o "$D/dyld-callbacks"
  dlcc -dynamiclib -install_name @rpath/libdlinit.dylib "$S/dlfcn-init-lib.c" -o "$D/sub/libdlinit.dylib"
  dlcc "$S/dlfcn-init.c" -o "$D/dlfcn-init"
  dlcc "$S/dlfcn-many.c" -o "$D/dlfcn-many"
  dlcc -dynamiclib -install_name @rpath/libcxaexit.dylib "$S/cxa-exit-lib.c" -o "$D/sub/libcxaexit.dylib"
  dlcc "$S/cxa-exit.c" "$D/sub/libcxaexit.dylib" -Wl,-rpath,@loader_path/sub -o "$D/cxa-exit"
  dlcc -dynamiclib -install_name @rpath/libdlsymlink.dylib "$S/dyld-symlink-lib.c" -o "$D/sreal/libdlsymlink.dylib"
  dlcc "$S/dyld-symlink.c" "$D/sreal/libdlsymlink.dylib" -Wl,-rpath,@executable_path -o "$D/sreal/dyld-symlink"
  ln -s ../sreal/dyld-symlink "$D/slink/dyld-symlink"; ln -s ../sreal/libdlsymlink.dylib "$D/slink/liblink.dylib"
  dlcc $tlv "$S/dlfcn-main.c" "$D/link/libdlweak.dylib" -Wl,-weak_library,"$D/link/libdlgone.dylib" \
    -Wl,-rpath,/nonexistent/dl -Wl,-rpath,@loader_path/sub -o "$D/dlfcn-main"
fi
n=$((n+3))
if [ ! -x "$D/dlfcn-main" ] || [ ! -x "$D/dlfcn-interpose" ]; then echo "FAIL dlfcn: does not build (see $L)"; fail=$((fail+3)); return; fi
"$MACHO_RUN_LOADER" $RUN_OPT "$D/dlfcn-main" > "$OUT/dlfcn.out" 2> "$OUT/dlfcn.err"; rc=$?
[ $rc = 0 ] || { echo "FAIL dlfcn: exit $rc: $(cat "$OUT/dlfcn.out")$(tail -1 "$OUT/dlfcn.err")"; fail=$((fail+1)); }
"$MACHO_RUN_LOADER" $RUN_OPT --env DYLD_LIBRARY_PATH="$D/envdir" "$D/dlfcn-main" env > "$OUT/dlfcn-env.out" 2> "$OUT/dlfcn-env.err"; rc=$?
[ $rc = 0 ] || { echo "FAIL dlfcn env: exit $rc: $(cat "$OUT/dlfcn-env.out")$(tail -1 "$OUT/dlfcn-env.err")"; fail=$((fail+1)); }
"$MACHO_RUN_LOADER" $RUN_OPT "$D/dlfcn-interpose" > "$OUT/dlfcn-interpose.out" 2> "$OUT/dlfcn-interpose.err"; rc=$?
[ $rc = 0 ] || { echo "FAIL dlfcn-interpose: check $rc failed: $(tail -1 "$OUT/dlfcn-interpose.err")"; fail=$((fail+1)); }
# Interposing of malloc and free also for the calls inside the C library (selftest/interpose-libc.c).
n=$((n+1))
"$MACHO_RUN_LOADER" $RUN_OPT "$D/interpose-libc" > "$OUT/interpose-libc.out" 2> "$OUT/interpose-libc.err"; rc=$?
[ $rc = 0 ] || { echo "FAIL interpose-libc: check $rc failed: $(tail -1 "$OUT/interpose-libc.err")"; fail=$((fail+1)); }
# _NSGetArgv, getsectiondata, the header of dyld and no shared cache (selftest/dyld-queries.c).
n=$((n+1))
"$MACHO_RUN_LOADER" $RUN_OPT "$D/dyld-queries" > "$OUT/dyld-queries.out" 2> "$OUT/dyld-queries.err"; rc=$?
[ $rc = 0 ] || { echo "FAIL dyld-queries: check $rc failed: $(tail -1 "$OUT/dyld-queries.err")"; fail=$((fail+1)); }
# A program and a dylib behind symbolic links (selftest/dyld-symlink.c).
n=$((n+1))
(cd "$D" && exec "$MACHO_RUN_LOADER" $RUN_OPT ./slink/dyld-symlink slink/liblink.dylib) > "$OUT/dyld-symlink.out" 2> "$OUT/dyld-symlink.err"; rc=$?
[ $rc = 0 ] || { echo "FAIL dyld-symlink: check $rc failed: $(tail -1 "$OUT/dyld-symlink.err")"; fail=$((fail+1)); }
# An initializer that waits for a thread that calls dlsym (selftest/dlfcn-init.c).
n=$((n+1))
"$MACHO_RUN_LOADER" $RUN_OPT "$D/dlfcn-init" > "$OUT/dlfcn-init.out" 2> "$OUT/dlfcn-init.err"; rc=$?
[ $rc = 0 ] || { echo "FAIL dlfcn-init: exit $rc: $(cat "$OUT/dlfcn-init.out")$(tail -1 "$OUT/dlfcn-init.err")"; fail=$((fail+1)); }
# The descriptors of unloaded images (selftest/dlfcn-many.c).
n=$((n+1))
(ulimit -Sn 1024; ulimit -Hn 2048; exec "$MACHO_RUN_LOADER" $RUN_OPT "$D/dlfcn-many") > "$OUT/dlfcn-many.out" 2> "$OUT/dlfcn-many.err"; rc=$?
[ $rc = 0 ] || { echo "FAIL dlfcn-many: exit $rc: $(cat "$OUT/dlfcn-many.out")$(tail -1 "$OUT/dlfcn-many.err")"; fail=$((fail+1)); }
# _dyld_register_func_for_add_image from several threads at once (selftest/dyld-callbacks.c).
n=$((n+1))
"$MACHO_RUN_LOADER" $RUN_OPT "$D/dyld-callbacks" > "$OUT/dyld-callbacks.out" 2> "$OUT/dyld-callbacks.err"; rc=$?
[ $rc = 0 ] || { echo "FAIL dyld-callbacks: exit $rc: $(cat "$OUT/dyld-callbacks.out")$(tail -1 "$OUT/dyld-callbacks.err")"; fail=$((fail+1)); }
# __cxa_atexit from a thread while exit frees the list of destructors (selftest/cxa-exit.c).
n=$((n+1))
"$MACHO_RUN_LOADER" $RUN_OPT "$D/cxa-exit" > "$OUT/cxa-exit.out" 2> "$OUT/cxa-exit.err"; rc=$?
[ $rc = 0 ] || { echo "FAIL cxa-exit: exit $rc: $(tail -1 "$OUT/cxa-exit.err")"; fail=$((fail+1)); }
# C++ weak definitions across images (LIBCXX=1, an SDK with the libc++ headers): selftest/dlfcn-cxx.cpp.
[ -f "$RT/libc++.1.dylib" ] && [ -f "$SDK/usr/include/c++/v1/filesystem" ] || return
if [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
  local X=("$CLANG_REF" --driver-mode=g++ -O2 -std=c++17 -fuse-ld="$LD")
  "${X[@]}" -dynamiclib -install_name @rpath/libdlcxx.dylib "$S/dlfcn-cxx-lib.cpp" -o "$D/libdlcxx.dylib" >> "$L" 2>&1
  "${X[@]}" -dynamiclib -install_name @rpath/libdlcxx2.dylib "$S/dlfcn-cxx-lib.cpp" -o "$D/libdlcxx2.dylib" >> "$L" 2>&1
  "${X[@]}" "$S/dlfcn-cxx.cpp" "$D/libdlcxx.dylib" -Wl,-rpath,@loader_path -o "$D/dlfcn-cxx" >> "$L" 2>&1
fi
n=$((n+1))
if [ ! -x "$D/dlfcn-cxx" ]; then echo "FAIL dlfcn-cxx: does not build (see $L)"; fail=$((fail+1)); return; fi
"$MACHO_RUN_LOADER" $RUN_OPT "$D/dlfcn-cxx" > "$OUT/dlfcn-cxx.out" 2> "$OUT/dlfcn-cxx.err"; rc=$?
[ $rc = 0 ] || { echo "FAIL dlfcn-cxx: exit $rc: $(cat "$OUT/dlfcn-cxx.out")$(tail -1 "$OUT/dlfcn-cxx.err")"; fail=$((fail+1)); }
}
# The debugger stub (macho-run --gdb, Unicorn only): LLDB and GDB connect to a -g program (selftest/gdbstub.c), stop at
# breakpoints in two threads and at a watchpoint, step, show the frames and the variables, see a SIGSEGV and let the
# program end. Skipped
# without lldb (LLDB=<path>, else lldb in PATH or in CLANG_DIR); the GDB part needs a gdb with the architecture.
gdbstub_check() {
  local P=$OUT/gdbstub L=$OUT/gdbstub.log lldb=${LLDB:-$(command -v lldb || command -v "$CLANG_DIR/lldb")} mode= w
  [ -n "$lldb" ] && [ -x "$lldb" ] || { echo "selftest: gdbstub skipped, no lldb"; return; }
  [ "$MODES" = none ] || mode=-mthumb
  if [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
    rm -f "$P" "$P-dl" "$P-plugin.dylib"
    "$CLANG_REF" -g -O0 $mode -c "$TS/gdbstub.c" -o "$P.o" > "$L" 2>&1 \
      && "$CLANG_REF" -fuse-ld="$LD" "$P.o" -o "$P" >> "$L" 2>&1
    "$CLANG_REF" -g -O0 $mode -c "$TS/gdbstub-plugin.c" -o "$P-plugin.o" >> "$L" 2>&1 \
      && "$CLANG_REF" -fuse-ld="$LD" -dynamiclib "$P-plugin.o" -o "$P-plugin.dylib" >> "$L" 2>&1 \
      && "$CLANG_REF" -g -O0 $mode -c "$TS/gdbstub-dl.c" -o "$P-dl.o" >> "$L" 2>&1 \
      && "$CLANG_REF" -fuse-ld="$LD" "$P-dl.o" -o "$P-dl" >> "$L" 2>&1
  fi
  # The host that runs prebuilt programs has lldb, the one that built them may not have had it.
  [ "${MACHO_RUN_PREBUILT:-0}" != 1 ] || [ -x "$P" ] || { echo "selftest: gdbstub skipped, not built"; return; }
  n=$((n+1))
  [ -x "$P" ] || { echo "FAIL gdbstub: does not build (see $L)"; fail=$((fail+1)); return; }
  # gdbstub_run NAME DEBUGGER-COMMAND... (the port is @PORT@) -- PROGRAM-ARGS: the program's output and exit status go
  # to $P.NAME.prog, the debugger's to $P.NAME.out.
  gdbstub_run() {
    local name=$1 port= i cmd=(); shift
    while [ "$1" != -- ]; do cmd+=("$1"); shift; done; shift
    rm -f "$P.$name.err" "$P.$name.out" "$P.$name.prog"
    ( "$MACHO_RUN_LOADER" $MODE_OPT --gdb 0 "${PROG:-$P}" "$@" > "$P.$name.prog" 2> "$P.$name.err"; echo "exit $?" >> "$P.$name.prog" ) &
    for i in $(seq 100); do
      port=$(sed -n 's/.*waiting for a debugger on 127.0.0.1:\([0-9]*\)$/\1/p' "$P.$name.err" 2> /dev/null)
      [ -n "$port" ] && break; sleep 0.1
    done
    if [ -z "$port" ]; then
      kill $! 2> /dev/null; wait
      echo "FAIL gdbstub $name: the loader does not wait for a debugger: $(tail -1 "$P.$name.err")"; fail=$((fail+1))
      return 1
    fi
    timeout 120 "${cmd[@]//@PORT@/$port}" < /dev/null > "$P.$name.out" 2>&1
    wait
  }
  gdbstub_match() { # NAME PATTERN...: every pattern matches a line of $P.NAME.out, in this order
    local name=$1 pat ln skip=0; shift
    for pat in "$@"; do
      ln=$(tail -n +$((skip+1)) "$P.$name.out" | grep -n -E -m1 -- "$pat" | cut -d: -f1)
      [ -n "$ln" ] || { echo "FAIL gdbstub $name: no line (in this order) matches $pat, see $P.$name.out"; fail=$((fail+1)); return 1; }
      skip=$((skip+ln))
    done
  }
  gdbstub_run lldb "$lldb" -b -o "gdb-remote @PORT@" -o "b square" -o c -o bt -o "frame variable" -o "thread step-inst" \
    -o n -o "frame variable y" -o "br modify -i 2 1" -o c -o "thread list" -o bt -o "br del 1" -o c -- a &&
  gdbstub_match lldb 'stop reason = signal SIGTRAP' 'stop reason = breakpoint 1\.1' 'frame #0: .*`square\(x=1\) at gdbstub\.c:8' \
    'frame #1: .*`main\(argc=2, argv=0x[0-9a-f]+\) at gdbstub\.c:22' '^\(int\) x = 1$' 'stop reason = instruction step into' \
    'stop reason = step over' '^\(int\) y = 1$' 'stop reason = breakpoint 1\.1' 'thread #1: tid = 0x0001' \
    '^\* thread #2: tid = 0x0002, .*`square\(x=4\) at gdbstub\.c:8' 'frame #1: .*`worker\(arg=0x0*4\) at gdbstub\.c:13' \
    'exited with status = 0' &&
    { grep -q '^total=14 counter=16$' "$P.lldb.prog" || { echo "FAIL gdbstub lldb: program: $(tr '\n' ' ' < "$P.lldb.prog")"; fail=$((fail+1)); }; }
  # A watchpoint on a local: the stop comes after the store, with the old and the new value (LLDB steps off the
# breakpoint first, so the first continue can already stop at the store of 0).
  n=$((n+1))
  gdbstub_run lldb-watch "$lldb" -b -o "gdb-remote @PORT@" -o "b main" -o c -o "watchpoint set variable total" -o c -o c \
    -o "frame variable total" -o "watchpoint delete 1" -o c -- a &&
    gdbstub_match lldb-watch 'Watchpoint created' 'Watchpoint 1 hit' 'old value: 0' 'new value: 1' '^\(int\) total = [15]$' \
      'exited with status = 0'
  n=$((n+1))
  gdbstub_run lldb-segv "$lldb" -b -o "gdb-remote @PORT@" -o c -- a b &&
    gdbstub_match lldb-segv 'stop reason = signal SIGSEGV' 'gdbstub\.c:31'
  # GDB: "set osabi none" makes it take the dylibs from qXfer:libraries (its Darwin support looks for dyld instead).
  w=$(case $KIND in (arm64) echo aarch64;; (armv*) echo arm;; (x86_64) echo i386:x86-64;; (i386) echo i386;; esac)
  if command -v gdb > /dev/null && [ -n "$w" ] && gdb -nx -batch -ex "set architecture $w" > /dev/null 2>&1; then
    n=$((n+1))
    gdbstub_run gdb gdb -nx -batch -ex "set osabi none" -ex "target remote 127.0.0.1:@PORT@" -ex "info sharedlibrary" \
      -ex "b square" -ex c -ex bt -ex "info locals" -ex next -ex "info locals" -ex finish -ex "delete" -ex detach "$P" -- a &&
      gdbstub_match gdb '/libsystem$' 'Breakpoint 1, square \(x=1\) at .*gdbstub\.c:8' 'in main \(argc=2, argv=0x[0-9a-f]+\) at .*gdbstub\.c:22' \
      '^9[[:space:]]+return y;' '^y = 1$' 'Value returned is \$1 = 1' 'Inferior 1 .* detached' &&
      { grep -q '^exit 0$' "$P.gdb.prog" || { echo "FAIL gdbstub gdb: program: $(tr '\n' ' ' < "$P.gdb.prog")"; fail=$((fail+1)); }; }
    # A breakpoint in a dylib that dlopen loads at an address other than its linked one: GDB relocates it after the stop
    # with "library:".
    n=$((n+1))
    if [ ! -x "$P-dl" ]; then echo "FAIL gdbstub gdb-dlopen: does not build (see $L)"; fail=$((fail+1))
    else
      PROG=$P-dl gdbstub_run gdb-dlopen gdb -nx -batch -ex "set osabi none" -ex "target remote 127.0.0.1:@PORT@" \
        -ex "set breakpoint pending on" -ex "b plugin_triple" -ex c -ex bt -ex c "$P-dl" -- "$P-plugin.dylib" &&
        gdbstub_match gdb-dlopen 'Breakpoint 1, plugin_triple \(x=5\) at .*gdbstub-plugin\.c:3' \
          'in main \(argc=2, argv=0x[0-9a-f]+\) at .*gdbstub-dl\.c:9' 'exited normally'
    fi
  fi
}
# The buffering of stdout: fully buffered for a pipe, line buffered for a terminal (when script exists), stderr not
# buffered (see selftest/stdio-tty.c).
stdio_tty_check() {
  local tm=${MODES%% *} got
  [ "$tm" = none ] && tm=
  "$CLANG_REF" -O2 $tm -c "$TS/stdio-tty.c" -o "$OUT/stdio-tty.o" 2> "$OUT/stdio-tty.cc.log" \
    && "$LINK_STATIC" -o "$OUT/stdio-tty" "$OUT/stdio-tty.o" 2> "$OUT/stdio-tty.ld.log"
  n=$((n+1))
  if [ ! -x "$OUT/stdio-tty" ]; then echo "FAIL stdio-tty: does not build"; fail=$((fail+1)); return; fi
  got=$("$MACHO_RUN_LOADER" $RUN_OPT "$OUT/stdio-tty" 2>&1 < /dev/null | cat)
  [ "$got" = "$(printf '12E3one two\nthree45P')" ] || { echo "FAIL stdio-tty: pipe: got '$got'"; fail=$((fail+1)); }
  if command -v script > /dev/null && script -q -E never -c true /dev/null > /dev/null 2>&1; then
    n=$((n+1))
    got=$(script -q -e -E never -c "$MACHO_RUN_LOADER $RUN_OPT --timeout 20 $OUT/stdio-tty" /dev/null 2>&1 < /dev/null | tr -d '\r')
    [ "$got" = "$(printf '1one two\n2E3three4P5')" ] || { echo "FAIL stdio-tty: terminal: got '$got'"; fail=$((fail+1)); }
  fi
}
# The settings of the terminal that macho-run was started on (selftest/tty-settings.c, tty-password.c): the host side,
# tests/tty-host.py, runs each case in a pseudo terminal of its own. Terminal settings need a Linux host.
tty_check() {
  local tm=${MODES%% *} p
  [ "$tm" = none ] && tm=
  [ "$(uname -s)" = Linux ] && command -v python3 > /dev/null || return 0
  for p in tty-settings tty-password; do
    "$CLANG_REF" -O2 $tm -c "$TS/$p.c" -o "$OUT/$p.o" 2> "$OUT/$p.cc.log" \
      && "$LINK_STATIC" -o "$OUT/$p" "$OUT/$p.o" 2> "$OUT/$p.ld.log"
    [ -x "$OUT/$p" ] || { echo "FAIL $p: does not build"; n=$((n+1)); fail=$((fail+1)); return; }
  done
  n=$((n+1))
  python3 "$B/tests/tty-host.py" "$OUT/tty-settings" "$OUT/tty-password" "$MACHO_RUN_LOADER" $RUN_OPT || fail=$((fail+1))
}
# A session of the debugger stub (macho-run --gdb, Unicorn only) in the protocol itself (selftest/gdb-session.c,
# tests/gdb-session.py): the packets for threads, registers, memory, break- and watchpoints, steps and resuming.
gdbsession_check() {
  local tm=
  [ "$MODES" = none ] || tm=-mthumb
  command -v python3 > /dev/null || return 0
  n=$((n+1))
  "$CLANG_REF" -O0 $tm -c "$TS/gdb-session.c" -o "$OUT/gdb-session.o" 2> "$OUT/gdb-session.cc.log" \
    && "$CLANG_REF" -fuse-ld="$LD" "$OUT/gdb-session.o" -o "$OUT/gdb-session" 2> "$OUT/gdb-session.ld.log" ||
    { echo "FAIL gdb-session: does not build"; fail=$((fail+1)); return; }
  timeout 180 python3 -I "$B/tests/gdb-session.py" "$OUT/gdb-session" "$MACHO_RUN_LOADER" $MODE_OPT || fail=$((fail+1))
}
# AddressSanitizer reports (tests/asan/run.sh builds its own programs for macOS, x86_64 and arm64, in the mode of this
# run; skipped without LLVM's ASan runtime).
asan_check() {
  case $MACHO_RUN_ARCH in arm64|x86_64) ;; *) return;; esac
  [ "${MACHO_RUN_PREBUILT:-0}" != 1 ] || return
  local out rc
  out=$(env -u MACHO_RUN_PLATFORM -u MACHO_RUN_TARGET -u MACHO_RUN_VERSION_MIN MACHO_RUN_ARCH=$MACHO_RUN_ARCH MACHO_RUN_LOADER="$MACHO_RUN_LOADER" ASAN_OUT="$OUT/asan" \
    MACHO_RUN_NATIVE=$([ -n "$NATIVE_OPT" ] && echo 1 || echo 0) "$B/tests/asan/run.sh" 2>&1); rc=$?
  case $out in *skipped*) echo "limit asan: $(echo "$out" | head -1)"; return;; esac
  n=$((n+1))
  if [ $rc != 0 ]; then echo "$out" | grep -v '^asan '; echo "FAIL asan: $(echo "$out" | tail -1)"; fail=$((fail+1)); fi
  # As iOS programs with the runtime ASAN_IOS_RT (Xcode's libclang_rt.asan_ios_dynamic.dylib), when it is set.
  [ $MACHO_RUN_ARCH = arm64 ] && [ -f "${ASAN_IOS_RT:-}" ] || return
  out=$(env -u MACHO_RUN_PLATFORM -u MACHO_RUN_TARGET -u MACHO_RUN_VERSION_MIN MACHO_RUN_ARCH=arm64 ASAN_PLATFORM=ios ASAN_RT="$ASAN_IOS_RT" \
    ASAN_CFLAGS="-mllvm -asan-guard-against-version-mismatch=0" MACHO_RUN_LOADER="$MACHO_RUN_LOADER" ASAN_OUT="$OUT/asan-ios" \
    MACHO_RUN_NATIVE=$([ -n "$NATIVE_OPT" ] && echo 1 || echo 0) "$B/tests/asan/run.sh" 2>&1); rc=$?
  n=$((n+1))
  if [ $rc != 0 ]; then echo "$out" | grep -v '^asan '; echo "FAIL asan-ios: $(echo "$out" | tail -1)"; fail=$((fail+1)); fi
}
# vm-region as a dyld-linked program, which has the platform of the run: the end of the address space of an iOS (or
# other device) program is that of such a device (syscalls/memory/vm-region.cpp).
vm_dyn_check() {
  case $KIND in arm64|x86_64) ;; *) return;; esac
  local rc
  [ "${MACHO_RUN_PREBUILT:-0}" = 1 ] || "$CLANG_REF" -O2 -DDYLD_LINKED -fuse-ld="$LD" "$TS/vm-region.c" -o "$OUT/vm-region-dyn" \
    > "$OUT/vm-region-dyn.ld.log" 2>&1
  n=$((n+1))
  if [ ! -x "$OUT/vm-region-dyn" ]; then echo "FAIL vm-region-dyn: does not build"; fail=$((fail+1)); return; fi
  "$MACHO_RUN_LOADER" $RUN_OPT --timeout 60 "$OUT/vm-region-dyn" > "$OUT/vm-region-dyn.out" 2>&1; rc=$?
  [ $rc = 0 ] && [ "$VERBOSE" = 1 ] && echo "ok   vm-region-dyn: $(tail -1 "$OUT/vm-region-dyn.out")"
  [ $rc = 0 ] || { echo "FAIL vm-region-dyn: exit $rc: $(head -3 "$OUT/vm-region-dyn.out" | tr '\n' ' ')"; fail=$((fail+1)); }
}
# dyn_check <name> [clang options]: a test program linked with dyld, whose output has to be that of <name>.expected.
dyn_check() {
  local name=$1 rc; shift
  [ "${MACHO_RUN_PREBUILT:-0}" = 1 ] || { rm -f "$OUT/$name"
    "$CLANG_REF" -O2 -DDYLD_LINKED -fuse-ld="$LD" "$@" "$TS/$name.c" -o "$OUT/$name" > "$OUT/$name.ld.log" 2>&1; }
  n=$((n+1))
  if [ ! -x "$OUT/$name" ]; then echo "FAIL $name: does not build"; fail=$((fail+1)); return; fi
  "$MACHO_RUN_LOADER" $RUN_OPT --timeout 60 "$OUT/$name" arg1 > "$OUT/$name.out" 2> "$OUT/$name.err"; rc=$?
  if [ $rc != 0 ]; then echo "FAIL $name: exit $rc: $(tail -1 "$OUT/$name.err")"; fail=$((fail+1))
  elif ! diff "$TS/$name.expected" "$OUT/$name.out" > "$OUT/$name.diff"; then
    echo "FAIL $name: output differs from $name.expected:"; head "$OUT/$name.diff"; fail=$((fail+1))
  elif [ "$VERBOSE" = 1 ]; then echo "ok   $name"; fi
}
# A thread that the native helper cannot start: pthread_create returns EAGAIN. A limit of one process, which does not bind
# root, makes the clone of the helper fail, while the loader still starts its own thread for the new one.
thr_clone_fail_check() {
local P=$OUT/thr-clone-fail hm=${MODES%% *} pid helper= p i soft rc fds leaked=
[ -n "$NATIVE_OPT" ] && [ $REAL = 1 ] && [ -d /proc/self ] || return 0
[ "$(id -u)" != 0 ] && command -v prlimit > /dev/null || { echo "limit thr-clone-fail: skipped, needs prlimit and a user that is not root"; return 0; }
[ "$hm" = none ] && hm=
n=$((n+1))
"$CLANG_REF" -O2 $hm -c "$TS/thr-clone-fail.c" -o "$P.o" 2> "$P.cc.log" && "$LINK_STATIC" -o "$P" "$P.o" 2> "$P.ld.log"
[ -x "$P" ] || { echo "FAIL thr-clone-fail: does not build"; fail=$((fail+1)); return; }
rm -f "$P.in"; mkfifo "$P.in"; : > "$P.out"
"$MACHO_RUN_LOADER" $RUN_OPT --timeout 60 "$P" < "$P.in" > "$P.out" 2> "$P.err" &
pid=$!
exec 7> "$P.in"
for i in $(seq 300); do [ -s "$P.out" ] && break; sleep 0.1; done
for p in $(grep -l "^PPid:[[:space:]]*$pid\$" /proc/[0-9]*/status 2> /dev/null | cut -d/ -f3); do
  [ "$(readlink /proc/$p/exe)" = "$(readlink /proc/$pid/exe)" ] || helper=$p
done
soft=$([ -n "$helper" ] && prlimit --pid $helper --nproc --noheadings --output SOFT) && prlimit --pid $helper --nproc=1:
fds=$(ls /proc/$pid/fd | wc -l)
echo >&7
for i in $(seq 300); do [ "$(wc -l < "$P.out")" -ge 2 ] && break; sleep 0.1; done
[ -n "$soft" ] && prlimit --pid $helper --nproc=$soft: 2> /dev/null
# the threads of the loader end on their own
for i in $(seq 100); do leaked=$(($(ls /proc/$pid/fd | wc -l) - fds)); [ $leaked -lt 10 ] && break; sleep 0.1; done
echo >&7
exec 7>&-
wait $pid; rc=$?
[ -n "$soft" ] && [ $rc = 0 ] && [ $leaked -lt 10 ] || { echo "FAIL thr-clone-fail: exit $rc, $leaked descriptors left: $(tail -n +2 "$P.out") $(tail -1 "$P.err")"; fail=$((fail+1)); }
}
# What the programs of Go, Rust and others need of the start of a process: the thread data at a fixed address, and on x86_64
# a program for macOS 10.7 (LC_VERSION_MIN_MACOSX) with LC_UNIXTHREAD and without main.
thr_fixed_slots_check() {
  case $KIND in arm64|x86_64) dyn_check thr-fixed-slots;; esac
}
unixthread_start_check() {
  [ $KIND = x86_64 ] && [ "$MACHO_RUN_PLATFORM" = macos ] || return
  dyn_check unixthread-start -target x86_64-apple-macos10.7 -nostartfiles -Wl,-e,_begin
}
# The runtime of a program with LC_VERSION_MIN_MACOSX, which the loader takes from that command (version-min-macos.c).
version_min_macos_check() {
  [ $KIND = x86_64 ] && [ "$MACHO_RUN_PLATFORM" = macos ] || return
  MACHO_RUN_OS_VERSION=12.3 dyn_check version-min-macos -target x86_64-apple-macos10.13
  [ "${MACHO_RUN_PREBUILT:-0}" != 1 ] || return
  local commands; commands=$("$CLANG_DIR/llvm-objdump" --macho --private-headers "$OUT/version-min-macos" 2>&1)
  n=$((n+1))
  case $commands in
    *LC_BUILD_VERSION*) ;;
    *LC_VERSION_MIN_MACOSX*) return;;
  esac
  echo "FAIL version-min-macos: not linked with LC_VERSION_MIN_MACOSX alone"; fail=$((fail+1))
}
# A program that starts with SIGCHLD ignored. The loader gets that from the shell.
start_sigchld_check() {
  case $MACHO_RUN_ARCH in armv7k|arm64_32) return;; esac # no posix_spawn
  local P=$OUT/start-sigchld
  [ "${MACHO_RUN_PREBUILT:-0}" = 1 ] ||
    "$CLANG_REF" -O2 -fuse-ld="$LD" "$TS/start-sigchld.c" -o "$P" > "$P.ld.log" 2>&1
  n=$((n+1))
  (trap '' CHLD; exec "$MACHO_RUN_LOADER" $RUN_OPT "$P") > "$P.out" 2>&1
  if ! diff "$TS/start-sigchld.expected" "$P.out" > "$P.diff"; then
    echo "FAIL start-sigchld: output differs from start-sigchld.expected:"; head "$P.diff"; fail=$((fail+1))
  fi
}
# The directory for Mach IPC goes when a signal ends the program (selftest/mach-session.c).
mach_session_check() {
  local P=$OUT/mach-session m=${MODES%% *} d
  [ "$m" = none ] && m=
  "$CLANG_REF" -O2 $m -c "$TS/mach-session.c" -o "$P.o" 2> "$P.cc.log" && "$LINK_STATIC" -o "$P" "$P.o" 2> "$P.ld.log"
  n=$((n+1))
  if [ ! -x "$P" ]; then echo "FAIL mach-session: does not build"; fail=$((fail+1)); return; fi
  d=$(TMPDIR=/tmp mktemp -d)
  (TMPDIR=$d "$MACHO_RUN_LOADER" $RUN_OPT --timeout 60 "$P" 15; echo $? > "$P.rc") 2> "$P.err"
  if [ "$(cat "$P.rc")" != 143 ] || [ -n "$(ls -A "$d")" ]; then
    echo "FAIL mach-session: exit $(cat "$P.rc"), left: $(ls -A "$d")"; fail=$((fail+1))
  fi
  rm -rf "$d"
}
# Programs for arm64e (tests/arm64e/run.sh, which builds its own programs for macOS; skipped without a macOS SDK). The
# run for arm64e needs the runtime with signed pointers, that for arm64 also passes without it, and says so.
arm64e_check() {
  local out rc require=0
  case $MACHO_RUN_ARCH in arm64) ;; arm64e) [ -z "$NATIVE_OPT" ] || return 0; require=1;; *) return 0;; esac
  out=$(env -u MACHO_RUN_PLATFORM -u MACHO_RUN_TARGET -u MACHO_RUN_VERSION_MIN MACHO_RUN_LOADER="$MACHO_RUN_LOADER" ARM64E_OUT="$OUT/arm64e" \
    ARM64E_REQUIRE_CHECKED=$require ARM64E_PREBUILT=${MACHO_RUN_PREBUILT:-0} MACHO_RUN_NATIVE=$([ -n "$NATIVE_OPT" ] && echo 1 || echo 0) "$B/tests/arm64e/run.sh" 2>&1); rc=$?
  case $out in *"arm64e: skipped"*) echo "limit arm64e: $(echo "$out" | head -1)"; return;; esac
  case $out in *"this CPU lacks the pointer authentication instructions"*)
    echo "limit arm64e: not run with --native, the CPU has no pointer authentication"; return;; esac
  echo "$out" | sed -n 's/^arm64e: \(checked signatures: not run.*\)/limit arm64e: \1/p'
  n=$((n+1))
  if [ $rc != 0 ]; then echo "$out" | grep -v '^arm64e: '; echo "FAIL arm64e: $(echo "$out" | tail -1)"; fail=$((fail+1)); fi
}
# AddressSanitizer of the GCC fork (tests/asan-gcc/run.sh; skipped without a GCC with libasan).
asan_gcc_check() {
  case $MACHO_RUN_ARCH in arm64|x86_64) ;; *) return;; esac
  [ "${MACHO_RUN_PREBUILT:-0}" != 1 ] || return
  local out rc
  out=$(env -u MACHO_RUN_PLATFORM -u MACHO_RUN_TARGET -u MACHO_RUN_VERSION_MIN MACHO_RUN_ARCH=$MACHO_RUN_ARCH MACHO_RUN_LOADER="$MACHO_RUN_LOADER" ASAN_GCC_OUT="$OUT/asan-gcc" \
    MACHO_RUN_NATIVE=$([ -n "$NATIVE_OPT" ] && echo 1 || echo 0) "$B/tests/asan-gcc/run.sh" 2>&1); rc=$?
  case $out in *skipped*) echo "limit asan-gcc: $(echo "$out" | head -1)"; return;; esac
  n=$((n+1))
  if [ $rc != 0 ]; then echo "$out" | grep -v '^asan-gcc '; echo "FAIL asan-gcc: $(echo "$out" | tail -1)"; fail=$((fail+1)); fi
}
# UndefinedBehaviorSanitizer reports (tests/ubsan/run.sh, like asan_check; skipped without LLVM's UBSan runtime).
ubsan_check() {
  case $MACHO_RUN_ARCH in arm64|x86_64) ;; *) return;; esac
  [ "${MACHO_RUN_PREBUILT:-0}" != 1 ] || return
  local out rc
  out=$(env -u MACHO_RUN_PLATFORM -u MACHO_RUN_TARGET -u MACHO_RUN_VERSION_MIN MACHO_RUN_ARCH=$MACHO_RUN_ARCH MACHO_RUN_LOADER="$MACHO_RUN_LOADER" UBSAN_OUT="$OUT/ubsan" \
    MACHO_RUN_NATIVE=$([ -n "$NATIVE_OPT" ] && echo 1 || echo 0) "$B/tests/ubsan/run.sh" 2>&1); rc=$?
  case $out in *skipped*) echo "limit ubsan: $(echo "$out" | head -1)"; return;; esac
  n=$((n+1))
  if [ $rc != 0 ]; then echo "$out" | grep -v '^ubsan '; echo "FAIL ubsan: $(echo "$out" | tail -1)"; fail=$((fail+1)); fi
}
# ThreadSanitizer reports (tests/tsan/run.sh, like asan_check). Natively each program runs several times, because a
# conflict with a mapping of Linux shows in some of the starts only. arm64 has run under Unicorn only.
tsan_check() {
  case $MACHO_RUN_ARCH$NATIVE_OPT in arm64|x86_64|x86_64--native) ;; *) return;; esac
  [ "${MACHO_RUN_PREBUILT:-0}" != 1 ] || return
  local out rc
  out=$(env -u MACHO_RUN_PLATFORM -u MACHO_RUN_TARGET -u MACHO_RUN_VERSION_MIN MACHO_RUN_ARCH=$MACHO_RUN_ARCH MACHO_RUN_LOADER="$MACHO_RUN_LOADER" TSAN_OUT="$OUT/tsan" \
    MACHO_RUN_NATIVE=$([ -n "$NATIVE_OPT" ] && echo 1 || echo 0) "$B/tests/tsan/run.sh" -n $([ -n "$NATIVE_OPT" ] && echo 5 || echo 1) 2>&1); rc=$?
  case $out in *skipped*) echo "limit tsan: $(echo "$out" | head -1)"; return;; esac
  n=$((n+1))
  if [ $rc != 0 ]; then echo "$out" | grep -v '^tsan '; echo "FAIL tsan: $(echo "$out" | tail -1)"; fail=$((fail+1)); fi
}
# The optional libraries that the runtime has: for each a program linked against the SDK's stub.
# optlib_check <name> <dylib of the runtime> <compiler arguments>...
optlib_check() {
  local name=$1 lib=$2 rc; shift 2
  [ -f "$RT/$lib" ] && [ "${MACHO_RUN_PREBUILT:-0}" != 1 ] || return 0
  local t=optlib-$name${OPTLIB_TAG:-}
  n=$((n+1)); rm -f "$OUT/$t"
  "$CLANG_REF" -O2 -fuse-ld="$LD" "$TS/optlib-$name.c" "$@" -o "$OUT/$t" > "$OUT/$t.ld.log" 2>&1
  if [ ! -x "$OUT/$t" ]; then echo "FAIL $t: does not build"; fail=$((fail+1)); return; fi
  (cd "$OUT" && exec "$MACHO_RUN_LOADER" $RUN_OPT --timeout 300 "$OUT/$t") > "$OUT/$t.out" 2> "$OUT/$t.err"; rc=$?
  [ $rc = 0 ] || { echo "FAIL $t: check $rc failed: $(tail -1 "$OUT/$t.err")"; fail=$((fail+1)); }
}
# optlib_lacks <stub> <symbol> <flag>: the flag when the .tbd of the SDK lacks the symbol.
optlib_lacks() {
  [ -f "$SDK/usr/lib/$1.tbd" ] && ! grep -qw -- "$2" "$SDK/usr/lib/$1.tbd" && echo "$3"
}
# HTTPS with the libcurl of OPTLIBS against local servers (tls-server.py) with a test CA. The iOS SDKs have no curl
# headers, those of the macOS SDK are used.
optlib_tls_check() {
  [ -f "$RT/libcurl.4.dylib" ] && [ "${MACHO_RUN_PREBUILT:-0}" != 1 ] || return 0
  if ! command -v openssl > /dev/null || ! command -v python3 > /dev/null; then
    echo "SKIP optlib-curl-tls: the host has no openssl or python3 for the test server"; return 0
  fi
  local t=optlib-curl-tls d="$OUT/tls" pid ports i inc=$SDK/usr/include/curl lib=-lcurl name want envs url got
  n=$((n+1)); rm -rf "$d"; mkdir -p "$d/include"
  [ -f "$inc/curl.h" ] || inc=$(ls -d "$B"/sdks/MacOSX*.sdk/usr/include/curl | tail -1)
  [ -e "$SDK/usr/lib/libcurl.4.tbd" ] || [ -e "$SDK/usr/lib/libcurl.4.dylib" ] || lib=$RT/libcurl.4.dylib
  ln -s "$inc" "$d/include/curl"
  "$CLANG_REF" -O2 -fuse-ld="$LD" -I"$d/include" "$TS/$t.c" "$lib" -o "$OUT/$t" > "$OUT/$t.ld.log" 2>&1
  [ -x "$OUT/$t" ] || { echo "FAIL $t: does not build"; fail=$((fail+1)); return; }
  "$TS/tls-certs.sh" "$d" > "$d/certs.log" 2>&1 ||
    { echo "FAIL $t: cannot make the certificates ($d/certs.log)"; fail=$((fail+1)); return; }
  python3 -I "$TS/tls-server.py" "$d/ports" "$d"/{good,wrong-host,expired,unknown}.{pem,key} \
    > "$d/server.log" 2>&1 & pid=$!
  for i in $(seq 100); do [ -f "$d/ports" ] && break; sleep 0.1; done
  read -r -a ports < "$d/ports"
  # name, expected CURLcode (60: certificate refused, 77: no CA certificates), environment, port, CURLOPT_CAINFO
  while read -r name want envs i url; do
    (cd "$d" && exec "$MACHO_RUN_LOADER" $RUN_OPT --timeout 300 --env "$envs" "$OUT/$t" "https://127.0.0.1:${ports[$i]}/" $url) > "$d/$name.out" 2> "$d/$name.err"; got=$?
    [[ $got =~ ^($want)$ ]] ||
      { echo "FAIL $t $name: CURLcode $got, expected $want: $(tail -1 "$d/$name.err")"; fail=$((fail+1)); }
  done <<EOF
good 0 CURL_CA_BUNDLE=$d/ca.pem 0
cert-file 0 SSL_CERT_FILE=$d/ca.pem 0
cert-dir 0 SSL_CERT_DIR=$d/certs 0
cainfo 0 IGNORED=1 0 $d/ca.pem
wrong-host 60 CURL_CA_BUNDLE=$d/ca.pem 1
expired 60 CURL_CA_BUNDLE=$d/ca.pem 2
unknown-ca 60 CURL_CA_BUNDLE=$d/ca.pem 3
host-store 60|77 IGNORED=1 0
no-bundle 77 CURL_CA_BUNDLE=$d/no-such-file 0
EOF
  kill "$pid"; wait "$pid" 2> /dev/null
}
optlibs_check() {
  optlib_check iconv libiconv.2.dylib -liconv
  local f flags=()
  for f in panel menu form; do
    [ -f "$RT/lib$f.5.4.dylib" ] && flags+=(-DHAVE_$(echo $f | tr a-z A-Z) -l$f)
  done
  optlib_check ncurses libncurses.5.4.dylib "${flags[@]}" -lncurses
  # A deployment target of macOS 15 binds the $NCURSES60 names.
  [ "$MACHO_RUN_PLATFORM" = macos ] && [ $MACHO_RUN_ARCH != i386 ] && [ -f "$SDK/usr/include/curses.h" ] &&
    OPTLIB_TAG=-ncurses60 optlib_check ncurses libncurses.5.4.dylib "${flags[@]}" -lncurses -mmacosx-version-min=15.0
  optlib_check edit libedit.3.dylib -ledit
  optlib_check bz2 libbz2.1.0.dylib -lbz2
  optlib_check lzma liblzma.5.dylib -llzma $(optlib_lacks liblzma _lzma_stream_encoder_mt -DNO_MT)
  optlib_check expat libexpat.1.dylib -lexpat
  [ -f "$SDK/usr/include/ffi/ffi.h" ] && optlib_check ffi libffi.dylib -lffi $(optlib_lacks libffi _ffi_closure_alloc -DOLD_STUB)
  optlib_check sqlite3 libsqlite3.dylib -lsqlite3
  optlib_check xml2 libxml2.2.dylib -I"$SDK/usr/include/libxml2" -lxml2
  [ -f "$SDK/usr/include/curl/curl.h" ] && optlib_check curl libcurl.4.dylib -lcurl
  optlib_tls_check
}
# Security with LibreSSL (optlibs/security.sh). A runtime that was built with the library has it, unless the build left
# it out. It exports Sec and kSec symbols only.
security_optlib_check() {
  local bad
  [ "${MACHO_RUN_PREBUILT:-0}" != 1 ] && grep -qs '^OPTLIBS=.*security' "$RT.config" || return 0
  ! grep -qs '^security' "$RT.skipped" || return 0
  n=$((n+1))
  if [ ! -f "$RT/security-runtime" ]; then
    echo "FAIL security-library: built with the library security, but security-runtime is missing"; fail=$((fail+1))
  elif ! "$CLANG_DIR/llvm-nm" --defined-only "$RT/Security" | grep -qw _X509_verify_cert; then
    echo "FAIL security-library: Security has no LibreSSL inside"; fail=$((fail+1))
  else
    bad=$("$CLANG_DIR/llvm-nm" -gU "$RT/Security" | awk '$NF !~ /^_k?Sec/ { print $NF }' | head -5)
    [ -z "$bad" ] || { echo "FAIL security-library: Security exports" $bad; fail=$((fail+1)); }
  fi
}
# The verification of certificates by Security with LibreSSL, with chains that security-chains.py makes: the verdicts
# (a mark "# macOS:" in the expected file says what macOS does there), what must never be trusted, the other calls
# on a trust, and a Go program
# that asks Security about the certificates of local servers.
security_verify_check() {
  local d="$OUT/security-chains" step=1 pid i ports urls=
  [ -f "$RT/security-runtime" ] && [ "${MACHO_RUN_PREBUILT:-0}" != 1 ] || return 0
  if ! command -v openssl > /dev/null || ! command -v python3 > /dev/null; then
    echo "SKIP security-trust, security-closed, security-calls, security-go: the host has no openssl or python3 to make" \
      "the certificates"; return 0
  fi
  rm -rf "$d"; mkdir "$d"
  n=$((n+1)); python3 -I "$TS/security-chains.py" "$d" > "$OUT/security-chains.log" 2>&1 ||
    { echo "FAIL security-chains: $(tail -1 "$OUT/security-chains.log")"; fail=$((fail+1)); return; }
  sed 's/ *# macOS: .*//' "$TS/security-trust.expected" > "$OUT/security-trust.expected"
  # Without --native, changing every byte of two certificates takes too long.
  [ -n "$NATIVE_OPT" ] || step=50
  RUN_ARGS="$d" objc_cf_check security-trust "$TS/security-trust.c" "$OUT/security-trust.expected" \
    -framework Security -framework CoreFoundation
  RUN_ARGS="$d $step wrong-types" objc_cf_check security-closed "$TS/security-closed.c" \
    "$TS/security-closed.expected" -framework Security -framework CoreFoundation
  RUN_ARGS="$d root.pem wrong-types" objc_cf_check security-calls "$TS/security-calls.c" \
    "$TS/security-calls.expected" -framework Security -framework CoreFoundation
  if ! command -v go > /dev/null || { [ $MACHO_RUN_ARCH != x86_64 ] && [ $MACHO_RUN_ARCH != arm64 ]; }; then
    echo "SKIP security-go: the host has no go, or Go does not build for $MACHO_RUN_ARCH"; return 0
  fi
  n=$((n+1)); rm -f "$OUT/security-go"
  (cd "$OUT" && GOOS=darwin GOARCH=${MACHO_RUN_ARCH/x86_64/amd64} CGO_ENABLED=0 GOTOOLCHAIN=local GOFLAGS= GO111MODULE=off \
    go build -o "$OUT/security-go" "$TS/security-go.go") > "$OUT/security-go.ld.log" 2>&1
  [ -x "$OUT/security-go" ] || { echo "FAIL security-go: does not build"; fail=$((fail+1)); return; }
  python3 -I "$TS/tls-server.py" "$d/ports" "$d/server-good.pem" "$d/leaf.key" "$d/server-wrong-host.pem" \
    "$d/leaf.key" "$d/server-expired.pem" "$d/leaf.key" "$d/server-unknown.pem" "$d/leaf.key" > "$d/server.log" 2>&1 & pid=$!
  for i in $(seq 100); do [ -f "$d/ports" ] && break; sleep 0.1; done
  for i in $(cat "$d/ports"); do urls="$urls https://127.0.0.1:$i/"; done
  # Since Go 1.27, SSL_CERT_FILE makes Go verify by itself, except with this setting.
  (cd "$OUT" && exec "$MACHO_RUN_LOADER" $RUN_OPT --timeout 120 --env SSL_CERT_FILE="$d/root.pem" \
    --env GODEBUG=x509sslcertoverrideplatform=0 "$OUT/security-go" $urls) > "$OUT/security-go.out" 2> "$OUT/security-go.err"
  printf '%s\n' '200 hello tls' 'another host' expired 'unknown authority' | diff - "$OUT/security-go.out" > "$OUT/security-go.diff" ||
    { echo "FAIL security-go: $(tail -1 "$OUT/security-go.err")"; cat "$OUT/security-go.diff"; fail=$((fail+1)); }
  kill "$pid"; wait "$pid" 2> /dev/null
}
# getaddrinfo on a host with only the loopback interface (selftest/net-offline.c), in a network namespace of its own.
net_offline_check() {
  local d="$OUT/net-offline"
  if ! unshare -rn sh -c 'ip link set lo up' > /dev/null 2>&1; then
    echo "SKIP net-offline: unshare -rn or ip does not work here"; return 0
  fi
  n=$((n+1))
  [ "${MACHO_RUN_PREBUILT:-0}" = 1 ] || { rm -f "$d"; "$CLANG_REF" -O1 -fuse-ld="$LD" "$TS/net-offline.c" -o "$d" > "$d.ld.log" 2>&1; }
  if [ ! -x "$d" ]; then echo "FAIL net-offline: does not build"; fail=$((fail+1)); return; fi
  unshare -rn sh -c 'ip link set lo up && exec "$@"' sh "$MACHO_RUN_LOADER" $RUN_OPT "$d" > "$d.out" 2> "$d.err" &&
    diff -q "$TS/net-offline.expected" "$d.out" > /dev/null ||
    { echo "FAIL net-offline: $(tail -1 "$d.err")"; diff "$TS/net-offline.expected" "$d.out" | head; fail=$((fail+1)); }
}
# The functions that fork calls while it holds the locks of the C library must not call one that the program can replace
# (memset, for example): the replacement could allocate and wait for a lock forever.
fork_symbols_check() {
  local lib bad
  [ "${MACHO_RUN_PREBUILT:-0}" = 1 ] && return
  for lib in libc.a libc-interposable.a; do
    n=$((n+1))
    if [ "$("$CLANG_DIR/llvm-nm" -A --defined-only "$RT/$lib" 2> /dev/null | grep -cE ' _mrun_heap_(after_)?fork$')" != 2 ]; then
      echo "FAIL fork-symbols: $lib lacks mrun_heap_fork or mrun_heap_after_fork"; fail=$((fail+1)); continue
    fi
    bad=$("$CLANG_DIR/llvm-nm" -A -u "$RT/$lib" 2> /dev/null | grep -E 'mrun_heap_(after_)?fork\.o:' | awk '$NF !~ /^_(heap_caches|heap_owned|heap_closed|mrun_direct_barrier)$/ {print $NF}')
    [ -z "$bad" ] || { echo "FAIL fork-symbols: mrun_heap_fork or mrun_heap_after_fork in $lib calls" $bad; fail=$((fail+1)); }
  done
}
# A small stack limit of Linux leaves less room for the arguments of execve (selftest/exec.split.c).
exec_stack_check() {
  local exe=$OUT/exec-e2big${MODES%% *} rc mode
  [ -x "$exe" ] && [ $PAGE != 0 ] || return 0
  for mode in total relative; do
    n=$((n+1))
    ( ulimit -s 512 && exec "$MACHO_RUN_LOADER" $RUN_OPT --env MODE=$mode "$exe" ) > "$OUT/exec-stack.out" 2>&1; rc=$?
    [ $rc = 0 ] || { echo "FAIL exec-e2big $mode: exit $rc: $(tail -1 "$OUT/exec-stack.out")"; fail=$((fail+1)); }
  done
}
# The loader uses fewer memfds with a low limit for its descriptors, and shares them when none is left
# (selftest/mem-backings.c).
backings_check() {
  local exe=$OUT/mem-backings${MODES%% *} h want rc
  [ "$(uname -s)" = Linux ] && [ -x "$exe" ] || return 0
  for h in 128 1024; do
    [ "$(ulimit -Hn)" = unlimited ] || [ "$(ulimit -Hn)" -ge $h ] || continue
    want=0; [ -n "$NATIVE_OPT" ] && want=1; [ "$want$REAL" = 11 ] && want=$((h / 64))
    n=$((n+1))
    ( ulimit -Sn $h && ulimit -Hn $h && exec "$MACHO_RUN_LOADER" $RUN_OPT --timeout 60 --env EXPECT=$want --env NO_DESCRIPTORS=1 "$exe" ) \
      > "$OUT/mem-backings-$h.out" 2>&1; rc=$?
    [ $rc = 0 ] || { echo "FAIL mem-backings with $h descriptors: exit $rc: $(tail -1 "$OUT/mem-backings-$h.out")"; fail=$((fail+1)); }
  done
}
# A program with 30 dylibs and a low hard limit for descriptors: the loader passes one per mapped segment to the helper,
# which must not get more in a message than it may have open.
descriptor_limit_check() {
  local D=$OUT/descriptor-limit i rc h libs=()
  [ -n "$NATIVE_OPT" ] || return 0
  if [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
    rm -rf "$D"; mkdir -p "$D"
    echo 'const char text[40000] = {1}; int data[10000] = {NUMBER}; int NAME(void) { return data[0] + text[0] - 1; }' > "$D/lib.c"
    { for i in {1..30}; do echo "int f$i(void);"; done; echo 'int main(void) { return 0'
      for i in {1..30}; do echo "+ f$i()"; done; echo '!= 465; }'; } > "$D/main.c"
    for i in {1..30}; do
      "$CLANG_REF" -O1 -fuse-ld="$LD" -fvisibility=hidden -DNUMBER=$i "-DNAME=__attribute__((visibility(\"default\"))) f$i" -dynamiclib \
        -install_name "@loader_path/$i.dylib" "$D/lib.c" -o "$D/$i.dylib" >> "$D.ld.log" 2>&1
      libs+=("$D/$i.dylib")
    done
    "$CLANG_REF" -O1 -fuse-ld="$LD" "$D/main.c" "${libs[@]}" -o "$D/main" >> "$D.ld.log" 2>&1
  fi
  for h in 64 100; do
    n=$((n+1))
    ( ulimit -Sn $h && ulimit -Hn $h && exec "$MACHO_RUN_LOADER" $RUN_OPT --timeout 60 "$D/main" ) > "$D/out" 2>&1; rc=$?
    [ $rc = 0 ] || { echo "FAIL descriptor-limit $h: exit $rc: $(tail -1 "$D/out")"; fail=$((fail+1)); }
  done
}
# The rows of the table: one for each test and mode, in the order of the table. The number of a row names its directory
# and result files.
ROW_ID=(); ROW_MODE=(); ROW_NAME=(); ROW_WANT=(); ROW_OPTS=(); JOB_LABEL=()
PARALLEL_ROWS=(); TIMED_ROWS=(); ALONE_ROWS=()
seen=' '; row=0
while read -r id name want; do
  [ -n "$id" ] || continue
  case $seen in *" $id "*) echo "selftest: the table has $id twice" >&2; exit 2;; esac
  seen="$seen$id "
  [ -n "$MACHO_RUN_ONLY" ] && ! [[ $id =~ $MACHO_RUN_ONLY ]] && continue
  opts=
  if [[ $want == *" -- "* ]]; then opts=${want#* -- }; want=${want%% -- *}; fi
  group=PARALLEL_ROWS
  case " ${TIMED_TESTS[*]} " in *" $id "*) group=TIMED_ROWS;; esac
  case " ${ALONE_TESTS[*]} " in *" $id "*) group=ALONE_ROWS;; esac
  for mode in $MODES; do
    row=$((row+1))
    ROW_ID[$row]=$id; ROW_MODE[$row]=$mode; ROW_NAME[$row]=$name; ROW_WANT[$row]=$want; ROW_OPTS[$row]=$opts
    JOB_LABEL[$row]="$id $mode"
    eval "$group[\${#$group[@]}]=\$row"
  done
done <<< "$TABLE"
# A misspelled id in a list would leave its test in the first group. The ids of all architectures are those of the lines
# of this script that look like the table.
known=" $(sed -nE "s/^([a-z0-9][a-z0-9_+.-]*) [a-z0-9_.-]+ [0-9]+([ ~\"'].*)?\$/\1/p" "$0" | tr '\n' ' ') "
for id in "${ALONE_TESTS[@]}" "${TIMED_TESTS[@]}"; do
  case $known in *" $id "*) ;; *) echo "selftest: $id in a group list is not in the table" >&2; exit 2;; esac
done
table_job() { # row
  check "${ROW_ID[$1]}" "${ROW_MODE[$1]}" "${ROW_NAME[$1]}" "${ROW_WANT[$1]}" "${ROW_OPTS[$1]}" "$1"
}
# The CPUs that this script may use; OpenMP variables would change what nproc says.
HOST_CPUS=$(env -u OMP_NUM_THREADS -u OMP_THREAD_LIMIT nproc 2> /dev/null || getconf _NPROCESSORS_ONLN 2> /dev/null || echo 1)
# The jobs of a group: <default>, at least 1 and at most MACHO_RUN_JOBS. With MACHO_RUN_REPEAT the rows run one at a
# time, and stress starts the runs that work at the same time.
jobs_of() { # default
  local j=$1
  [ $j -ge 1 ] || j=1
  [ -z "${MACHO_RUN_JOBS:-}" ] || [ $j -le "$MACHO_RUN_JOBS" ] || j=$MACHO_RUN_JOBS
  [ "${MACHO_RUN_REPEAT:-1}" -le 1 ] || j=1
  echo $j
}
# Of this run: reports, results and the directories of the programs. Those of failed runs stay.
JOBDIR=$(mktemp -d "$OUT/run.XXXXXX") || exit 1
trap 'interrupted 130' INT; trap 'interrupted 143' TERM
table_done=1
for group in parallel timed alone; do
  case $group in
    parallel) rows=("${PARALLEL_ROWS[@]}"); max=$(jobs_of $((HOST_CPUS / 2 > 16 ? 16 : HOST_CPUS / 2))) ;;
    timed)    rows=("${TIMED_ROWS[@]}");    max=$(jobs_of $((HOST_CPUS / 4 > 4 ? 4 : HOST_CPUS / 4))) ;;
    alone)    rows=("${ALONE_ROWS[@]}");    max=1 ;;
  esac
  [ ${#rows[@]} != 0 ] || continue
  run_jobs $max table_job "${rows[@]}" || { table_done=0; break; }
done
if [ $INTERRUPTED != 0 ]; then
  rm -rf "${JOBDIR:?}"
  echo "selftest: interrupted"
  exit $INTERRUPTED
fi
trap - INT TERM
# What is left are the directories of failed runs.
rmdir "${JOBDIR:?}"/stress[0-9]* "${JOBDIR:?}" 2> /dev/null
if [ $table_done = 0 ]; then
  echo "selftest: stopped after $n checks, $fail failed"
  exit 1
fi
if [ -z "$MACHO_RUN_ONLY" ] || [[ fork-symbols =~ $MACHO_RUN_ONLY ]]; then fork_symbols_check; fi
if [ -z "$MACHO_RUN_ONLY" ] || [[ exec-e2big =~ $MACHO_RUN_ONLY ]]; then exec_stack_check; fi
if [ -z "$MACHO_RUN_ONLY" ] || [[ mem-backings =~ $MACHO_RUN_ONLY ]]; then backings_check; fi
if [ -z "$MACHO_RUN_ONLY" ] || [[ descriptor-limit =~ $MACHO_RUN_ONLY ]]; then descriptor_limit_check; fi
if [ -z "$MACHO_RUN_ONLY" ] || [[ thr-parallel =~ $MACHO_RUN_ONLY ]]; then parallel_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ atomic-library-dyn =~ $MACHO_RUN_ONLY ]]; then atomic_library_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ libstdcxx =~ $MACHO_RUN_ONLY ]]; then libstdcxx_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ thr-cxx =~ $MACHO_RUN_ONLY ]]; then cxx_threads_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ dlfcn =~ $MACHO_RUN_ONLY ]]; then dlfcn_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ preflight =~ $MACHO_RUN_ONLY ]]; then preflight_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ getsect-framework =~ $MACHO_RUN_ONLY ]]; then getsect_framework_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ asan =~ $MACHO_RUN_ONLY ]]; then asan_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ vm-region-dyn =~ $MACHO_RUN_ONLY ]]; then vm_dyn_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ thr-fixed-slots =~ $MACHO_RUN_ONLY ]]; then thr_fixed_slots_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ thr-clone-fail =~ $MACHO_RUN_ONLY ]]; then thr_clone_fail_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ unixthread-start =~ $MACHO_RUN_ONLY ]]; then unixthread_start_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ version-min-macos =~ $MACHO_RUN_ONLY ]]; then version_min_macos_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ script =~ $MACHO_RUN_ONLY ]]; then script_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ start-sigchld =~ $MACHO_RUN_ONLY ]]; then start_sigchld_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ ubsan =~ $MACHO_RUN_ONLY ]]; then ubsan_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ tsan =~ $MACHO_RUN_ONLY ]]; then tsan_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ asan-gcc =~ $MACHO_RUN_ONLY ]]; then asan_gcc_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ arm64e =~ $MACHO_RUN_ONLY ]]; then arm64e_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ backtrace =~ $MACHO_RUN_ONLY ]]; then backtrace_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ fp-start =~ $MACHO_RUN_ONLY ]]; then fp_start_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ dispatch-start =~ $MACHO_RUN_ONLY ]]; then dispatch_start_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ personality =~ $MACHO_RUN_ONLY ]]; then personality_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ patch =~ $MACHO_RUN_ONLY ]]; then patch_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ os-version =~ $MACHO_RUN_ONLY ]]; then os_version_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ system-version =~ $MACHO_RUN_ONLY ]]; then system_version_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ framework-standins =~ $MACHO_RUN_ONLY ]]; then framework_standin_check; fi
if [ -n "$MACHO_RUN_ONLY" ] && [[ optlibs =~ $MACHO_RUN_ONLY ]]; then optlibs_check; fi
[ -n "$MACHO_RUN_ONLY" ] && { # isatty, TIOCGWINSZ and tcgetattr: no terminal for a pipe, and, when script (util-linux) exists, a terminal of the
# size that stty sets in a pseudo-terminal.
tm=${MODES%% *}; [ "$tm" = none ] && tm=
"$CLANG_REF" -O2 $tm -c "$TS/terminal.c" -o "$OUT/terminal.o" 2> "$OUT/terminal.cc.log" \
  && "$LINK_STATIC" -o "$OUT/terminal" "$OUT/terminal.o" 2> "$OUT/terminal.ld.log"
n=$((n+1))
if [ ! -x "$OUT/terminal" ]; then echo "FAIL terminal: does not build"; fail=$((fail+1))
else
  echo | "$MACHO_RUN_LOADER" $RUN_OPT "$OUT/terminal" none 2>&1 | cat > "$OUT/terminal.out"; rc=${PIPESTATUS[1]}
  [ $rc = 0 ] || { echo "FAIL terminal: none: check $rc failed"; fail=$((fail+1)); }
  if command -v script > /dev/null && script -q -E never -c true /dev/null > /dev/null 2>&1; then
    n=$((n+1))
    script -q -e -E never -c "stty rows 31 cols 97; $MACHO_RUN_LOADER $RUN_OPT $OUT/terminal tty 31 97" /dev/null > "$OUT/terminal.tty.out" 2>&1
    rc=$?
    [ $rc = 0 ] || { echo "FAIL terminal: tty: check $rc failed (see $OUT/terminal.tty.out)"; fail=$((fail+1)); }
  fi
fi
stdio_tty_check
[[ tty-settings =~ $MACHO_RUN_ONLY ]] && tty_check
[[ mach-session =~ $MACHO_RUN_ONLY ]] && mach_session_check
[ -z "$NATIVE_OPT" ] && [ "$EMULATOR" = --unicorn ] && [[ gdbstub =~ $MACHO_RUN_ONLY ]] && gdbstub_check
[ -z "$NATIVE_OPT" ] && [ "$EMULATOR" = --unicorn ] && [[ gdb-session =~ $MACHO_RUN_ONLY ]] && gdbsession_check
echo "selftest: $n checks, $fail failed"; [ $fail = 0 ]; exit; }
# Raw exit: atexit handlers do not run when main returns with crt1-raw.o.
"$LINK_STATIC" --raw-exit -o "$OUT/print-raw" "$OUT/print${MODES%% *}.o" 2>/dev/null
"$MACHO_RUN_LOADER" $RUN_OPT "$OUT/print-raw" arg1 | grep -q '^atexit$' && { echo "FAIL raw exit ran atexit handlers"; fail=$((fail+1)); }
# A signed executable (LC_CODE_SIGNATURE) runs. CODESIGN is the codesign of OSXCross tools (or of macOS), by default
# that of PATH, else that of codesign/ next to macho-run (build it with make there). It is not part of the SDK, so
# the check is skipped without it.
CODESIGN=${CODESIGN:-$(command -v codesign codesign.exe "$B/../codesign/codesign" "$B/../codesign/codesign.exe" \
  2>/dev/null | head -1)}
if [ "${MACHO_RUN_PREBUILT:-0}" != 1 ] && [ -n "$CODESIGN" ]; then
  n=$((n+1))
  cp "$OUT/exit3${MODES%% *}" "$OUT/signed" \
    && "$CODESIGN" -s - -f "$OUT/signed" > "$OUT/signed.log" 2>&1
  if ! "$CLANG_DIR/llvm-objdump" --macho --private-headers "$OUT/signed" 2>/dev/null | grep -q LC_CODE_SIGNATURE; then
    echo "FAIL signed: codesign did not sign (see $OUT/signed.log)"; fail=$((fail+1))
  else
    "$MACHO_RUN_LOADER" $RUN_OPT "$OUT/signed" > /dev/null 2> "$OUT/signed.err"; rc=$?
    [ $rc = 3 ] || { echo "FAIL signed: exit $rc, expected 3: $(tail -1 "$OUT/signed.err")"; fail=$((fail+1)); }
  fi
fi
# The system call stubs are part of the C library: pthread_cond_wait releases the mutex and then calls mrun_tblock,
# and a switch in between (inside the stub) loses a wakeup. The scheduler only keeps __mrunlibc free of switches.
if [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
  n=$((n+1))
  outside=$("$CLANG_DIR/llvm-nm" -m "$OUT/thr-cond${MODES%% *}" 2>&1 | grep -E ' _mrun_(fwait|fwake|tyield)$' | grep -v '(__TEXT,__mrunlibc)')
  [ -n "$outside" ] && { echo "FAIL system call stubs outside __mrunlibc: $(echo $outside)"; fail=$((fail+1)); }
fi
n=$((n+1))
# --timeout ends a run that waits in a host call: hang-read reads stdin, a pipe whose writer stays open for 20
# seconds.
hm=${MODES%% *}; [ "$hm" = none ] && hm=
"$CLANG_REF" -O2 $hm -c "$TS/hang-read.c" -o "$OUT/hang-read.o" 2> "$OUT/hang-read.cc.log" \
  && "$LINK_STATIC" -o "$OUT/hang-read" "$OUT/hang-read.o" 2> "$OUT/hang-read.ld.log"
n=$((n+1))
if [ ! -x "$OUT/hang-read" ]; then echo "FAIL hang-read: does not build"; fail=$((fail+1)); else
  rm -f "$OUT/hang.fifo"; mkfifo "$OUT/hang.fifo"
  sleep 20 > "$OUT/hang.fifo" & slp=$!
  t0=$SECONDS
  "$MACHO_RUN_LOADER" $RUN_OPT --timeout 1 "$OUT/hang-read" < "$OUT/hang.fifo" > /dev/null 2> "$OUT/hang-read.err"; rc=$?
  t1=$((SECONDS - t0))
  kill $slp 2>/dev/null; wait $slp 2>/dev/null
  if [ $rc != 117 ] || [ $t1 -ge 10 ]; then
    echo "FAIL hang-read: exit $rc after ${t1}s, expected 117 after about 1s: $(tail -1 "$OUT/hang-read.err")"; fail=$((fail+1))
  fi
fi
if [ $KIND != armv6 ] && [ $KIND != arm64 ] && [ $KIND != arm64_32 ] && [ $KIND != x86_64 ] && [ $KIND != i386 ]; then
# Thumb entry point, without the runtime.
raw_link() { "$LD" -arch $MACHO_RUN_ARCH -static -e start $MACHO_RUN_LD_MIN $MACHO_RUN_VER -o "$@" 2>&1 | grep -v "directory not found"; }
"$CLANG_REF" -c "$TS/thumbentry.S" -o "$OUT/thumbentry.o" && raw_link "$OUT/thumbentry" "$OUT/thumbentry.o"
"$MACHO_RUN_LOADER" $RUN_OPT "$OUT/thumbentry"; rc=$?; n=$((n+1))
[ $rc = 42 ] || { echo "FAIL thumbentry: exit $rc, expected 42"; fail=$((fail+1)); }
# A PIE image and a dyld linked image are refused.
"$CLANG_REF" -c "$TS/thumbentry.S" -o "$OUT/pie.o"
raw_link "$OUT/pie" -pie "$OUT/pie.o" >/dev/null 2>&1
if [ -x "$OUT/pie" ]; then "$MACHO_RUN_LOADER" $RUN_OPT "$OUT/pie" 2>/dev/null; rc=$?; n=$((n+1))
  [ $rc = 118 ] || { echo "FAIL pie: exit $rc, expected 118"; fail=$((fail+1)); }; fi
fi
if [ $MACHO_RUN_ARCH = arm64_32 ] || [ $MACHO_RUN_ARCH = x86_64 ] || [ $MACHO_RUN_ARCH = i386 ]; then
# A dyld-linked image (stubs, lazy and non-lazy pointers, bound by the loader to the C library image) and a
# thread-local variable in one.
TLS=a32-tls; [ $MACHO_RUN_ARCH = x86_64 ] || [ $MACHO_RUN_ARCH = i386 ] && TLS=x86-tls
for name in print $TLS; do
  "$CLANG_REF" -O2 -c "$TS/$name.c" -o "$OUT/dyn-$name.o" 2> "$OUT/dyn-$name.cc.log" \
    && SDKROOT=$SDK "$LD" -arch $MACHO_RUN_ARCH $MACHO_RUN_LD_MIN $MACHO_RUN_VERSION_MIN $MACHO_RUN_LD_SDK -syslibroot "$SDK" -lSystem "$OUT/dyn-$name.o" \
       -o "$OUT/dyn-$name" > "$OUT/dyn-$name.ld.log" 2>&1
  n=$((n+1))
  if [ ! -x "$OUT/dyn-$name" ]; then echo "FAIL dyn-$name: does not build"; fail=$((fail+1)); continue; fi
  "$MACHO_RUN_LOADER" $RUN_OPT "$OUT/dyn-$name" arg1 > "$OUT/dyn-$name.out" 2> "$OUT/dyn-$name.err"; rc=$?
  [ $rc = 0 ] || { echo "FAIL dyn-$name: exit $rc: $(tail -1 "$OUT/dyn-$name.err")"; fail=$((fail+1)); continue; }
  if [ $name = print ] && ! diff -q "$OUT/print.host.out" "$OUT/dyn-$name.out" > /dev/null; then
    echo "FAIL dyn-$name: output differs"; fail=$((fail+1))
  fi
done
fi
if [ $KIND = arm64 ] || [ $KIND = x86_64 ]; then
# backtrace_symbols names the image and symbol through dladdr, which only a dyld-linked program has. The output is
# compared with what macOS 26 printed (selftest/backtrace-symbols.expected).
name=backtrace-symbols
"$CLANG_REF" -O2 -c "$TS/$name.c" -o "$OUT/dyn-$name.o" 2> "$OUT/dyn-$name.cc.log" \
  && SDKROOT=$SDK "$LD" -arch $MACHO_RUN_ARCH $MACHO_RUN_LD_MIN $MACHO_RUN_VERSION_MIN $MACHO_RUN_LD_SDK -syslibroot "$SDK" -lSystem "$OUT/dyn-$name.o" \
     -o "$OUT/dyn-$name" > "$OUT/dyn-$name.ld.log" 2>&1
n=$((n+1))
if [ ! -x "$OUT/dyn-$name" ]; then echo "FAIL dyn-$name: does not build"; fail=$((fail+1))
elif ! "$MACHO_RUN_LOADER" $RUN_OPT "$OUT/dyn-$name" > "$OUT/dyn-$name.out" 2> "$OUT/dyn-$name.err"; then
  echo "FAIL dyn-$name: exit $?: $(tail -1 "$OUT/dyn-$name.err")"; fail=$((fail+1))
elif ! diff -q "$TS/$name.expected" "$OUT/dyn-$name.out" > /dev/null; then
  echo "FAIL dyn-$name: output differs from $name.expected:"; diff "$TS/$name.expected" "$OUT/dyn-$name.out" | head; fail=$((fail+1))
fi
fi
if [ $KIND = arm64 ] || [ $KIND = x86_64 ]; then
# libutil (openpty and forkpty) is a stand-in in the runtime directory: a program that links it must load.
"$CLANG_REF" -O2 -c "$TS/dyn-util.c" -o "$OUT/dyn-util.o" 2> "$OUT/dyn-util.cc.log" \
  && SDKROOT=$SDK "$LD" -arch $MACHO_RUN_ARCH $MACHO_RUN_LD_MIN $MACHO_RUN_VERSION_MIN $MACHO_RUN_LD_SDK -syslibroot "$SDK" -lSystem -lutil "$OUT/dyn-util.o" \
     -o "$OUT/dyn-util" > "$OUT/dyn-util.ld.log" 2>&1
n=$((n+1))
if [ ! -x "$OUT/dyn-util" ]; then echo "FAIL dyn-util: does not build"; fail=$((fail+1))
elif ! "$MACHO_RUN_LOADER" $RUN_OPT "$OUT/dyn-util" > "$OUT/dyn-util.out" 2> "$OUT/dyn-util.err"; then
  echo "FAIL dyn-util: exit $?: $(tail -1 "$OUT/dyn-util.err")"; fail=$((fail+1))
fi
fi
if [ $MACHO_RUN_ARCH = arm64_32 ]; then
# An image with chained fixups of the 32-bit pointer format (DYLD_CHAINED_PTR_32), several
# chain starts in a page, binds in data and thread-local variables. ld64 writes these for watchOS 9 and
# later with -fixup_chains.
"$CLANG_REF" -O2 -c "$TS/chained32.c" -o "$OUT/chained32.o" 2> "$OUT/chained32.cc.log" \
  && SDKROOT=$SDK "$LD" -arch $MACHO_RUN_ARCH -platform_version watchos 9.0 ${SDK_VERSION:-9.0} -syslibroot "$SDK" \
     -fixup_chains -lSystem "$OUT/chained32.o" -o "$OUT/chained32" > "$OUT/chained32.ld.log" 2>&1
"$MACHO_RUN_LOADER" $RUN_OPT "$OUT/chained32" > "$OUT/chained32.out" 2> "$OUT/chained32.err"; rc=$?; n=$((n+1))
[ $rc = 0 ] && grep -q '^chained32: done$' "$OUT/chained32.out" \
  || { echo "FAIL chained32: exit $rc: $(head -3 "$OUT/chained32.out" "$OUT/chained32.err" | tr '\n' ' ')"; fail=$((fail+1)); }
fi
if [ $MACHO_RUN_ARCH = x86_64 ] && fat_ready fatarch armv7 arm64 x86_64:ios-sim; then
# A universal binary (armv7, arm64, x86_64; the exit code names the slice that ran): without options the
# emulator takes the 32-bit ARM slice, --native the slice of the host, --arch the named one.
[ "${MACHO_RUN_PREBUILT:-0}" = 1 ] && LIPO=true
for a in armv7 arm64 x86_64; do
  env -u MACHO_RUN_TARGET -u MACHO_RUN_PLATFORM -u MACHO_RUN_VERSION_MIN MACHO_RUN_ARCH=$a "$CLANG_REF" -O2 -c "$TS/fatarch.c" \
    -o "$OUT/fatarch-$a.o" 2> "$OUT/fatarch.cc.log" \
    && env -u MACHO_RUN_TARGET -u MACHO_RUN_PLATFORM -u MACHO_RUN_VERSION_MIN MACHO_RUN_ARCH=$a "$LINK_STATIC" -o "$OUT/fatarch-$a" \
    "$OUT/fatarch-$a.o" 2> "$OUT/fatarch.ld.log"
done
"$LIPO" -create "$OUT/fatarch-armv7" "$OUT/fatarch-arm64" "$OUT/fatarch-x86_64" -output "$OUT/fatarch" 2> "$OUT/fatarch.lipo.log"
if [ -n "$NATIVE_OPT" ]; then FAT='-:64 x86_64:64 armv7s:118'
else FAT='-:9 armv7:9 arm64:8 x86_64:64 armv7s:118'; fi
for t in $FAT; do
  a=${t%:*}; want=${t#*:}; opts=; [ $a != - ] && opts="--arch $a"
  "$MACHO_RUN_LOADER" $RUN_OPT $opts "$OUT/fatarch" > /dev/null 2> "$OUT/fatarch.err"; rc=$?; n=$((n+1))
  [ $rc = $want ] || { echo "FAIL fatarch ${opts:-(no --arch)}: exit $rc, expected $want: $(tail -1 "$OUT/fatarch.err")"; fail=$((fail+1)); }
done
fi
if [ $MACHO_RUN_ARCH = arm64_32 ] && fat_ready fatwatch armv7k arm64_32; then
# A universal watchOS binary (armv7k, arm64_32): without options the emulator takes the 32-bit ARM slice, --native
# the arm64_32 one (an aarch64 host), --arch the named one.
[ "${MACHO_RUN_PREBUILT:-0}" = 1 ] && LIPO=true
for a in armv7k arm64_32; do
  env -u MACHO_RUN_TARGET -u MACHO_RUN_PLATFORM -u MACHO_RUN_VERSION_MIN MACHO_RUN_ARCH=$a "$CLANG_REF" -O2 -c "$TS/fatarch.c" \
    -o "$OUT/fatwatch-$a.o" 2> "$OUT/fatwatch.cc.log" \
    && env -u MACHO_RUN_TARGET -u MACHO_RUN_PLATFORM -u MACHO_RUN_VERSION_MIN MACHO_RUN_ARCH=$a "$LINK_STATIC" -o "$OUT/fatwatch-$a" \
    "$OUT/fatwatch-$a.o" 2> "$OUT/fatwatch.ld.log"
done
"$LIPO" -create "$OUT/fatwatch-armv7k" "$OUT/fatwatch-arm64_32" -output "$OUT/fatwatch" 2> "$OUT/fatwatch.lipo.log"
if [ -n "$NATIVE_OPT" ]; then FAT='-:32 arm64_32:32 arm64:118'
elif [ "$EMULATOR" != --unicorn ]; then FAT='arm64_32:32 arm64:118' # --dynarmic refuses the armv7k slice
else FAT='-:9 armv7k:9 arm64_32:32 arm64:118'; fi
for t in $FAT; do
  a=${t%:*}; want=${t#*:}; opts=; [ $a != - ] && opts="--arch $a"
  "$MACHO_RUN_LOADER" $RUN_OPT $opts "$OUT/fatwatch" > /dev/null 2> "$OUT/fatwatch.err"; rc=$?; n=$((n+1))
  [ $rc = $want ] || { echo "FAIL fatwatch ${opts:-(no --arch)}: exit $rc, expected $want: $(tail -1 "$OUT/fatwatch.err")"; fail=$((fail+1)); }
done
fi
if [ $MACHO_RUN_ARCH = i386 ] && fat_ready fatarch x86_64:ios-sim i386; then
# A universal binary with i386 and x86_64 (the exit code names the slice that ran): without options the emulator
# takes x86_64, --arch i386 and an i386 processor (--cpu) take i386. One with only i386 runs its i386 slice.
[ "${MACHO_RUN_PREBUILT:-0}" = 1 ] && LIPO=true
for a in x86_64 i386; do
  env -u MACHO_RUN_TARGET -u MACHO_RUN_VERSION_MIN -u MACHO_RUN_PLATFORM MACHO_RUN_ARCH=$a "$CLANG_REF" -O2 -c "$TS/fatarch.c" \
    -o "$OUT/fatarch-$a.o" 2> "$OUT/fatarch.cc.log" \
    && env -u MACHO_RUN_TARGET -u MACHO_RUN_VERSION_MIN -u MACHO_RUN_PLATFORM MACHO_RUN_ARCH=$a "$LINK_STATIC" -o "$OUT/fatarch-$a" \
    "$OUT/fatarch-$a.o" 2> "$OUT/fatarch.ld.log"
done
"$LIPO" -create "$OUT/fatarch-x86_64" "$OUT/fatarch-i386" -output "$OUT/fatarch" 2> "$OUT/fatarch.lipo.log"
"$LIPO" -create "$OUT/fatarch-i386" -output "$OUT/fatarch-i386only" 2>> "$OUT/fatarch.lipo.log"
FAT='-:64 i386:86 x86_64:64 cpu-coreduo:86 only-:86'
# A 32-bit macho-run (byte 5 of its ELF header is 1) runs the i386 slice natively and refuses the x86_64 one.
[ -n "$NATIVE_OPT" ] && [ "$(od -An -tu1 -j4 -N1 "$MACHO_RUN_LOADER" | tr -d ' ')" = 1 ] && FAT='-:86 i386:86 x86_64:118 cpu-coreduo:86 only-:86'
for t in $FAT; do
  a=${t%:*}; want=${t#*:}; opts=; f=fatarch
  case $a in only-) f=fatarch-i386only;; -) ;; cpu-*) opts="--cpu ${a#cpu-}";; *) opts="--arch $a";; esac
  "$MACHO_RUN_LOADER" $RUN_OPT $opts "$OUT/$f" > /dev/null 2> "$OUT/fatarch.err"; rc=$?; n=$((n+1))
  [ $rc = $want ] || { echo "FAIL $f ${opts:-(no option)}: exit $rc, expected $want: $(tail -1 "$OUT/fatarch.err")"; fail=$((fail+1)); }
done
# Programs for macOS 10.4 to 10.6, linked by the Clang driver: LC_UNIXTHREAD and crt1.o of the SDK, and before 10.6
# no LC_DYLD_INFO (the indirect symbol table and the relocations bind them).
CC386="$CLANG_DIR/clang"; [ "${MACHO_RUN_PREBUILT:-0}" = 1 ] && CC386=true
for v in 10.4 10.5 10.6; do
  out=$OUT/dyn-print-$v
  "$CC386" -target i386-apple-macos$v -isysroot "$SDK" -O2 -fuse-ld="$LD" $PAGEZERO "$TS/print.c" -o "$out" > "$out.ld.log" 2>&1
  n=$((n+1))
  if [ ! -x "$out" ]; then echo "FAIL dyn-print $v: does not build"; fail=$((fail+1)); continue; fi
  "$MACHO_RUN_LOADER" $RUN_OPT "$out" arg1 > "$out.out" 2> "$out.err"; rc=$?
  [ $rc = 0 ] || { echo "FAIL dyn-print $v: exit $rc: $(tail -1 "$out.err")"; fail=$((fail+1)); continue; }
  diff -q "$OUT/print.host.out" "$out.out" > /dev/null || { echo "FAIL dyn-print $v: output differs"; fail=$((fail+1)); }
done
# A dylib of that format, which the loader slides.
mkdir -p "$OUT/classic"
cl() { "$CC386" -target i386-apple-macos10.5 -isysroot "$SDK" -O2 -fuse-ld="$LD" "$@" >> "$OUT/classic/ld.log" 2>&1; }
rm -f "$OUT/classic/ld.log"
cl -c -DDATA "$TS/classic-dylib.c" -o "$OUT/classic/data.o" && cl -c -DCODE "$TS/classic-dylib.c" -o "$OUT/classic/code.o" \
  && cl -dynamiclib -install_name @executable_path/libclassic.dylib "$OUT/classic/data.o" "$OUT/classic/code.o" -o "$OUT/classic/libclassic.dylib" \
  && cl -DMAIN $PAGEZERO "$TS/classic-dylib.c" "$OUT/classic/libclassic.dylib" -o "$OUT/classic/classic-main"
n=$((n+1))
if [ ! -x "$OUT/classic/classic-main" ]; then echo "FAIL classic-dylib: does not build"; fail=$((fail+1))
else
  "$MACHO_RUN_LOADER" $RUN_OPT "$OUT/classic/classic-main" > "$OUT/classic/out" 2>&1; rc=$?
  [ $rc = 0 ] || { echo "FAIL classic-dylib: exit $rc: $(tail -1 "$OUT/classic/out")"; fail=$((fail+1)); }
fi
# Natively, a program that starts below vm.mmap_min_addr is refused with a message (a PIE program moves up).
if [ -n "$PAGEZERO" ]; then
  MACHO_RUN_LDFLAGS= "$LINK_STATIC" -o "$OUT/lowtext" "$OUT/printnone.o" 2> "$OUT/lowtext.ld.log"
  "$MACHO_RUN_LOADER" $RUN_OPT "$OUT/lowtext" > /dev/null 2> "$OUT/lowtext.err"; rc=$?; n=$((n+1))
  [ $rc = 118 ] && grep -q "below vm.mmap_min_addr" "$OUT/lowtext.err" \
    || { echo "FAIL lowtext: exit $rc, expected 118: $(tail -1 "$OUT/lowtext.err")"; fail=$((fail+1)); }
  # Without --native it runs in Unicorn, with a line that says why.
  "$MACHO_RUN_LOADER" --clean-env "$OUT/lowtext" > /dev/null 2> "$OUT/lowtext-fallback.err"; rc=$?; n=$((n+1))
  [ $rc = 0 ] && grep -q "below vm.mmap_min_addr (.*): running in Unicorn" "$OUT/lowtext-fallback.err" \
    || { echo "FAIL lowtext fallback: exit $rc, expected 0: $(tail -1 "$OUT/lowtext-fallback.err")"; fail=$((fail+1)); }
fi
fi
case $MACHO_RUN_ARCH in armv6|armv7|armv7s|armv7k)
# A program linked by the Clang driver as for a device (PIE, libSystem; on armv6 crt1.o of the SDK and
# LC_UNIXTHREAD), in ARM and Thumb mode. The loader binds its imports to the C library image.
for mode in -marm -mthumb; do
  out=$OUT/dyn-print$mode
  "$CLANG_REF" -O2 $mode -fuse-ld="$LD" "$TS/print.c" -o "$out" > "$out.ld.log" 2>&1
  n=$((n+1))
  if [ ! -x "$out" ]; then echo "FAIL dyn-print $mode: does not build"; fail=$((fail+1)); continue; fi
  "$MACHO_RUN_LOADER" $RUN_OPT "$out" arg1 > "$out.out" 2> "$out.err"; rc=$?
  [ $rc = 0 ] || { echo "FAIL dyn-print $mode: exit $rc: $(tail -1 "$out.err")"; fail=$((fail+1)); continue; }
  diff -q "$OUT/print.host.out" "$out.out" > /dev/null || { echo "FAIL dyn-print $mode: output differs"; fail=$((fail+1)); }
done;;
esac
# A dylib of its own (Clang, ld64), found through @rpath = @loader_path: initializer, rebased pointers, bound
# imports; and the loader's message when the dylib is missing.
"$CLANG_REF" -O2 -dynamiclib -fuse-ld="$LD" -install_name @rpath/libselfdy.dylib "$TS/dylib-lib.c" \
  -o "$OUT/libselfdy.dylib" > "$OUT/dylib.ld.log" 2>&1 \
  && "$CLANG_REF" -O2 -fuse-ld="$LD" "$TS/dylib-main.c" -L"$OUT" -lselfdy -Wl,-rpath,@loader_path \
  -o "$OUT/dylib-main" >> "$OUT/dylib.ld.log" 2>&1
if [ $MACHO_RUN_ARCH = arm64_32 ] && [ -x "$OUT/dylib-main" ] && [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
  # A universal dylib with an arm64 slice: an arm64_32 program loads the arm64_32 slice, as with dyld.
  mv "$OUT/libselfdy.dylib" "$OUT/libselfdy-arm64_32.dylib"
  env -u MACHO_RUN_TARGET -u MACHO_RUN_PLATFORM -u MACHO_RUN_VERSION_MIN MACHO_RUN_ARCH=arm64 "$CLANG_REF" -O2 -dynamiclib -fuse-ld="$LD" \
    -install_name @rpath/libselfdy.dylib "$TS/dylib-lib.c" -o "$OUT/libselfdy-arm64.dylib" >> "$OUT/dylib.ld.log" 2>&1
  "$LIPO" -create "$OUT/libselfdy-arm64.dylib" "$OUT/libselfdy-arm64_32.dylib" \
    -output "$OUT/libselfdy.dylib" >> "$OUT/dylib.ld.log" 2>&1
fi
n=$((n+2))
if [ ! -x "$OUT/dylib-main" ]; then echo "FAIL dylib: does not build"; fail=$((fail+2))
else
  "$MACHO_RUN_LOADER" $RUN_OPT "$OUT/dylib-main" > "$OUT/dylib.out" 2>&1; rc=$?
  [ $rc = 0 ] || { echo "FAIL dylib: exit $rc: $(tail -1 "$OUT/dylib.out")"; fail=$((fail+1)); }
  mkdir -p "$OUT/nodylib" && cp "$OUT/dylib-main" "$OUT/nodylib/"
  "$MACHO_RUN_LOADER" $RUN_OPT "$OUT/nodylib/dylib-main" > "$OUT/dylib-missing.out" 2>&1; rc=$?
  [ $rc = 118 ] && grep -q "libselfdy.dylib, which was not found" "$OUT/dylib-missing.out" \
    || { echo "FAIL dylib missing: exit $rc, expected 118: $(tail -1 "$OUT/dylib-missing.out")"; fail=$((fail+1)); }
fi
# A symbol that a dylib re-exports from another one (a re-export entry of its export trie).
echo _dep_value > "$OUT/reexport.list"
"$CLANG_REF" -O2 -dynamiclib -fuse-ld="$LD" -install_name @rpath/libreexdep.dylib "$TS/reexport-dep.c" \
  -o "$OUT/libreexdep.dylib" > "$OUT/reexport.ld.log" 2>&1 \
  && "$CLANG_REF" -O2 -dynamiclib -fuse-ld="$LD" -install_name @rpath/libreex.dylib "$TS/reexport-lib.c" \
  "$OUT/libreexdep.dylib" -Wl,-reexported_symbols_list,"$OUT/reexport.list" -o "$OUT/libreex.dylib" >> "$OUT/reexport.ld.log" 2>&1 \
  && "$CLANG_REF" -O2 -fuse-ld="$LD" "$TS/reexport-main.c" "$OUT/libreex.dylib" -Wl,-rpath,@loader_path \
  -o "$OUT/reexport-main" >> "$OUT/reexport.ld.log" 2>&1
n=$((n+1))
if [ ! -x "$OUT/reexport-main" ]; then echo "FAIL reexport: does not build"; fail=$((fail+1))
else
  "$MACHO_RUN_LOADER" $RUN_OPT "$OUT/reexport-main" > "$OUT/reexport.out" 2>&1; rc=$?
  [ $rc = 0 ] || { echo "FAIL reexport: exit $rc: $(tail -1 "$OUT/reexport.out")"; fail=$((fail+1)); }
fi
# The dylibs of /usr/lib that the runtime directory provides (libresolv.9.dylib): a program that imports them.
"$CLANG_REF" -O2 -fuse-ld="$LD" "$TS/dyn-resolv.c" -lresolv -o "$OUT/dyn-resolv" > "$OUT/dyn-resolv.ld.log" 2>&1
n=$((n+1))
if [ ! -x "$OUT/dyn-resolv" ]; then echo "FAIL dyn-resolv: does not build"; fail=$((fail+1))
else
  "$MACHO_RUN_LOADER" $RUN_OPT "$OUT/dyn-resolv" > "$OUT/dyn-resolv.out" 2>&1; rc=$?
  [ $rc = 0 ] || { echo "FAIL dyn-resolv: exit $rc: $(tail -1 "$OUT/dyn-resolv.out")"; fail=$((fail+1)); }
fi
# libxar of the runtime directory (the stand-in that ld-classic of the Command Line Tools links).
"$CLANG_REF" -O2 -fuse-ld="$LD" "$TS/dyn-xar.c" "$RT/libxar.1.dylib" -o "$OUT/dyn-xar" > "$OUT/dyn-xar.ld.log" 2>&1
n=$((n+1))
if [ ! -x "$OUT/dyn-xar" ]; then echo "FAIL dyn-xar: does not build"; fail=$((fail+1))
else
  "$MACHO_RUN_LOADER" $RUN_OPT "$OUT/dyn-xar" > "$OUT/dyn-xar.out" 2>&1; rc=$?
  [ $rc = 0 ] || { echo "FAIL dyn-xar: exit $rc: $(tail -1 "$OUT/dyn-xar.out")"; fail=$((fail+1)); }
fi
# The stand-ins for the libraries that Xcode's ld imports (Objective-C runtime, Foundation, CoreFoundation, CoreAnalytics):
# a program that links the dylibs of the runtime directory by path.
# 32-bit ARM has libobjc only.
if [ -f "$RT/libobjc.A.dylib" ]; then
  XS_LIBS="$RT/libobjc.A.dylib $RT/Foundation $RT/CoreFoundation $RT/CoreAnalytics"; XS_DEF=
  if [ ! -f "$RT/Foundation" ]; then XS_LIBS=$RT/libobjc.A.dylib; XS_DEF=-DLIBOBJC_ONLY; fi
  [ -f "$RT/objc-runtime" ] && XS_DEF="$XS_DEF -DREAL_OBJC"
  if [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
    "$CLANG_REF" -O2 $XS_DEF -fuse-ld="$LD" "$TS/usrlib-stubs.c" $XS_LIBS -o "$OUT/usrlib-stubs" > "$OUT/usrlib-stubs.ld.log" 2>&1
  fi
  if [ -x "$OUT/usrlib-stubs" ] || [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
    n=$((n+1))
    if [ ! -x "$OUT/usrlib-stubs" ]; then echo "FAIL usrlib-stubs: does not build"; fail=$((fail+1)); else
      "$MACHO_RUN_LOADER" $RUN_OPT "$OUT/usrlib-stubs" > "$OUT/usrlib-stubs.out" 2>&1; rc=$?
      [ $rc = 0 ] || { echo "FAIL usrlib-stubs: check $rc failed: $(tail -1 "$OUT/usrlib-stubs.out")"; fail=$((fail+1)); }
    fi
  fi
fi
# libc++ of the runtime directory (built with LIBCXX=1): a C++ program linked against the libc++ of the SDK runs with
# the libc++.1.dylib and libc++abi.dylib of the runtime directory (in ARM and Thumb mode on 32-bit ARM).
if [ -f "$RT/libc++.1.dylib" ] && [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
  # The DWARF tables only: with compact unwind the linker drops the FDEs, and libunwind of armv7k reads no compact unwind.
  uw=; [ $MACHO_RUN_ARCH = armv7k ] && uw=$(dwarf_unwind)
  case $uw in *=always) uw="$uw -Wl,-keep_dwarf_unwind" ;; esac
  for mode in $MODES; do
    m=$mode; [ $m = none ] && m=
    lx=$OUT/libcxx$mode
    n=$((n+1))
    if [ -f "$SDK/usr/include/c++/v1/filesystem" ]; then # the headers and the libc++ stub of the SDK
      "$CLANG_REF" --driver-mode=g++ -O1 -std=gnu++20 $m $uw -fuse-ld="$LD" "$TS/libcxx.cpp" -o "$lx" > "$lx.ld.log" 2>&1
    else # an old SDK (iOS 11.4 and older): the headers of llvm-project and the dylib of the runtime directory
      "$CLANG_REF" --driver-mode=g++ -O1 -std=gnu++20 $m $uw -nostdinc++ -nostdlib++ -isystem "$RT/libcxx/config" \
        -isystem "$(ls -d "$TMPDIR"/llvm-project-*/libcxx/include | tail -1)" -fuse-ld="$LD" "$TS/libcxx.cpp" \
        "$RT/libc++.1.dylib" "$RT/libc++abi.dylib" -o "$lx" > "$lx.ld.log" 2>&1
    fi
    if [ ! -x "$lx" ]; then echo "FAIL libcxx $mode: does not build"; fail=$((fail+1)); else
      "$MACHO_RUN_LOADER" $RUN_OPT --timeout 120 "$lx" > "$lx.out" 2> "$lx.err"; rc=$?
      if [ $rc != 0 ]; then echo "FAIL libcxx $mode: exit $rc: $(grep FAIL "$lx.out" | tr '\n' ' ')$(tail -1 "$lx.err")"; fail=$((fail+1)); fi
    fi
  done
fi
[ -z "$MACHO_RUN_ONLY" ] && libstdcxx_check
[ -z "$MACHO_RUN_ONLY" ] && cxx_threads_check
[ -z "$MACHO_RUN_ONLY" ] && atomic_library_check
[ -z "$MACHO_RUN_ONLY" ] && dlfcn_check
[ -z "$MACHO_RUN_ONLY" ] && preflight_check
[ -z "$MACHO_RUN_ONLY" ] && patch_check
[ -z "$MACHO_RUN_ONLY" ] && getsect_framework_check
[ -z "$MACHO_RUN_ONLY" ] && asan_check
[ -z "$MACHO_RUN_ONLY" ] && vm_dyn_check
[ -z "$MACHO_RUN_ONLY" ] && thr_fixed_slots_check
[ -z "$MACHO_RUN_ONLY" ] && thr_clone_fail_check
[ -z "$MACHO_RUN_ONLY" ] && script_check
[ -z "$MACHO_RUN_ONLY" ] && unixthread_start_check
[ -z "$MACHO_RUN_ONLY" ] && version_min_macos_check
[ -z "$MACHO_RUN_ONLY" ] && start_sigchld_check
[ -z "$MACHO_RUN_ONLY" ] && ubsan_check
[ -z "$MACHO_RUN_ONLY" ] && tsan_check
[ -z "$MACHO_RUN_ONLY" ] && asan_gcc_check
[ -z "$MACHO_RUN_ONLY" ] && arm64e_check
[ -z "$MACHO_RUN_ONLY" ] && backtrace_check
[ -z "$MACHO_RUN_ONLY" ] && fp_start_check
[ -z "$MACHO_RUN_ONLY" ] && dispatch_start_check
[ -z "$MACHO_RUN_ONLY" ] && personality_check
[ -z "$MACHO_RUN_ONLY" ] && os_version_check
[ -z "$MACHO_RUN_ONLY" ] && system_version_check
[ -z "$MACHO_RUN_ONLY" ] && framework_standin_check
if [ "$MACHO_RUN_PLATFORM" = macos ] && { [ -z "$MACHO_RUN_ONLY" ] || [[ net-offline =~ $MACHO_RUN_ONLY ]]; }; then
  net_offline_check
fi
# zlib of the runtime directory (built with ZLIB=1): a program linked against libz of the SDK runs with libz.1.dylib.
if [ -f "$RT/libz.1.dylib" ] && [ "${MACHO_RUN_PREBUILT:-0}" != 1 ]; then
  n=$((n+1))
  "$CLANG_REF" -O2 -fuse-ld="$LD" "$TS/zlib.c" -lz -o "$OUT/zlib" > "$OUT/zlib.ld.log" 2>&1
  if [ ! -x "$OUT/zlib" ]; then echo "FAIL zlib: does not build"; fail=$((fail+1)); else
    "$MACHO_RUN_LOADER" $RUN_OPT --timeout 120 "$OUT/zlib" > "$OUT/zlib.out" 2> "$OUT/zlib.err"; rc=$?
    [ $rc = 0 ] || { echo "FAIL zlib: check $rc failed: $(tail -1 "$OUT/zlib.err")"; fail=$((fail+1)); }
  fi
fi
[ -z "$MACHO_RUN_ONLY" ] && optlibs_check
# The Objective-C runtime (objc/, marked by the file objc-runtime in the runtime directory) and CoreFoundation
# (corefoundation/, marked by corefoundation-runtime): programs linked against the SDK's libobjc and CoreFoundation,
# whose output must be what macOS 26 printed.
objc_cf_check() {
  local name=$1 src=$2 want=$3; shift 3
  n=$((n+1))
  [ "${MACHO_RUN_PREBUILT:-0}" = 1 ] || { rm -f "$OUT/$name"; "$CLANG_REF" -O1 -fuse-ld="$LD" "$@" "$src" -o "$OUT/$name" > "$OUT/$name.ld.log" 2>&1; }
  if [ ! -x "$OUT/$name" ]; then echo "FAIL $name: does not build"; fail=$((fail+1)); return; fi
  (cd "$OUT" && exec "$MACHO_RUN_LOADER" $RUN_OPT --timeout 120 "$OUT/$name" $RUN_ARGS) > "$OUT/$name.out" 2> "$OUT/$name.err"; rc=$?
  if [ $rc != 0 ]; then echo "FAIL $name: exit $rc: $(tail -1 "$OUT/$name.err")"; fail=$((fail+1))
  elif ! diff -q "$want" "$OUT/$name.out" > /dev/null; then
    echo "FAIL $name: output differs from ${want##*/}:"; diff "$want" "$OUT/$name.out" | head; fail=$((fail+1))
  fi
}
if [ -f "$RT/objc-runtime" ]; then
  objc_cf_check objc-basic "$TS/objc-basic.m" "$TS/objc-basic.expected" \
    -fobjc-arc -fobjc-exceptions -lobjc
  objc_cf_check objc-impblock "$TS/objc-impblock.m" "$TS/objc-impblock.expected" \
    -fobjc-arc -lobjc
  # Manual reference counting, and a superclass in a dylib that has grown (objc-slide-base.m).
  [ "${MACHO_RUN_PREBUILT:-0}" = 1 ] || "$CLANG_REF" -O1 -fuse-ld="$LD" -dynamiclib -install_name @rpath/libobjc-slide-base.dylib \
    -I"$TS" "$TS/objc-slide-base.m" -lobjc -o "$OUT/libobjc-slide-base.dylib" > "$OUT/objc-slide-base.ld.log" 2>&1
  objc_cf_check objc-mrc "$TS/objc-mrc.m" "$TS/objc-mrc.expected" -fno-objc-arc \
    -I"$TS" "$OUT/libobjc-slide-base.dylib" -Wl,-rpath,@executable_path -lobjc
  objc_cf_check objc-alloc "$TS/objc-alloc.m" "$TS/objc-alloc.expected" -fobjc-arc -lobjc
  objc_cf_check objc-race "$TS/objc-race.m" "$TS/objc-race.expected" -fobjc-arc -lobjc
  objc_cf_check objc-fork "$TS/objc-fork.m" "$TS/objc-fork.expected" -fno-objc-arc -lobjc
  objc_cf_check objc-ivars "$TS/objc-ivars.m" "$TS/objc-ivars.expected" -fobjc-arc -lobjc
  objc_cf_check objc-atomic-struct "$TS/objc-atomic-struct.m" "$TS/objc-atomic-struct.expected" -fobjc-arc -lobjc
  objc_cf_check objc-cpp-copy "$TS/objc-cpp-copy.m" "$TS/objc-cpp-copy.expected" -fno-objc-arc -lobjc
  objc_cf_check objc-rr-race "$TS/objc-rr-race.m" "$TS/objc-rr-race.expected" -fno-objc-arc -lobjc
  objc_cf_check objc-reflect "$TS/objc-reflect.m" "$TS/objc-reflect.expected" \
    -fobjc-arc -Wno-deprecated-declarations -lobjc
  # Without optimization ARC keeps every retain and release. The open SDK's libobjc.tbd lacks the function after -U.
  objc_cf_check objc-dispatch "$TS/objc-dispatch.m" "$TS/objc-dispatch.expected" \
    -O0 -fobjc-arc -lobjc -Wl,-U,_objc_retainAutoreleaseReturnValue
  objc_cf_check objc-dispatch-mrc "$TS/objc-dispatch-mrc.m" "$TS/objc-dispatch-mrc.expected" \
    -fno-objc-arc -lobjc
  objc_cf_check objc-dispatch-c "$TS/objc-dispatch-mrc.m" "$TS/objc-dispatch-mrc.expected" \
    -fno-objc-arc -DOS_OBJECT_USE_OBJC=0 -lobjc
  objc_cf_check dispatch-objc-later "$TS/dispatch-objc-later.c" "$TS/dispatch-objc-later.expected" \
    -DWITHOUT_LIBOBJC
fi
if [ -f "$RT/corefoundation-runtime" ]; then
  objc_cf_check cf-basic "$TS/cf-basic.c" "$TS/cf-basic.expected" -fblocks \
    -framework CoreFoundation
  objc_cf_check sc-proxies "$TS/sc-proxies.c" "$TS/sc-proxies.expected" \
    -framework SystemConfiguration -framework CoreFoundation
  objc_cf_check security-stand-in "$TS/security-stand-in.c" "$TS/security-stand-in.expected" \
    -framework Security -framework IOKit -framework CoreServices -framework CoreFoundation
  objc_cf_check security-anchors "$TS/security-anchors.c" "$TS/security-anchors.expected" \
    -framework Security -framework CoreFoundation
  objc_cf_check security-own-ssl "$TS/security-own-ssl.c" "$TS/security-own-ssl.expected" \
    -Wl,-export_dynamic -framework Security -framework CoreFoundation
  if [ "$MACHO_RUN_PLATFORM" = macos ]; then
    objc_cf_check iokit-registry "$TS/iokit-registry.c" "$TS/iokit-registry.expected" \
      -framework IOKit -framework CoreFoundation
    # gpu.m needs headers of OpenCL and Metal, which the Open SDK does not have, and stubs of the other two frameworks.
    fw=$SDK/System/Library/Frameworks
    if [ -f "$RT/Metal" ] && [ -f "$RT/OpenCL" ] && [ -f "$fw/OpenCL.framework/Headers/opencl.h" ] &&
      [ -f "$fw/Metal.framework/Headers/Metal.h" ] && [ -d "$fw/MetalPerformanceShaders.framework" ] &&
      [ -d "$fw/MetalPerformanceShadersGraph.framework" ]; then
      objc_cf_check gpu "$TS/gpu.m" "$TS/gpu.expected" -fno-objc-arc -lobjc -framework CoreFoundation \
        -framework OpenCL -framework Metal -framework MetalPerformanceShaders -framework MetalPerformanceShadersGraph
    fi
  fi
  security_optlib_check
  security_verify_check
fi
# Foundation (optlibs/foundation.sh), in full macOS runtimes and with OPTLIBS=foundation. A runtime that was built
# with it (see <runtime>.config)
# must have it, unless the build said why it skipped it; a runtime that was built without it must not.
# foundation-more writes into its current directory.
if grep -qs '^OPTLIBS=.*foundation' "$RT.config" && [ "$MACHO_RUN_PLATFORM" = macos ] && [ ! -f "$RT/foundation.skipped" ] &&
  { [ $MACHO_RUN_ARCH = x86_64 ] || [ $MACHO_RUN_ARCH = arm64 ]; }; then
  n=$((n+1))
  for f in foundation-runtime Foundation CoreFoundation licenses/foundation/APPLE_LICENSE \
    licenses/foundation/darling-foundation-LICENSE licenses/foundation/darling-corefoundation-LICENSE; do
    [ -f "$RT/$f" ] || { echo "FAIL foundation: built with Foundation, but $f is missing"; fail=$((fail+1)); }
  done
elif [ -f "$RT/foundation-runtime" ] && ! grep -qs '^OPTLIBS=.*foundation' "$RT.config"; then
  echo "FAIL foundation: the runtime has Foundation, but was not built with it"; fail=$((fail+1))
fi
if [ -f "$RT/foundation-runtime" ]; then
  objc_cf_check foundation-basic "$TS/foundation-basic.m" "$TS/foundation-basic.expected" \
    -fobjc-arc -fobjc-exceptions -framework Foundation
  objc_cf_check foundation-more "$TS/foundation-more.m" "$TS/foundation-more.expected" \
    -fobjc-arc -fobjc-exceptions -Wno-deprecated-declarations -framework Foundation
  RUN_OPT="$RUN_OPT$GREEN_OPT" objc_cf_check cf-ports "$TS/cf-ports.c" "$TS/cf-ports.expected" -fblocks \
    -framework CoreFoundation
  objc_cf_check cf-ports-proc "$TS/cf-ports-proc.c" "$TS/cf-ports-proc.expected" \
    -framework CoreFoundation
  objc_cf_check foundation-ports "$TS/foundation-ports.m" "$TS/foundation-ports.expected" \
    -fobjc-arc -fobjc-exceptions -Wno-deprecated-declarations -framework Foundation
  objc_cf_check foundation-dispatch "$TS/foundation-dispatch.m" \
    "$TS/foundation-dispatch.expected" -O0 -fobjc-arc -framework Foundation
  objc_cf_check foundation-operation "$TS/foundation-operation.m" \
    "$TS/foundation-operation.expected" -fobjc-arc -Wno-arc-retain-cycles -framework Foundation
  objc_cf_check foundation-load "$TS/foundation-load.m" "$TS/foundation-load.expected" \
    -fobjc-arc -framework Foundation
  objc_cf_check foundation-limits "$TS/foundation-limits.m" "$TS/foundation-limits.expected" \
    -fobjc-arc -fobjc-exceptions -Wno-deprecated-declarations -framework Foundation
  if [ -f "$RT/libcurl.4.dylib" ]; then
    objc_cf_check foundation-url "$TS/foundation-url.m" "$TS/foundation-url.expected" \
      -fobjc-arc -framework Foundation
    objc_cf_check foundation-url-policy "$TS/foundation-url-policy.m" "$TS/foundation-url-policy.expected" \
      -fno-objc-arc -framework Foundation
    [ "${MACHO_RUN_PREBUILT:-0}" = 1 ] || "$CLANG_REF" -O1 -fuse-ld="$LD" -dynamiclib \
      -install_name @rpath/libfoundation-url-memory.dylib "$TS/foundation-url-memory-dylib.c" \
      -o "$OUT/libfoundation-url-memory.dylib" > "$OUT/foundation-url-memory-dylib.ld.log" 2>&1
    objc_cf_check foundation-url-memory "$TS/foundation-url-memory.m" "$TS/foundation-url-memory.expected" \
      -fobjc-arc -framework Foundation "$OUT/libfoundation-url-memory.dylib" -Wl,-rpath,@executable_path
  fi
  n=$((n+1))
  grep -q 'foundation-basic\[.*\] done with NSLog 5' "$OUT/foundation-basic.err" || {
    echo "FAIL foundation-basic: NSLog wrote no line to stderr"; fail=$((fail+1)); }
fi
# --trace=FILE: the system call log of a small program (Open, Write, Read, Unlink, an error, Exit), in the
# Unicorn run and, with MACHO_RUN_NATIVE=1, in the --native run. The lines must come in this order.
tm=${MODES%% *}; [ "$tm" = none ] && tm=
"$CLANG_REF" -O2 $tm -c "$TS/trace.c" -o "$OUT/trace.o" 2> "$OUT/trace.cc.log" \
  && "$LINK_STATIC" -o "$OUT/trace" "$OUT/trace.o" 2> "$OUT/trace.ld.log"
n=$((n+1)); rm -f "$OUT/trace.log"
if [ ! -x "$OUT/trace" ]; then echo "FAIL trace: does not build"; fail=$((fail+1))
else
  "$MACHO_RUN_LOADER" $RUN_OPT --trace="$OUT/trace.log" "$OUT/trace" "$OUT/trace.tmp" > /dev/null 2> "$OUT/trace.err"; rc=$?
  TRACE_LINES=('^\[1\] OpenWithErrno\("[^"]*"\.*, O_WRONLY\|O_CREAT\|O_TRUNC, 0600\) = [0-9]+$'
    '^\[1\] Write\([0-9]+, 0x[0-9a-f]+, 6\) = 6$' '^\[1\] Close\([0-9]+\) = 0$'
    '^\[1\] OpenWithErrno\("[^"]*"\.*, O_RDONLY, 0\) = [0-9]+$' '^\[1\] Read\([0-9]+, 0x[0-9a-f]+, 16\) = 6$'
    '^\[1\] Unlink\("[^"]*"\.*\) = 0$' '^\[1\] OpenWithErrno\("/no/such/trace-file", O_RDONLY, 0\) = -1 ENOENT \(2\)$'
    '^\[1\] Exit\(7\)$')
  missing=; skip=0
  for pat in "${TRACE_LINES[@]}"; do
    ln=$(tail -n +$((skip+1)) "$OUT/trace.log" 2> /dev/null | grep -n -E -m1 -- "$pat" | cut -d: -f1)
    [ -n "$ln" ] && skip=$((skip+ln)) || { missing=$pat; break; }
  done
  if [ $rc != 7 ]; then echo "FAIL trace: exit $rc, expected 7: $(tail -1 "$OUT/trace.err")"; fail=$((fail+1))
  elif [ -n "$missing" ]; then echo "FAIL trace: no line (in this order) matches $missing, see $OUT/trace.log"; fail=$((fail+1)); fi
fi
# setjmp, getpid and arc4random of native x86_64 programs with real threads do not call the loader each time: the --trace
# has the four seeds of calls-without-loader.c and its two changes of the mask.
if [ $KIND = x86_64 ] && [ $REAL = 1 ]; then
n=$((n+1)); rm -f "$OUT/cwl.log"
"$CLANG_REF" -O2 $tm -c "$TS/calls-without-loader.c" -o "$OUT/cwl.o" 2> "$OUT/cwl.cc.log" \
  && "$LINK_STATIC" -o "$OUT/cwl" "$OUT/cwl.o" 2> "$OUT/cwl.ld.log" \
  && "$MACHO_RUN_LOADER" $RUN_OPT --trace="$OUT/cwl.log" "$OUT/cwl" > /dev/null 2> "$OUT/cwl.err"; rc=$?
calls="$(grep -c '\] Entropy(' "$OUT/cwl.log") $(grep -c '\] SigProcMask(' "$OUT/cwl.log") $(grep -c '\] GetPid(' "$OUT/cwl.log")"
[ "$rc $calls" = "0 4 2 0" ] || {
  echo "FAIL calls-without-loader: exit $rc, calls for seeds, masks and process ids: $calls instead of 4 2 0"; fail=$((fail+1)); }
fi
# Named semaphores and shared memory on a host without /dev/shm (a chroot): their tests in a mount namespace of
# bubblewrap.
no_shm_check() { # test
command -v bwrap > /dev/null && [ -x "$OUT/$1${MODES%% *}" ] || return 0
local BW=(bwrap --bind / / --tmpfs /dev --dev-bind /dev/null /dev/null --dev-bind /dev/urandom /dev/urandom)
"${BW[@]}" true 2> /dev/null || return 0
n=$((n+1))
"${BW[@]}" "$MACHO_RUN_LOADER" $RUN_OPT --timeout 60 "$OUT/$1${MODES%% *}" > "$OUT/$1-no-shm.out" 2> "$OUT/$1-no-shm.err"
diff "$TS/$1.expected" "$OUT/$1-no-shm.out" > "$OUT/$1-no-shm.diff" \
  || { echo "FAIL $1 without /dev/shm:"; head "$OUT/$1-no-shm.diff"; fail=$((fail+1)); }
}
# The end of the helper while a child of vfork uses the memory of the program: the run ends with an error.
helper_dies_check() {
local P=$OUT/vfork-helper-dies hm=${MODES%% *} pid helper= p rc
[ -n "$NATIVE_OPT" ] && [ $REAL = 1 ] && [ -d /proc/self ] || return 0
[ "$hm" = none ] && hm=
n=$((n+1))
"$CLANG_REF" -O2 $hm -c "$TS/vfork-helper-dies.c" -o "$P.o" 2> "$P.cc.log" && "$LINK_STATIC" -o "$P" "$P.o" 2> "$P.ld.log"
[ -x "$P" ] || { echo "FAIL vfork-helper-dies: does not build"; fail=$((fail+1)); return; }
rm -f "$P.in"; mkfifo "$P.in"; : > "$P.out"
"$MACHO_RUN_LOADER" $RUN_OPT --timeout 0 "$P" < "$P.in" > "$P.out" 2> "$P.err" &
pid=$!
exec 7> "$P.in"
for i in $(seq 100); do [ -s "$P.out" ] && break; sleep 0.1; done
# One child is the helper, the other one the loader of the child. Not every kernel has /proc/PID/task/TID/children.
for p in $(grep -l "^PPid:[[:space:]]*$pid\$" /proc/[0-9]*/status 2> /dev/null | cut -d/ -f3); do
  [ "$(readlink /proc/$p/exe)" = "$(readlink /proc/$pid/exe)" ] || helper=$p
done
[ -n "$helper" ] && kill -9 $helper
echo >&7
exec 7>&-
for i in $(seq 100); do kill -0 $pid 2> /dev/null || break; sleep 0.1; done
if kill -9 $pid 2> /dev/null; then wait $pid 2> /dev/null; echo "FAIL vfork-helper-dies: does not end"; fail=$((fail+1)); return; fi
wait $pid; rc=$?
[ -n "$helper" ] && [ $rc != 0 ] && [ -s "$P.err" ] || { echo "FAIL vfork-helper-dies: exit $rc: $(cat "$P.err")"; fail=$((fail+1)); }
}
# The end of the helper while the loader waits in a host call that does not return.
helper_dies_waiting_check() {
local P=$OUT/helper-dies hm=${MODES%% *} pid loader threads waits helper p rc mode want text
[ -n "$NATIVE_OPT" ] && [ $REAL = 1 ] && [ -d /proc/self ] || return 0
[ "$hm" = none ] && hm=
"$CLANG_REF" -O2 $hm -c "$TS/helper-dies.c" -o "$P.o" 2> "$P.cc.log" && "$LINK_STATIC" -o "$P" "$P.o" 2> "$P.ld.log"
rm -f "$P.in"; mkfifo "$P.in"
for mode in read recv accept wait thread vfork child; do
n=$((n+1)); helper=
[ -x "$P" ] || { echo "FAIL helper-dies $mode: does not build"; fail=$((fail+1)); continue; }
: > "$P.out"
"$MACHO_RUN_LOADER" $RUN_OPT --timeout 0 "$P" $mode < "$P.in" > "$P.out" 2> "$P.err" &
pid=$!
exec 7> "$P.in"
for i in $(seq 100); do [ -s "$P.out" ] && break; sleep 0.1; done
# The loader starts a thread that watches the helper right before such a call. In a child, the program has printed the
# number of its loader.
loader=$pid threads=2
[ $mode = thread ] && threads=3
[ $mode = child ] && loader=$(head -1 "$P.out")
waits=
for i in $(seq 250); do
  [ "$(ls "/proc/$loader/task" 2> /dev/null | wc -l)" -ge $threads ] && { waits=1; break; }
  sleep 0.02
done
# The helper of a child is a child of the other helper.
for p in $(grep -l "^PPid:[[:space:]]*$pid\$" /proc/[0-9]*/status 2> /dev/null | cut -d/ -f3); do
  [ "$(readlink /proc/$p/exe)" = "$(readlink /proc/$pid/exe)" ] || helper=$p
done
[ $mode = child ] && [ -n "$helper" ] && helper=$(grep -l "^PPid:[[:space:]]*$helper\$" /proc/[0-9]*/status 2> /dev/null | cut -d/ -f3 | head -1)
[ -n "$helper" ] && kill -9 $helper
for i in $(seq 100); do kill -0 $pid 2> /dev/null || break; sleep 0.1; done
rc=ended; kill -9 $pid 2> /dev/null && rc="does not end"
exec 7>&-
[ "$rc" = ended ] || { wait $pid 2> /dev/null; echo "FAIL helper-dies $mode: $rc"; fail=$((fail+1)); continue; }
wait $pid; rc=$?
[ -n "$waits" ] || { echo "FAIL helper-dies $mode: the loader does not watch the helper"; fail=$((fail+1)); continue; }
# The program is the parent of the child, sees that it fails and ends with 0.
want=119 text="program terminated by SIGKILL"
[ $mode = child ] && want=0 text="the helper of the forked process ended"
[ -n "$helper" ] && [ $rc = $want ] && [ "$(cat "$P.err")" = "macho-run: $text" ] || { echo "FAIL helper-dies $mode: exit $rc: $(cat "$P.err")"; fail=$((fail+1)); }
done
}
# SIGKILL of a program and its children leaves no process behind, the helpers of --native included (selftest/fork-kill.c).
# All processes of the run are in a session of their own.
fork_kill_check() {
local P=$OUT/fork-kill hm=${MODES%% *} sid left= how
command -v setsid > /dev/null && [ -d /proc/self ] || return 0
[ "$hm" = none ] && hm=
"$CLANG_REF" -O2 $hm -c "$TS/fork-kill.c" -o "$P.o" 2> "$P.cc.log" && "$LINK_STATIC" -o "$P" "$P.o" 2> "$P.ld.log"
for how in fork vfork; do
n=$((n+1))
if [ ! -x "$P" ]; then echo "FAIL fork-kill: does not build"; fail=$((fail+1)); return; fi
members() { cat /proc/[0-9]*/stat 2> /dev/null | sed 's/^\([0-9]*\) (.*) /\1 /' | awk -v s=$sid '$5 == s && $2 != "Z" {print $1}'; }
: > "$P.out"; set --; [ $how = vfork ] && set -- vfork
setsid "$MACHO_RUN_LOADER" $RUN_OPT --timeout 60 "$P" "$@" > "$P.out" 2> "$P.err" &
sid=$!
for i in $(seq 100); do [ $(wc -l < "$P.out") = 3 ] && break; sleep 0.1; done
if [ $(wc -l < "$P.out") != 3 ]; then echo "FAIL fork-kill $how: does not start: $(tail -1 "$P.err")"; fail=$((fail+1)); fi
kill -9 $(cat "$P.out") 2> /dev/null
wait $sid 2> /dev/null
for i in $(seq 30); do left=$(members); [ -z "$left" ] && break; sleep 0.1; done
[ -z "$left" ] || { echo "FAIL fork-kill $how: processes left: "$left; fail=$((fail+1)); kill -9 $left; }
done
}
# isatty, TIOCGWINSZ and tcgetattr: no terminal for a pipe, and, when script (util-linux) exists, a terminal of the
# size that stty sets in a pseudo-terminal.
tm=${MODES%% *}; [ "$tm" = none ] && tm=
"$CLANG_REF" -O2 $tm -c "$TS/terminal.c" -o "$OUT/terminal.o" 2> "$OUT/terminal.cc.log" \
  && "$LINK_STATIC" -o "$OUT/terminal" "$OUT/terminal.o" 2> "$OUT/terminal.ld.log"
n=$((n+1))
if [ ! -x "$OUT/terminal" ]; then echo "FAIL terminal: does not build"; fail=$((fail+1))
else
  echo | "$MACHO_RUN_LOADER" $RUN_OPT "$OUT/terminal" none 2>&1 | cat > "$OUT/terminal.out"; rc=${PIPESTATUS[1]}
  [ $rc = 0 ] || { echo "FAIL terminal: none: check $rc failed"; fail=$((fail+1)); }
  if command -v script > /dev/null && script -q -E never -c true /dev/null > /dev/null 2>&1; then
    n=$((n+1))
    script -q -e -E never -c "stty rows 31 cols 97; $MACHO_RUN_LOADER $RUN_OPT $OUT/terminal tty 31 97" /dev/null > "$OUT/terminal.tty.out" 2>&1
    rc=$?
    [ $rc = 0 ] || { echo "FAIL terminal: tty: check $rc failed (see $OUT/terminal.tty.out)"; fail=$((fail+1)); }
  fi
fi
stdio_tty_check
tty_check
for t in sem-posix posix-fileproc shm-processes; do no_shm_check $t; done
fork_kill_check
helper_dies_check
helper_dies_waiting_check
mach_session_check
[ -z "$NATIVE_OPT" ] && [ "$EMULATOR" = --unicorn ] && gdbstub_check
[ -z "$NATIVE_OPT" ] && [ "$EMULATOR" = --unicorn ] && gdbsession_check
echo "selftest: $n checks, $fail failed"
[ $fail = 0 ]
