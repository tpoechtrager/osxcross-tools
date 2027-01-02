# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# bzip2 1.0.8 (libbz2 only) as libbz2.1.0.
opt_fetch bzip2-1.0.8.tar.gz ab5a03176ee106d3f0fa90e381da478ddae405918153cca248e682cd0c4a2269 \
  https://sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz
opt_license bzip2 "$OPT_SRC/LICENSE"
mkdir -p "$OPTB/bz2"
for f in blocksort huffman crctable randtable compress decompress bzlib; do
  par clang $CF -w -D_FILE_OFFSET_BITS=64 -c "$OPT_SRC/$f.c" -o "$OPTB/bz2/$f.o"
done
wait_jobs
opt_dylib libbz2.1.0.dylib 1.0.8 1 "$OPTB"/bz2/*.o
opt_alias libbz2.1.0.dylib libbz2.dylib libbz2.1.0.8.dylib libbz2.1.dylib
