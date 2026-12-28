// The protocol between the bridge (bridge.c, a Mach-O libLTO.dylib) and the helper (helper.cpp, a program of the host).
// Both run on one machine, so numbers are in the byte order of the host.
//
// A message is a header and SIZE bytes. A reply has the operation of its request; its status is 0, or 1 with the error
// message as the only content. Bitcode and objects do not go through the socket: the helper creates a memory file and
// passes its descriptor with a reply. Only the helper passes descriptors.
#pragma once
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

#ifdef __APPLE__
#define LTO_NOSIGNAL 0x80000 // MSG_NOSIGNAL, not in older SDKs
#else
#define LTO_NOSIGNAL MSG_NOSIGNAL
#endif

enum {
  LTO_SOCKET_FD = 3, // the first connection, in the helper
};

// Darwin refuses to transfer more than INT_MAX bytes at once.
#define LTO_CHUNK ((size_t)1 << 30)

enum LtoOp {
  // The first connection carries only these. The helper sends OpHello without a request, and it ends when this
  // connection is closed, also in the middle of a call on another connection.
  OpHello = 1,
  OpConnect, // -> descriptor of a new connection; one per call that runs at the same time

  // Sent by the helper during a call; the bridge answers with an empty OpDiagnostic.
  OpDiagnostic, // severity, text

  // The contents of the next OpHasObjcCategory, OpIsObject, OpModuleCreate or OpThinAddModule of the same connection.
  OpBuffer, // size -> descriptor

  OpApiVersion,     // -> number
  OpVersion,        // -> string
  OpRuntimeSymbols, // -> list
  OpHasObjcCategory, // -> number
  OpIsObject,        // target triple or null -> number

  OpModuleCreate, // kind (LtoModuleKind), path, code generator or 0 -> see moduleCreate in bridge.c
  OpModuleDispose, // module

  OpCgCreate, // whether it gets a context of its own
  OpCgDiagnostics, // cg, whether the linker has a handler
  OpCgPreserve,    // cg, list
  OpCgAddModule,   // cg, module
  OpCgPicModel,    // cg, number
  OpCgCpu,         // cg, string
  OpCgOptions,     // cg, list
  OpCgUselists,    // cg, number
  OpCgWriteMerged, // cg, path
  OpCgOptimize,    // cg
  OpCgOptionText,  // cg, string
  OpCgAssembler,   // cg, path
  OpCgSetModule,   // cg, module
  OpCgInternalize, // cg, number
  OpCgDispose,     // cg
  OpCgCompile,     // cg, whether it also optimizes -> size, descriptor

  OpThinCreate,
  OpThinAddModule,    // cg, identifier
  OpThinPreserve,     // cg, list
  OpThinCrossRef,     // cg, list
  OpThinPicModel,     // cg, number
  OpThinCpu,          // cg, string
  OpThinSaveTemps,    // cg, path
  OpThinObjectsDir,   // cg, path
  OpThinCacheDir,     // cg, path
  OpThinCodegenOnly,  // cg, number
  OpThinNoCodegen,    // cg, number
  OpThinCachePruning, // cg, number
  OpThinCacheSize,    // cg, number
  OpThinCacheExpiry,  // cg, number
  OpThinOptions,      // list
  OpThinProcess,      // cg -> number of objects, list of object files
  OpThinObject,       // cg, index -> size, descriptor
  OpThinDispose,      // cg
};

// The function that creates a module. They differ in the context of LLVM.
enum LtoModuleKind { ModuleLocal, ModuleInCodeGen, ModuleGlobal, ModuleGlobalWithPath };

struct LtoHeader {
  uint32_t op;
  uint32_t status;
  uint64_t size;
};

// Contents that are being written.
struct LtoOut {
  char* data;
  size_t size, room;
};

static inline void ltoPut(struct LtoOut* o, const void* p, size_t n) {
  if (o->room - o->size < n) {
    size_t room = (o->size + n) * 2 + 64;
    char* d = (char*)realloc(o->data, room);
    if (!d)
      abort();
    o->data = d;
    o->room = room;
  }
  if (n)
    memcpy(o->data + o->size, p, n);
  o->size += n;
}

static inline void ltoPutNumber(struct LtoOut* o, uint64_t v) { ltoPut(o, &v, sizeof v); }

// A string has its terminating 0 on the wire. A null pointer stays one.
static inline void ltoPutBytes(struct LtoOut* o, const char* s, size_t n) {
  ltoPutNumber(o, s ? n : UINT64_MAX);
  if (s) {
    ltoPut(o, s, n);
    ltoPut(o, "", 1);
  }
}

static inline void ltoPutString(struct LtoOut* o, const char* s) { ltoPutBytes(o, s, s ? strlen(s) : 0); }

// Contents that are being read. Reading behind the end gives zeros and sets BAD.
struct LtoIn {
  const char* p;
  const char* end;
  int bad;
};

