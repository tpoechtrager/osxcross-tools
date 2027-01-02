/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The compression functions of SHA-1 and SHA-256, for CommonCrypto and corecrypto. NBLOCKS blocks of 64 bytes at DATA
   go into STATE, which holds 5 or 8 words. */
#ifndef MRUN_CRYPTO_SHA_H
#define MRUN_CRYPTO_SHA_H

#include <stddef.h>

__attribute__((visibility("hidden"))) void mrun_sha1_compress(void* state, size_t nblocks, const void* data);
__attribute__((visibility("hidden"))) void mrun_sha256_compress(void* state, size_t nblocks, const void* data);

#endif
