# BSD files of the C library

Files taken from other C libraries. Each has its license notice; the files are compiled with `shim/` on the
include path and `shim/compat.h` included.

| File | Origin | License | Changes |
|------|--------|---------|---------|
| `a64l.c`, `l64a.c` | NetBSD, as in FreeBSD 14.3.0 `lib/libc/stdlib` | public domain | `l64a_r` is static |
| `strfmon.c` | FreeBSD 14.3.0 `lib/libc/stdlib` | BSD, 2 clauses | a thousands separator of several bytes is cut to the first, as on macOS 26 |
| `vis.c`, `unvis.c` | NetBSD, as in FreeBSD 14.3.0 `contrib/libc-vis` | BSD, 2 and 3 clauses | `VIS_NOLOCALE` classifies like the C locale |
| `fmtcheck.c` | NetBSD (branch netbsd-10) `lib/libc/gen` | BSD, 2 clauses | none |
| `lsearch.c` | NetBSD (netbsd-10) `lib/libc/stdlib` | BSD, 3 clauses | none |
| `insque.c`, `remque.c` | FreeBSD 14.3.0 `lib/libc/stdlib` | permissive, in the files | none |
| `rb.c`, `rbtree.h` | NetBSD (netbsd-10) `common/lib/libc/gen`, `sys/sys` | BSD, 2 clauses | iteration from NULL as in the SDK's `<sys/rbtree.h>`, `rb_tree_count` |
| `radixsort.c` | FreeBSD 14.3.0 `lib/libc/stdlib` | BSD, 3 clauses | none |
| `setmode.c`, `getbsize.c` | FreeBSD 14.3.0 `lib/libc/gen` | BSD, 3 clauses | none |
| `strtofflags.c` | FreeBSD 14.3.0 `lib/libc/gen` | BSD, 3 clauses | flags that Darwin lacks are left out, `restricted`, `compressed`, `datavault` and `dataless` added, `uhidden` removed, order of macOS 26 |
| `getcap.c` | FreeBSD 14.3.0 `lib/libc/gen` | BSD, 3 clauses | none; `shim/db.h` has no Berkeley DB, so `<file>.db` is not read |
| `inet_lnaof.c`, `inet_makeaddr.c`, `inet_netof.c`, `inet_network.c` | FreeBSD 14.3.0 `lib/libc/inet` | BSD, 3 clauses | none; `shim/port_before.h` drops the weak aliases |
| `inet_net_ntop.c`, `inet_net_pton.c` | ISC, as in FreeBSD 14.3.0 `lib/libc/inet` | ISC | none |
| `ip6opt.c` | KAME, as in FreeBSD 14.3.0 `lib/libc/net` | BSD, 3 clauses | none; compiled with the RFC 2292 values of the SDK |
| `rthdr.c` | KAME, as in FreeBSD 14.3.0 `lib/libc/net` | BSD, 3 clauses | the `inet6_rthdr_*` of RFC 2292 removed; the addresses are found by the size of the header, not of `struct ip6_rthdr0` |

`fparseln` and `hsearch` are the runtime's own: the BSD files of `fparseln` and of the older `hcreate` have a
license with an advertising clause.
