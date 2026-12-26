// The part of libcompression's header that NSData uses; older SDKs have no compression.h. There is no library:
// compat-foundation.m has the two functions, which fail.
#ifndef MRUN_COMPRESSION_H
#define MRUN_COMPRESSION_H
#include <stddef.h>
#include <stdint.h>

typedef enum {
  COMPRESSION_LZ4 = 0x100,
  COMPRESSION_ZLIB = 0x205,
  COMPRESSION_LZMA = 0x306,
  COMPRESSION_LZFSE = 0x801,
} compression_algorithm;

size_t compression_encode_buffer(uint8_t* dst, size_t dstSize, const uint8_t* src, size_t srcSize, void* scratch,
                                 compression_algorithm algorithm);
size_t compression_decode_buffer(uint8_t* dst, size_t dstSize, const uint8_t* src, size_t srcSize, void* scratch,
                                 compression_algorithm algorithm);
#endif
