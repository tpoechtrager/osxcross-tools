# Runtime libraries

- [Files, directory trees and ACLs](#files-directory-trees-and-acls)
- [Math library](#math-library)
- [Regular expressions](#regular-expressions)
- [libdispatch](#libdispatch)
- [CommonCrypto](#commoncrypto)
- [Backtraces](#backtraces)

## Files, directory trees and ACLs

- `glob`, `glob_b` and `globfree` are FreeBSD's ([libc/file/glob.c](../../src/macho-runtime/libc/file/glob.c)).  
  A range such as
  `[a-z]` compares code points in every locale.  
  Brace expansions are sorted together, as in FreeBSD 14.
- `fts_open`, `fts_open_b` and the other `fts_*` calls are FreeBSD's ([libc/file/fts.c](../../src/macho-runtime/libc/file/fts.c)),
  with the `FTS` and `FTSENT` of the SDK headers.  
  The newer interface for deployment targets of macOS 28 (`$NFTS`)
  is missing.
- On `x86_64` and `i386` macOS only the `$INODE64` names of `glob` and `fts` exist.
- `removefile`, `removefileat` and the `removefile_state_*` calls work.  
  The secure flags overwrite the data of a file
  with one hard link; whether the old blocks are gone depends on the host's file system.
- `creat`, `renamex_np` and `renameatx_np` (`RENAME_SWAP` and `RENAME_EXCL`, on Linux with `renameat2`; `ENOTSUP` on a host file system without the flag) work.  
  `RENAME_SECLUDE`, `RENAME_NOFOLLOW_ANY` and `RENAME_RESOLVE_BENEATH` fail with `ENOTSUP`, as do `clonefile`,
  `clonefileat` and `fclonefileat`.
- ACLs exist in memory only (`sys/acl.h`, with the text and the external forms).  
  A file has none: `acl_get_file` and
  the like fail with `ENOENT`, and setting a non-empty ACL on a file fails with `ENOTSUP`.  
  There is no directory
  service, so `acl_to_text` knows names only for the UUIDs that stand for a user or group id.
- `filesec_t`, `statx_np`, `openx_np`, `mkdirx_np`, `mkfifox_np` and `chmodx_np` work with owner, group and mode.

## Math library

The `<math.h>`, `<complex.h>` and `<fenv.h>` functions are musl's, built into `libc.a` and into the
`libsystem` image (sources in [src/macho-runtime/libc/libm/](../../src/macho-runtime/libc/libm/), license in
`COPYRIGHT-musl` there).  
They compute in the emulated CPU, so results do not depend on the host.  
`libc/libm/darwin.c` and `libc/libm/fenv.c` add what Darwin has and musl lacks.  
The library has:

- float, double and long double variants (long double is the x87 type on `x86_64`, else double);
- the Darwin names `__sinpi`, `__cospi`, `__tanpi` (and the `f` variants), `__exp10`, `__sincos_stret` and its
  relatives, `__fpclassify*`, `__isnan*` and the like, `__math_errhandling`, `lgamma_r`, `signgam`, `j0` to `yn`;
- `fenv_t` and the constants of the SDK, with `feclearexcept`, `fetestexcept`, `feraiseexcept`, `fegetround`,
  `fesetround`, `fegetenv`, `fesetenv`, `feholdexcept`, `feupdateenv`, `fegetexceptflag`, `fesetexceptflag`,
  `FE_DFL_ENV` and, on `arm64`, `FE_DFL_DISABLE_DENORMS_ENV`.

Behavior to know:

- Like Darwin, the functions raise exceptions and never set `errno` (`math_errhandling` is `MATH_ERREXCEPT`).
  glibc sets `errno` too.
- The library is built with `-ffp-model=strict`: the compiler neither moves floating-point operations across
  flag tests nor evaluates both branches of a condition, so the flags are those of the algorithm. musl's
  algorithms assume round to nearest; `libm-fenv.c` checks only that the common functions give nearly the
  same results in the directed modes.
- Errors against glibc (the largest of 3000 random inputs per function): up to 1 ulp for most functions, up to
  2 for the hyperbolic functions, `erfc`, `expm1` and `hypot`.  
  Near their zeros `lgamma` is off by up to 147 ulps
  (`lgammaf` 15) and `y0` by 96.  
  `tgamma` is off by up to 5.5 ulps, and `powl` by up to 416 ulps for large
  results on `x86_64`.
- Unicorn does not set the exception flags of `x86_64` (SSE and x87): `fetestexcept` always returns 0 there.  
  With
  `--native` and on `arm64` and 32-bit `ARM` the flags work.
- `lrint` and `lround` of a value outside the range follow the CPU (`arm64`: saturation, `x86_64`: the most negative
  number), as on Darwin.
- The SIMD functions of libsystem_m (`__sin_d2`, `_simd_*`) and the half-precision functions are missing.
## Regular expressions

`regcomp`, `regexec`, `regerror` and `regfree` are musl's version of TRE (2-clause BSD license, sources in
[src/macho-runtime/libc/regex/](../../src/macho-runtime/libc/regex/)) with Darwin's `regex_t`, flags, error numbers
and messages, and the behavior of macOS 26 for basic and extended expressions.  
`REG_NOSPEC`, `REG_PEND`,
`REG_STARTEND`, `regncomp`, `regnexec`, the wide character functions (`regwcomp` and the others) and the `*_l`
variants work.

Known limits:

- `REG_ENHANCED` is there in part: `\|`, `\+` and `\?` in basic expressions and `\d`, `\w`, `\s` with their
  negations.  
  Non-greedy repetition, `REG_MINIMAL`, `(?:...)`, word boundaries and the other escapes of the
  enhanced syntax are missing: `regcomp` returns `REG_INVARG`.
- Where a match can be divided among the groups in more than one way, the groups can report other offsets
  than on macOS, mostly with repeated or empty groups: `(a|ab)(c|bcd)(d*)` on `abcd` gives `a`, `bcd`
  and an empty third group, macOS gives `ab`, `c` and `d`.  
  The offsets of the whole match are the same.
- An equivalence class `[[=e=]]` holds `e` only; macOS adds the accented letters in UTF-8 locales.
- Back references to multibyte characters and the offsets of `regwexec` are correct; macOS 26 finds no
  match for the former and reports offsets one too high for the latter.

## libdispatch

libdispatch (Grand Central Dispatch) is swift-corelibs-libdispatch (swift-6.4.4-RELEASE), built into `libc.a`
and into the `libsystem` image (sources in [src/macho-runtime/dispatch/libdispatch/](../../src/macho-runtime/dispatch/libdispatch/),
Apache License 2.0 with the Runtime Library Exception, `LICENSE` there).  
It is compiled with Darwin's headers as
for a generic Unix ([dispatch/emu-platform.h](../../src/macho-runtime/dispatch/emu-platform.h)): its own pool of worker
threads, a manager thread for timers and sources, and the futex calls of the loader.  
The changes for macho-run are marked with `DISPATCH_EMU`.  
Programs use the SDK's headers and get queues (serial, concurrent, the global and the
main queue with `dispatch_main`), barriers, target queues, suspension, queue-specific data, groups, semaphores,
`dispatch_once`, `dispatch_apply`, `dispatch_after`, the block objects (`dispatch_block_create` and the like),
`dispatch_data`, `dispatch_read` and `dispatch_write`.

- Sources: timers, `DATA_ADD`, `DATA_OR`, `READ` and `WRITE` on descriptors, `MACH_RECV`, and `MACH_SEND` with
  `DISPATCH_MACH_SEND_DEAD` work. `DISPATCH_MACH_SEND_POSSIBLE` is accepted but never reported. libdispatch does
  not use the C library's kqueue; [dispatch/kevent-local.c](../../src/macho-runtime/dispatch/kevent-local.c) stands in for
  the filters that these need.  
  A `SIGNAL`, `PROC` or `VNODE` source is created but never fires (with
  `LIBDISPATCH_LOG=stderr`, libdispatch reports `kevent add: "Operation not supported"`).  
  `dispatch_mach_create`
  returns `NULL`.
- `dispatch_io` and `dispatch_write` do not set `F_SETNOSIGPIPE` on a pipe as libdispatch does on macOS (the C
  library lacks it), so a write to a pipe without a reader sends `SIGPIPE`.
- When a worker blocks in a wait of libdispatch (a semaphore, a group, `dispatch_sync`) while work waits, another
  worker starts, as Darwin's kernel does, up to 255.  
  A worker that blocks elsewhere (a mutex, `sleep`, `read`) does
  not start one.
- A descriptor that a read or write source watches is polled every millisecond, so that a wait for it can end at the
  next timer in the virtual clock of Unicorn and `--green-threads`.
- Messages that libdispatch logs before it crashes a program (`BUG IN CLIENT OF LIBDISPATCH`) go nowhere, as on a
  terminal of macOS; `--env LIBDISPATCH_LOG=stderr` shows them.

## CommonCrypto

`libc/crypto/commoncrypto.c` and `libc/crypto/commoncryptor.c` implement the interfaces of `<CommonCrypto/...>` that need
no hardware: `CC_MD4`, `CC_MD5`, `CC_SHA1`, `CC_SHA224`, `CC_SHA256`, `CC_SHA384` and `CC_SHA512` (one-shot and
`_Init`/`_Update`/`_Final`), `CCHmac*`, `CCKeyDerivationPBKDF` (PBKDF2 with HMAC-SHA-1 to SHA-512),
`CCRandomGenerateBytes` and `CCCryptor*` / `CCCrypt` for AES (128, 192, 256), DES, 3DES and RC4 in ECB, CBC,
CFB, CFB8, CTR and OFB mode, with PKCS7 padding for ECB and CBC.  
The results and the sizes of the output of
update and final are those of macOS 26 ([commoncrypto-digest.c](../../tests/selftest/commoncrypto-digest.c),
[commoncrypto-cryptor.c](../../tests/selftest/commoncrypto-cryptor.c)).  
`CCCryptorGCMOneshotEncrypt`, `CCCryptorGCMOneshotDecrypt` and the streaming `CCCryptorGCMAddIV`, `AddAAD`, `Encrypt`, `Decrypt`, `Final` and `Reset` of a `kCCModeGCM` cryptor (AES-GCM, IV of 12 bytes or more, as the SPI of macOS; a wrong tag gives `-4308` and the plaintext is written anyway) work too.  
Not implemented: CAST, RC2 and Blowfish
(`kCCUnimplemented`), CCM and XTS, `CCCalibratePBKDF`, `CC_MD2`.  
As on macOS, decrypting with padding does
not check the padding bytes, only a last byte between 1 and the block size is removed; `CCCryptorCreateFromData`
allocates the cryptor itself and ignores the memory it gets.

SHA-1 and SHA-256, also those of corecrypto (`ccsha1_di`, `ccsha256_di`, `CCDigest`), use the SHA
extensions of `x86` when the CPU has them ([sha.c](../../src/macho-runtime/libc/crypto/sha.c)).

## Backtraces

`backtrace` walks the frame pointer chain (r7 on 32-bit `ARM`, as Darwin has it) and ends at the first frame
pointer that is zero.  
`backtrace_symbols` and `backtrace_symbols_fd` print the lines of macOS 26 (`0   prog
0x0000000100003f40 main + 32`, with the symbol from `dladdr`).  
A static program has no image list, so
`dladdr` fails there and every line shows `???`; a program that links libSystem dynamically gets the names.  
The last
frame is the `start` function of the runtime's startup code, where macOS shows `start` in dyld.  
Test: [backtrace.c](../../tests/selftest/backtrace.c), 64-bit only (32-bit lines have 8 hex digits).
