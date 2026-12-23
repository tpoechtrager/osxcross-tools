# License

Copyright (C) 2026 Thomas Pöchtrager

- macho-run is under the GNU General Public License, version 2 or later ([COPYING](../../COPYING)).  
  The `macho-run` executable links Unicorn (GPLv2) or loads it at run time.
- The runtime in [src/macho-runtime/](../../src/macho-runtime/), which programs link, is under the
  MIT license ([LICENSE](../../src/macho-runtime/LICENSE)).  
  It includes musl's math library (MIT, `src/macho-runtime/libc/libm/COPYRIGHT-musl`), the TRE regular
  expression library of Ville Laurikari as changed by musl (2-clause BSD license in the files of
  `src/macho-runtime/libc/regex/musl/`, `src/macho-runtime/libc/regex/COPYRIGHT-musl`), the Berkeley DB of
  FreeBSD (3-clause BSD license in the files of `src/macho-runtime/libc/db/`), files of
  FreeBSD and NetBSD (public domain and BSD licenses in the files of `src/macho-runtime/libc/bsd/`, see its
  [README.md](../../src/macho-runtime/libc/bsd/README.md)), the DES
  `crypt` of FreeBSD (3-clause BSD license in `src/macho-runtime/libc/crypto/crypt-des.c`), `daemon` and `getsubopt`
  of FreeBSD (3-clause BSD license in `libc/process/daemon.c` and `libc/stdlib/getsubopt.c`), `readpassphrase` of OpenBSD
  (ISC license in `libc/io/readpassphrase.c`), `glob` and `fts` of FreeBSD
  (3-clause BSD license in `src/macho-runtime/libc/file/glob.c` and `fts.c`) and
  swift-corelibs-libdispatch (Apache License 2.0 with the Runtime Library Exception,
  [src/macho-runtime/dispatch/libdispatch/LICENSE](../../src/macho-runtime/dispatch/libdispatch/LICENSE)).
- The locale data in `libc/locale/locale-data.h` come from the locale sources of FreeBSD (BSD license) and from
  CLDR (Unicode License V3); the file has both notices.
- The mapping tables of `iconv` in `libc/locale/iconv-tables.h` come from the mapping files of FreeBSD (BSD
  licenses, Unicode License V3), from mapping files of Unicode (Unicode License V3), from musl (MIT) and
  from the WHATWG Encoding Standard (BSD 3-Clause License); the file has the notices.
- The class tables of the Asian code sets in `libc/locale/cjk-data.h` come from the `mklocale` sources of FreeBSD 10.4
  (BSD licenses) and, for `SJIS`, from Unicode data (Unicode License V3); the file has the notices.
- CoreFoundation is built from swift-corelibs-foundation, Copyright Apple Inc. and the Swift project
  authors, under the Apache License 2.0 with the Runtime Library Exception
  ([LICENSE-swift-corelibs-foundation](../../src/macho-runtime/corefoundation/LICENSE-swift-corelibs-foundation)).  
  The prototypes in `corefoundation/icu-stubs.c` come from the headers of swift-foundation-icu
  ([LICENSE-swift-foundation-icu](../../src/macho-runtime/corefoundation/LICENSE-swift-foundation-icu)).

I designed macho-run and reviewed the results.  
Most of the code was written by AI models (Claude, Codex).
