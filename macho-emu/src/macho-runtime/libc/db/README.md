# Berkeley DB 1.85

`dbopen` (btree, hash, recno) and `ndbm` (`dbm_*`), from FreeBSD 14.3.0 `lib/libc/db`. 3-clause BSD license in the
files. The interface is that of the SDK's `<db.h>`, `<mpool.h>` and `<ndbm.h>`; the files are compiled
with `shim/` on the include path and `shim/compat.h` included. `include/` holds FreeBSD's `db.h`, `mpool.h` and
`ndbm.h`, whose public structures are those of the SDK; in `ndbm.h` `datum.dsize` is a `size_t` as on Darwin.
