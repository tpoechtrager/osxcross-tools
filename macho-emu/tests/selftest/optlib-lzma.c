// A program that links /usr/lib/liblzma.5.dylib (OPTLIBS=lzma): the one-call encoder and decoder and a stream with
// worker threads. The SDKs have no lzma.h: the declarations are those of liblzma's API. The exit code is the number of
// the first failed check.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct {
  const uint8_t* next_in;
  size_t avail_in;
  uint64_t total_in;
  uint8_t* next_out;
  size_t avail_out;
  uint64_t total_out;
  const void* allocator;
  void* internal;
  void* reserved_ptr[4];
  uint64_t seek_pos, reserved_int2;
  size_t reserved_int3, reserved_int4;
  int reserved_enum1, reserved_enum2;
} lzma_stream;
typedef struct {
  uint32_t flags, threads;
  uint64_t block_size;
  uint32_t timeout, preset;
  const void* filters;
  int check;
  int reserved_enum1, reserved_enum2, reserved_enum3;
  uint32_t reserved_int1, reserved_int2, reserved_int3, reserved_int4;
  uint64_t memlimit_threading, memlimit_stop, reserved_int7, reserved_int8;
  void* reserved_ptr[4];
} lzma_mt;
extern int lzma_easy_buffer_encode(uint32_t, int, const void*, const uint8_t*, size_t, uint8_t*, size_t*, size_t);
extern int lzma_stream_buffer_decode(uint64_t*, uint32_t, const void*, const uint8_t*, size_t*, size_t, uint8_t*,
                                     size_t*, size_t);
extern int lzma_stream_encoder_mt(lzma_stream*, const lzma_mt*);
extern int lzma_code(lzma_stream*, int);
extern void lzma_end(lzma_stream*);
extern const char* lzma_version_string(void);
enum { LZMA_OK = 0, LZMA_STREAM_END = 1, LZMA_RUN = 0, LZMA_FINISH = 3, LZMA_CHECK_CRC64 = 4 };

static int n;
#define CHECK(c)   \
  do {             \
    n++;           \
    if (!(c))      \
      return n;    \
  } while (0)

static uint8_t text[400000], packed[420000], back[400000];

static int decodes_to_text(size_t plen) {
  uint64_t limit = UINT64_MAX;
  size_t in = 0, out = 0;

  memset(back, 0, sizeof back);
  return lzma_stream_buffer_decode(&limit, 0, 0, packed, &in, plen, back, &out, sizeof back) == LZMA_OK &&
         out == sizeof text && !memcmp(back, text, out);
}

int main(void) {
  for (size_t i = 0; i < sizeof text; i++)
    text[i] = "the quick brown fox jumps over the lazy dog "[(i + i / 1000) % 44];
  CHECK(!strncmp(lzma_version_string(), "5.", 2));
  size_t plen = 0;
  CHECK(lzma_easy_buffer_encode(6, LZMA_CHECK_CRC64, 0, text, sizeof text, packed, &plen, sizeof packed) == LZMA_OK);
  CHECK(plen < 4000 && decodes_to_text(plen));

#ifndef NO_MT // the stubs of some old SDKs lack the threaded encoder
  lzma_stream s = {0};
  lzma_mt mt = {.threads = 3, .block_size = 100000, .preset = 3, .check = LZMA_CHECK_CRC64};
  CHECK(lzma_stream_encoder_mt(&s, &mt) == LZMA_OK);
  s.next_in = text;
  s.avail_in = sizeof text;
  s.next_out = packed;
  s.avail_out = sizeof packed;
  int r;
  while ((r = lzma_code(&s, LZMA_FINISH)) == LZMA_OK) {
  }
  plen = sizeof packed - s.avail_out;
  lzma_end(&s);
  CHECK(r == LZMA_STREAM_END && decodes_to_text(plen));
#endif
  return 0;
}
