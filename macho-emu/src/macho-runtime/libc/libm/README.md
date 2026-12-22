# libm of the runtime

`musl/` holds the math and complex functions of musl 1.2.6 (MIT license, `COPYRIGHT-musl`; several files
carry the notices of FreeBSD's msun, OpenBSD and ARM's optimized routines). `build.sh` compiles every file into
its own object with `-ffp-model=strict` and `-include shim/libm-defs.h`.

Changes to musl's files:

- Not taken: `finite`, `significand` (not in Darwin), `sincos*` (GNU), `__fpclassify*` and `__signbit*` (darwin.c
  has Darwin's names), `exp10l`, and the float variants of the Bessel functions (`j0f`, `j1f`, `jnf`), which Darwin
  does not have.
- `musl/aarch64/` and `musl/x86_64/` are musl's architecture files that are C with inline assembly. They replace
  the generic file of the same name (aarch64 and arm64_32; x86_64). musl's `.s` files for x86_64 are not used:
  the generic C code does the same.
- `frexp.c`, `frexpf.c`, `frexpl.c` set `*e` to 0 for infinities and NaNs, as FreeBSD and glibc do.
- `creal*.c`, `cimag*.c` use `__real__` and `__imag__`: musl's `complex.h` defines `creal` as a macro, the SDK's
  declares a function.
- `exp10.c` is replaced by `__exp10` in darwin.c, which is more accurate (musl's is off by 3 ulps).

`shim/` stands in for musl's internal headers: `libm-defs.h` (`hidden`, `weak_alias` as nothing because Mach-O has
no aliases, `signgam`), `endian.h`, `atomic.h` (`a_clz_64`), `features.h` and `fp_arch.h` (empty).

`darwin.c` and `fenv.c` are the runtime's own: the Darwin functions that musl does not have, and `<fenv.h>` for
arm64, 32-bit ARM and x86_64 (the SDK's `fenv_t` and constants).
