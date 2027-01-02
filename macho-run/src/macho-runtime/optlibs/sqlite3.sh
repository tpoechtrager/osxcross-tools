# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# SQLite 3.55.0 (the amalgamation) as libsqlite3, with the options that give the functions of the SDK's stub. The
# locking styles of macOS (flock, AFP, proxy files) are off: they need functions that the runtime does not have.
opt_fetch sqlite-autoconf-3550000.tar.gz 1d9c4569215c99f8e8e1c4a8aa405a89105de45bb1ce010a6bfba9dfa74049e8 \
  https://sqlite.org/2026/sqlite-autoconf-3550000.tar.gz
# SQLite has no license file: the first comment of sqlite3.h says that it is in the public domain.
sed -n '1,/\*\//p' "$OPT_SRC/sqlite3.h" >"$OPTB/sqlite3-public-domain"
opt_license sqlite "$OPTB/sqlite3-public-domain"
run clang $CF -w -DSQLITE_THREADSAFE=1 -DSQLITE_ENABLE_LOCKING_STYLE=0 -DSQLITE_WITHOUT_ZONEMALLOC \
  -DSQLITE_ENABLE_COLUMN_METADATA -DSQLITE_ENABLE_FTS3 -DSQLITE_ENABLE_FTS3_PARENTHESIS -DSQLITE_ENABLE_FTS4 \
  -DSQLITE_ENABLE_FTS5 -DSQLITE_ENABLE_RTREE -DSQLITE_ENABLE_SNAPSHOT -DSQLITE_ENABLE_STMT_SCANSTATUS \
  -DSQLITE_ENABLE_UNLOCK_NOTIFY -DSQLITE_ENABLE_LOAD_EXTENSION -DHAVE_USLEEP=1 -c "$OPT_SRC/sqlite3.c" \
  -o "$OPTB/sqlite3.o"
opt_dylib libsqlite3.dylib 3.43.2 1.0.0 "$OPTB/sqlite3.o"
opt_alias libsqlite3.dylib libsqlite3.0.dylib
