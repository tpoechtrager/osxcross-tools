/* The compression functions of SHA-1 and SHA-256, for CommonCrypto and corecrypto. NBLOCKS blocks of 64 bytes at DATA
   go into STATE, which holds 5 or 8 words. */
#ifndef EMU_CRYPTO_SHA_H
#define EMU_CRYPTO_SHA_H

#include <stddef.h>

__attribute__((visibility("hidden"))) void emu_sha1_compress(void* state, size_t nblocks, const void* data);
__attribute__((visibility("hidden"))) void emu_sha256_compress(void* state, size_t nblocks, const void* data);

#endif
