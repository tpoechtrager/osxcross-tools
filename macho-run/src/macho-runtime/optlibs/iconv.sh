# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

# libiconv.2 and libcharset.1: the iconv of the runtime's libc (libc/locale/iconv.c, the same encodings) with the other functions of Apple's
# libiconv (libiconv.c here). No third party code.
run clang $CF -ffreestanding -fno-builtin -I"$B/src/macho-runtime/libc/locale" -c "$OPTD/libiconv.c" -o "$OPTB/libiconv.o"
opt_dylib libiconv.2.dylib 7 7 "$OPTB/libiconv.o"
opt_alias libiconv.2.dylib libiconv.dylib libcharset.1.dylib libcharset.dylib
