# BSD files of the C library

Files taken from other C libraries. Each has its license notice; the files are compiled with `shim/` on the
include path and `shim/compat.h` included.

| File | Origin | License | Changes |
|------|--------|---------|---------|
| `a64l.c`, `l64a.c` | NetBSD, as in FreeBSD 14.3.0 `lib/libc/stdlib` | public domain | `l64a_r` is static |
| `strfmon.c` | FreeBSD 14.3.0 `lib/libc/stdlib` | BSD, 2 clauses | none |
| `vis.c`, `unvis.c` | NetBSD, as in FreeBSD 14.3.0 `contrib/libc-vis` | BSD, 2 and 3 clauses | none |
| `fmtcheck.c` | NetBSD (branch netbsd-10) `lib/libc/gen` | BSD, 2 clauses | none |

`fparseln` is not taken from them: the BSD file has a license with an advertising clause.
