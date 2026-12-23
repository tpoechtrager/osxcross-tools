// Call::Dyld: dlopen and friends of the runtime (macho-runtime/dyld/dlfcn.c), done by the DynLoader of the
// program (macho/dlfcn.cpp).
#include "core/machine.h"

namespace {
// The request is an array of words of the guest's pointer size: 0 the operation, 1 to 3 its
// arguments, 4 the result, 5 and 6 a buffer for the error message and its size, 7 and 8 a buffer for
// entries of 5 words and their number, 9 the number of entries the loader has (it writes at most the
// number of 8). Sym sets the last one to 1 when the symbol is code: an arm64e program gets a signed pointer to it.
enum Word { Op, Arg1, Arg2, Arg3, Result, ErrBuf, ErrSize, Entries, EntryCap, EntryCount };
enum Op : uint64_t { Open = 1, Sym = 2, Close = 3, Unload = 4, Addr = 5, Preflight = 6 };
} // namespace

// Returns 0, -1 when the operation failed (the error message is in the buffer) or -2 when the
// program has no dyld (a static program).
void Syscalls::sysDyld(uint64_t req) {
  Memory& m = machine.mem();
  DynLoader* dl = machine.dyld.get();
  const int w = machine.arch().ws;
  auto word = [&](Word i) {
    uint64_t v = m.readWord(req + (uint64_t)w * i, w);
    return w == 4 ? (uint64_t)(int64_t)(int32_t)v : v; // RTLD_DEFAULT and the like are negative
  };
  auto set = [&](Word i, uint64_t v) { m.writeWord(req + (uint64_t)w * i, v, w); };

  if (!dl) {
    machine.setRet(-2);
    return;
  }

  std::string err;
  std::vector<std::array<uint64_t, 5>> entries;
  uint64_t result = 0;
  bool ok = true, code = false;

  const bool sharedMemory = machine.cpu().isVforkChild(); // the images are the parent's
  const char* const notShared = "not possible in the child of vfork before exec";

  switch (word(Op)) {
    case Open:
      if (sharedMemory) {
        err = notShared;
        ok = false;
        break;
      }

      result = dl->dlopen(m.cstring(word(Arg1)), word(Arg2), word(Arg3), entries, err);
      ok = result != 0;
      break;

    case Preflight:
      ok = dl->dlopen(m.cstring(word(Arg1)), word(Arg2), word(Arg3), entries, err, true) != 0;
      break;

    case Sym:
      result = dl->dlsym(word(Arg1), m.cstring(word(Arg2)), word(Arg3), err);
      ok = err.empty();
      code = ok && machine.arm64e() && dl->isCode(result);
      break;

    case Close:
      if (sharedMemory) {
        err = notShared;
        ok = false;
        break;
      }

      ok = dl->dlclose(word(Arg1), entries, err);
      break;

    case Unload:
      if (!sharedMemory) {
        dl->unloadPending();
      }

      break;

    case Addr: {
      uint64_t out[4];
      ok = dl->dladdr(m.stripPointer(word(Arg1)), out);

      if (ok) {
        entries.push_back({{out[0], out[1], out[2], out[3], 0}});
      }

      break;
    }

    default:
      machine.setRet(-2);
      return;
  }

  set(Result, result);
  uint64_t cap = word(EntryCap), buf = word(Entries);

  for (size_t i = 0; i < entries.size() && i < cap; i++) {
    for (int j = 0; j < 5; j++) {
      m.writeWord(buf + (uint64_t)w * (5 * i + j), entries[i][j], w);
    }
  }

  set(EntryCount, code ? 1 : entries.size());

  if (!err.empty() && word(ErrSize)) {
    std::string e = err.substr(0, word(ErrSize) - 1);
    m.mustWrite(word(ErrBuf), e.c_str(), e.size() + 1);
  }

  machine.setRet(ok ? 0 : -1);

  if (machine.gdb && (word(Op) == Open || word(Op) == Unload)) {
    machine.gdb->imagesChanged();
  }
}