static inline uint64_t ltoGetNumber(struct LtoIn* in) {
  uint64_t v = 0;
  if ((size_t)(in->end - in->p) < sizeof v) {
    in->bad = 1;
    return 0;
  }
  memcpy(&v, in->p, sizeof v);
  in->p += sizeof v;
  return v;
}

static inline const char* ltoGetString(struct LtoIn* in, size_t* size) {
  uint64_t n = ltoGetNumber(in);
  const char* s = in->p;
  if (size)
    *size = 0;
  if (n == UINT64_MAX)
    return NULL;
  if (in->bad || n >= (uint64_t)(in->end - in->p) || s[n]) {
    in->bad = 1;
    return NULL;
  }
  in->p += n + 1;
  if (size)
    *size = n;
  return s;
}

// Sends a message, with FD if it is not -1. Returns -1 when the other side is gone.
static inline int ltoSend(int sock, uint32_t op, uint32_t status, const struct LtoOut* o, int fd) {
  struct LtoHeader h = {op, status, o ? o->size : 0};
  size_t done = 0, all = sizeof h + (size_t)h.size;
  while (done < all) {
    struct iovec v[2];
    struct msghdr m;
    union {
      struct cmsghdr align;
      char bytes[CMSG_SPACE(sizeof(int))];
    } c;
    int n = 0;
    memset(&m, 0, sizeof m);
    if (done < sizeof h) {
      v[n].iov_base = (char*)&h + done;
      v[n++].iov_len = sizeof h - done;
    }
    if (h.size) {
      size_t off = done > sizeof h ? done - sizeof h : 0;
      v[n].iov_base = o->data + off;
      v[n++].iov_len = (size_t)h.size - off < LTO_CHUNK ? (size_t)h.size - off : LTO_CHUNK;
    }
    m.msg_iov = v;
    m.msg_iovlen = n;
    if (fd != -1 && done == 0) {
      memset(&c, 0, sizeof c);
      m.msg_control = c.bytes;
      m.msg_controllen = CMSG_LEN(sizeof fd);
      struct cmsghdr* cm = CMSG_FIRSTHDR(&m);
      cm->cmsg_len = CMSG_LEN(sizeof fd);
      cm->cmsg_level = SOL_SOCKET;
      cm->cmsg_type = SCM_RIGHTS;
      memcpy(CMSG_DATA(cm), &fd, sizeof fd);
    }
    ssize_t r = sendmsg(sock, &m, LTO_NOSIGNAL);
    if (r < 0 && errno == EINTR)
      continue;
    if (r <= 0)
      return -1;
    done += (size_t)r;
  }
  return 0;
}

// Receives a message. *DATA is allocated with malloc, *FD is -1 without a descriptor. Returns -1 at the end of the
// connection.
static inline int ltoReceive(int sock, struct LtoHeader* h, char** data, int* fd) {
  size_t done = 0;
  *data = NULL;
  *fd = -1;
  while (done < sizeof *h) {
    struct iovec v = {(char*)h + done, sizeof *h - done};
    struct msghdr m;
    union {
      struct cmsghdr align;
      char bytes[CMSG_SPACE(sizeof(int))];
    } c;
    memset(&m, 0, sizeof m);
    m.msg_iov = &v;
    m.msg_iovlen = 1;
    m.msg_control = c.bytes;
    m.msg_controllen = sizeof c.bytes;
    ssize_t r = recvmsg(sock, &m, 0);
    if (r < 0 && errno == EINTR)
      continue;
    if (r <= 0)
      goto lost;
    struct cmsghdr* cm = CMSG_FIRSTHDR(&m);
    if (cm && cm->cmsg_level == SOL_SOCKET && cm->cmsg_type == SCM_RIGHTS)
      memcpy(fd, CMSG_DATA(cm), sizeof *fd);
    done += (size_t)r;
  }
  if (h->size >= SIZE_MAX || !(*data = (char*)malloc((size_t)h->size + 1)))
    goto lost;
  for (done = 0; done < h->size;) {
    size_t n = (size_t)h->size - done;
    ssize_t r = recv(sock, *data + done, n < LTO_CHUNK ? n : LTO_CHUNK, 0);
    if (r < 0 && errno == EINTR)
      continue;
    if (r <= 0)
      goto lost;
    done += (size_t)r;
  }
  return 0;
lost:
  free(*data);
  *data = NULL;
  if (*fd != -1)
    close(*fd);
  *fd = -1;
  return -1;
}

// Writes a memory file. A failure is only possible when the memory of the host is used up.
static inline int ltoWriteAll(int fd, const void* data, size_t size) {
  const char* p = (const char*)data;
  while (size) {
    size_t n = size < LTO_CHUNK ? size : LTO_CHUNK;
    ssize_t r = write(fd, p, n);
    if (r < 0 && errno == EINTR)
      continue;
    if (r <= 0)
      return -1;
    p += r;
    size -= (size_t)r;
  }
  return 0;
}
