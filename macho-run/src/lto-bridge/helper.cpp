// lto-helper: loads the libLTO.so named by MACHO_RUN_LIBLTO and runs the calls that bridge.c sends. The bridge starts it.
// The main thread only gives out connections and waits for the end of the bridge; each connection has a thread.
#include "protocol.h"
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <list>
#include <map>
#include <mutex>
#include <pthread.h>
#include <signal.h>
#include <string>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <vector>

namespace {

typedef void* Handle;
struct ObjectBuffer {
  const char* data;
  size_t size;
};
typedef void (*DiagnosticHandler)(int severity, const char* text, void* context);

// The functions of libLTO, declared from the documentation of its C interface.
#define FUNCTIONS(F)                                                                                    \
  F(unsigned, lto_api_version, ())                                                                      \
  F(const char*, lto_get_version, ())                                                                   \
  F(const char*, lto_get_error_message, ())                                                             \
  F(bool, lto_module_has_objc_category, (const void*, size_t))                                          \
  F(Handle, lto_module_create_in_local_context, (const void*, size_t, const char*))                     \
  F(Handle, lto_module_create_in_codegen_context, (const void*, size_t, const char*, Handle))           \
  F(Handle, lto_module_create_from_memory, (const void*, size_t))                                       \
  F(Handle, lto_module_create_from_memory_with_path, (const void*, size_t, const char*))                \
  F(bool, lto_module_is_object_file_in_memory, (const void*, size_t))                                   \
  F(bool, lto_module_is_object_file_in_memory_for_target, (const void*, size_t, const char*))           \
  F(void, lto_module_dispose, (Handle))                                                                 \
  F(const char*, lto_module_get_target_triple, (Handle))                                                \
  F(bool, lto_module_is_thinlto, (Handle))                                                              \
  F(unsigned, lto_module_get_num_symbols, (Handle))                                                     \
  F(const char*, lto_module_get_symbol_name, (Handle, unsigned))                                        \
  F(int, lto_module_get_symbol_attribute, (Handle, unsigned))                                           \
  F(Handle, lto_codegen_create_in_local_context, ())                                                    \
  F(Handle, lto_codegen_create, ())                                                                     \
  F(void, lto_codegen_dispose, (Handle))                                                                \
  F(void, lto_codegen_debug_options, (Handle, const char*))                                             \
  F(void, lto_codegen_set_assembler_path, (Handle, const char*))                                        \
  F(void, lto_codegen_set_module, (Handle, Handle))                                                     \
  F(void, lto_codegen_set_should_internalize, (Handle, bool))                                           \
  F(const void*, lto_codegen_compile, (Handle, size_t*))                                                \
  F(void, lto_codegen_set_diagnostic_handler, (Handle, DiagnosticHandler, void*))                       \
  F(void, lto_codegen_add_must_preserve_symbol, (Handle, const char*))                                  \
  F(bool, lto_codegen_add_module, (Handle, Handle))                                                     \
  F(bool, lto_codegen_set_pic_model, (Handle, int))                                                     \
  F(void, lto_codegen_set_cpu, (Handle, const char*))                                                   \
  F(void, lto_codegen_set_should_embed_uselists, (Handle, bool))                                        \
  F(bool, lto_codegen_write_merged_modules, (Handle, const char*))                                      \
  F(bool, lto_codegen_optimize, (Handle))                                                               \
  F(const void*, lto_codegen_compile_optimized, (Handle, size_t*))                                      \
  F(Handle, thinlto_create_codegen, ())                                                                 \
  F(void, thinlto_codegen_dispose, (Handle))                                                            \
  F(void, thinlto_codegen_add_module, (Handle, const char*, const char*, int))                          \
  F(void, thinlto_codegen_add_must_preserve_symbol, (Handle, const char*, int))                         \
  F(void, thinlto_codegen_add_cross_referenced_symbol, (Handle, const char*, int))                      \
  F(bool, thinlto_codegen_set_pic_model, (Handle, int))                                                 \
  F(void, thinlto_codegen_set_cpu, (Handle, const char*))                                               \
  F(void, thinlto_codegen_set_savetemps_dir, (Handle, const char*))                                     \
  F(void, thinlto_set_generated_objects_dir, (Handle, const char*))                                     \
  F(void, thinlto_codegen_set_cache_dir, (Handle, const char*))                                         \
  F(void, thinlto_codegen_set_codegen_only, (Handle, bool))                                             \
  F(void, thinlto_codegen_disable_codegen, (Handle, bool))                                              \
  F(void, thinlto_codegen_set_cache_pruning_interval, (Handle, int))                                    \
  F(void, thinlto_codegen_set_final_cache_size_relative_to_available_space, (Handle, unsigned))         \
  F(void, thinlto_codegen_set_cache_entry_expiration, (Handle, unsigned))                               \
  F(void, thinlto_debug_options, (const char* const*, int))                                             \
  F(void, thinlto_codegen_process, (Handle))                                                            \
  F(unsigned, thinlto_module_get_num_objects, (Handle))                                                 \
  F(ObjectBuffer, thinlto_module_get_object, (Handle, unsigned))                                        \
  F(unsigned, thinlto_module_get_num_object_files, (Handle))                                            \
  F(const char*, thinlto_module_get_object_file, (Handle, unsigned))

// Functions that LLVM 5 does not have, with the version that added them. Without the list of runtime symbols and those
// that inline assembly refers to, the linker gets none; the other two have a replacement below.
#define OPTIONAL_FUNCTIONS(F)                                                          \
  F(const char* const*, lto_runtime_lib_symbols_list, (size_t*))                /* 10 */ \
  F(void, lto_codegen_debug_options_array, (Handle, const char* const*, int))   /* 10 */ \
  F(bool, lto_module_get_macho_cputype, (Handle, unsigned*, unsigned*))         /* 11 */ \
  F(unsigned, lto_module_get_num_asm_undef_symbols, (Handle))                   /* 21 */ \
  F(const char*, lto_module_get_asm_undef_symbol_name, (Handle, unsigned))

#define DECLARE(result, name, arguments) result(*name) arguments;
FUNCTIONS(DECLARE)
OPTIONAL_FUNCTIONS(DECLARE)
#undef DECLARE

// Returns an error message, or an empty string.
std::string loadLibrary() {
  const char* path = getenv("MACHO_RUN_LIBLTO");
  if (!path || !*path)
    return "MACHO_RUN_LIBLTO is not set. It names the libLTO.so of the Clang that wrote the bitcode, "
           "such as /usr/lib/llvm-23/lib/libLTO.so";
  void* lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
  if (!lib)
    return std::string("MACHO_RUN_LIBLTO: ") + dlerror();
#define LOAD(result, name, arguments)          \
  if (!(name = (decltype(name))dlsym(lib, #name))) \
    return std::string("MACHO_RUN_LIBLTO: ") + path + " has no " #name;
  FUNCTIONS(LOAD)
#undef LOAD
#define LOAD(result, name, arguments) name = (decltype(name))dlsym(lib, #name);
  OPTIONAL_FUNCTIONS(LOAD)
#undef LOAD
  // The first call that needs the targets of LLVM registers them, without a lock. Two of them at the same time could
  // make the list of targets a circle, and both would never return.
  lto_codegen_dispose(lto_codegen_create());
  return "";
}

// The Mach-O CPU type and subtype of a target triple. Returns false for another object format.
bool cpuTypeOf(const std::string& triple, unsigned& cpu, unsigned& subtype) {
  static const struct {
    const char* arch;
    unsigned cpu, subtype;
  } types[] = {
      {"x86_64", 0x1000007, 3}, {"x86_64h", 0x1000007, 8}, {"i386", 7, 3}, {"i486", 7, 3},
      {"i586", 7, 3}, {"i686", 7, 3}, {"arm64", 0x100000c, 0}, {"aarch64", 0x100000c, 0},
      {"arm64e", 0x100000c, 2}, {"arm64_32", 0x200000c, 1}, {"armv6", 12, 6}, {"thumbv6", 12, 6},
      {"armv6k", 12, 6}, {"thumbv6k", 12, 6}, {"armv7", 12, 9}, {"thumbv7", 12, 9},
      {"armv7s", 12, 11}, {"thumbv7s", 12, 11}, {"armv7k", 12, 12}, {"thumbv7k", 12, 12},
  };
  const size_t dash = triple.find('-');
  if (triple.compare(dash == std::string::npos ? triple.size() : dash, 7, "-apple-"))
    return false;
  for (auto& t : types) {
    if (!triple.compare(0, dash, t.arch)) {
      cpu = t.cpu;
      subtype = t.subtype;
      return true;
    }
  }
  return false;
}

// lto_codegen_debug_options_array(), before LLVM 10 with the function that splits a text at the spaces.
void setOptions(Handle cg, const std::vector<const char*>& options) {
  if (lto_codegen_debug_options_array)
    return lto_codegen_debug_options_array(cg, options.data(), (int)options.size());
  std::string text;
  for (const char* option : options)
    text += (text.empty() ? "" : " ") + std::string(option);
  lto_codegen_debug_options(cg, text.c_str());
}

// Bitcode from the bridge. libLTO does not copy it.
struct Memory {
  void* data = nullptr;
  size_t size = 0;
  void unmap() {
    if (data)
      munmap(data, size ? size : 1);
    data = nullptr;
  }
};

struct Connection {
  int fd;
  Memory buffer; // of the last OpBuffer
  int bufferFd = -1;
};

struct Object {
  uint32_t kind; // the operation that created it
  Handle handle;
  // What libLTO reads from as long as the object lives: bitcode, and the identifiers of ThinLTO modules.
  std::vector<Memory> memory;
  std::list<std::string> identifiers;
  // The code generator: the connection of the call that runs, for its diagnostics.
  std::mutex diagnosticLock;
  Connection* connection = nullptr;
  bool ownContext = false; // a code generator of lto_codegen_create_in_local_context()
};

// libLTO keeps its error message in one global string, which failures in parallel calls mix up. So a failed creation of
// a module is repeated while no other module is created.
pthread_rwlock_t createLock = PTHREAD_RWLOCK_INITIALIZER;

std::mutex objectsLock;
std::map<uint64_t, Object*> objects;
uint64_t lastId;

uint64_t addObject(uint32_t kind, Handle handle, Memory memory = Memory(), bool ownContext = false) {
  Object* o = new Object;
  o->ownContext = ownContext;
  o->kind = kind;
  o->handle = handle;
  o->memory.push_back(memory);
  std::lock_guard<std::mutex> guard(objectsLock);
  objects[++lastId] = o;
  return lastId;
}

[[noreturn]] void protocolError(const char* what) {
  dprintf(2, "lto-helper: %s\n", what);
  _exit(2);
}

Object* findObject(uint32_t kind, uint64_t id) {
  std::lock_guard<std::mutex> guard(objectsLock);
  auto i = objects.find(id);
  if (i == objects.end() || i->second->kind != kind)
    protocolError("unknown handle");
  return i->second;
}

// For an object that libLTO has freed.
void removeObject(uint64_t id, Object* o) {
  for (Memory& m : o->memory)
    m.unmap();
  std::lock_guard<std::mutex> guard(objectsLock);
  objects.erase(id);
  delete o;
}

void onDiagnostic(int severity, const char* text, void* context) {
  Object* o = (Object*)context;
  std::lock_guard<std::mutex> guard(o->diagnosticLock);
  if (!o->connection)
    return;
  LtoOut out = {};
  LtoHeader h;
  char* data;
  int fd;
  ltoPutNumber(&out, (uint64_t)severity);
  ltoPutString(&out, text);
  // The bridge is gone if this fails; the main thread ends the process.
  if (!ltoSend(o->connection->fd, OpDiagnostic, 0, &out, -1) && !ltoReceive(o->connection->fd, &h, &data, &fd))
    free(data);
  free(out.data);
}

struct DiagnosticScope {
  Object* o;
  DiagnosticScope(Object* o, Connection* c) : o(o) { set(c); }
  ~DiagnosticScope() { set(nullptr); }
  void set(Connection* c) {
    if (!o)
      return;
    std::lock_guard<std::mutex> guard(o->diagnosticLock);
    o->connection = c;
  }
};

int memoryFile() { return (int)syscall(SYS_memfd_create, "lto", 1u /* MFD_CLOEXEC */); }

struct List {
  std::vector<const char*> items;
  std::vector<size_t> sizes;
  explicit List(LtoIn& in) {
    for (uint64_t n = ltoGetNumber(&in); n && !in.bad; n--) {
      size_t size;
      items.push_back(ltoGetString(&in, &size));
      sizes.push_back(size);
    }
  }
};

// Runs one request. Returns false with ERROR set if it failed.
bool run(Connection& c, uint32_t op, LtoIn in, LtoOut& out, int& fd, std::string& error) {
  auto fail = [&](const char* text) {
    error = text ? text : ""; // empty when a diagnostic handler got the message
    return false;
  };
  auto failLto = [&] { return fail(lto_get_error_message()); };
  auto takeBuffer = [&] {
    Memory m = c.buffer;
    if (c.bufferFd == -1)
      protocolError("no buffer");
    void* p = mmap(nullptr, m.size ? m.size : 1, PROT_READ, MAP_SHARED, c.bufferFd, 0);
    close(c.bufferFd);
    c.bufferFd = -1;
    if (p == MAP_FAILED)
      protocolError("cannot map a buffer");
    m.data = p;
    return m;
  };
  auto sendObject = [&](const void* data, size_t size) {
    fd = memoryFile();
    if (fd == -1 || ltoWriteAll(fd, data, size))
      return fail("lto-helper cannot store an object in memory");
    ltoPutNumber(&out, size);
    return true;
  };

  switch (op) {
    case OpBuffer:
      c.buffer.size = ltoGetNumber(&in);
      if (c.bufferFd != -1)
        close(c.bufferFd);
      if ((c.bufferFd = memoryFile()) == -1 || (fd = fcntl(c.bufferFd, F_DUPFD_CLOEXEC, 0)) == -1)
        return fail("lto-helper cannot create a memory file");
      return true;
    case OpApiVersion: ltoPutNumber(&out, lto_api_version()); return true;
    case OpVersion: ltoPutString(&out, lto_get_version()); return true;
    case OpRuntimeSymbols: {
      size_t n = 0;
      const char* const* list = lto_runtime_lib_symbols_list ? lto_runtime_lib_symbols_list(&n) : nullptr;
      ltoPutNumber(&out, n);
      for (size_t i = 0; i < n; i++)
        ltoPutString(&out, list[i]);
      return true;
    }
    case OpHasObjcCategory: {
      Memory m = takeBuffer();
      ltoPutNumber(&out, lto_module_has_objc_category(m.data, m.size));
      m.unmap();
      return true;
    }
    case OpIsObject: {
      const char* triple = ltoGetString(&in, nullptr);
      Memory m = takeBuffer();
      ltoPutNumber(&out, triple ? lto_module_is_object_file_in_memory_for_target(m.data, m.size, triple)
                                : lto_module_is_object_file_in_memory(m.data, m.size));
      m.unmap();
      return true;
    }

    case OpModuleCreate: {
      uint64_t kind = ltoGetNumber(&in);
      const char* path = ltoGetString(&in, nullptr);
      uint64_t id = ltoGetNumber(&in);
      Object* cg = id ? findObject(OpCgCreate, id) : nullptr;
      DiagnosticScope scope(cg, &c);
      Memory m = takeBuffer();
      auto create = [&]() -> Handle {
        switch (kind) {
          case ModuleLocal: return lto_module_create_in_local_context(m.data, m.size, path);
          case ModuleInCodeGen:
            return lto_module_create_in_codegen_context(m.data, m.size, path, cg ? cg->handle : nullptr);
          case ModuleGlobal: return lto_module_create_from_memory(m.data, m.size);
          case ModuleGlobalWithPath: return lto_module_create_from_memory_with_path(m.data, m.size, path);
          default: protocolError("unknown kind of module");
        }
      };
      pthread_rwlock_rdlock(&createLock);
      Handle h = create();
      pthread_rwlock_unlock(&createLock);
      if (!h) {
        pthread_rwlock_wrlock(&createLock);
        // Not with a code generator: its diagnostic handler would get the message twice.
        if (!cg)
          h = create();
        if (!h)
          failLto();
        pthread_rwlock_unlock(&createLock);
        if (!h) {
          m.unmap();
          return false;
        }
      }
      ltoPutNumber(&out, addObject(OpModuleCreate, h, m));
      const char* triple = lto_module_get_target_triple(h);
      ltoPutString(&out, triple);
      ltoPutNumber(&out, lto_module_is_thinlto(h));
      unsigned cpu = 0, subtype = 0;
      if (lto_module_get_macho_cputype)
        ltoPutString(&out, lto_module_get_macho_cputype(h, &cpu, &subtype) ? lto_get_error_message() : nullptr);
      else if (cpuTypeOf(triple, cpu, subtype))
        ltoPutString(&out, nullptr);
      else
        ltoPutString(&out, (std::string("Unsupported triple for mach-o cpu type: ") + triple).c_str());
      ltoPutNumber(&out, cpu);
      ltoPutNumber(&out, subtype);
      unsigned n = lto_module_get_num_symbols(h);
      ltoPutNumber(&out, n);
      for (unsigned i = 0; i < n; i++) {
        ltoPutNumber(&out, (uint64_t)lto_module_get_symbol_attribute(h, i));
        ltoPutString(&out, lto_module_get_symbol_name(h, i));
      }
      n = lto_module_get_num_asm_undef_symbols ? lto_module_get_num_asm_undef_symbols(h) : 0;
      ltoPutNumber(&out, n);
      for (unsigned i = 0; i < n; i++)
        ltoPutString(&out, lto_module_get_asm_undef_symbol_name(h, i));
      return true;
    }
    case OpModuleDispose: {
      uint64_t id = ltoGetNumber(&in);
      Object* o = findObject(OpModuleCreate, id);
      lto_module_dispose(o->handle);
      removeObject(id, o);
      return true;
    }

    case OpCgCreate: {
      bool own = ltoGetNumber(&in);
      Handle h = own ? lto_codegen_create_in_local_context() : lto_codegen_create();
      if (!h)
        return failLto();
      ltoPutNumber(&out, addObject(OpCgCreate, h, Memory(), own));
      return true;
    }
    case OpThinCreate: {
      Handle h = thinlto_create_codegen();
      if (!h)
        return failLto();
      ltoPutNumber(&out, addObject(OpThinCreate, h));
      return true;
    }
    case OpThinOptions: {
      List l(in);
      thinlto_debug_options(l.items.data(), (int)l.items.size());
      return true;
    }
  }

  if (op == OpCgDispose) {
    uint64_t id = ltoGetNumber(&in);
    Object* o = findObject(OpCgCreate, id);
    // LLVM destroys the context before the linker that still reads from it. If another thread gets that memory in
    // between, this may never return. So a code generator with its own context stays until the helper ends.
    if (!o->ownContext)
      lto_codegen_dispose(o->handle);
    removeObject(id, o);
    return true;
  }
  if (op == OpThinDispose) {
    uint64_t id = ltoGetNumber(&in);
    Object* o = findObject(OpThinCreate, id);
    thinlto_codegen_dispose(o->handle);
    removeObject(id, o);
    return true;
  }

  if (op >= OpCgDiagnostics && op <= OpCgCompile) {
    Object* o = findObject(OpCgCreate, ltoGetNumber(&in));
    Handle cg = o->handle;
    DiagnosticScope scope(o, &c);
    switch (op) {
      case OpCgDiagnostics: {
        bool on = ltoGetNumber(&in);
        lto_codegen_set_diagnostic_handler(cg, on ? onDiagnostic : nullptr, on ? o : nullptr);
        return true;
      }
      case OpCgPreserve:
        for (const char* s : List(in).items)
          lto_codegen_add_must_preserve_symbol(cg, s);
        return true;
      case OpCgAddModule:
        return !lto_codegen_add_module(cg, findObject(OpModuleCreate, ltoGetNumber(&in))->handle) || failLto();
      case OpCgPicModel: return !lto_codegen_set_pic_model(cg, (int)ltoGetNumber(&in)) || failLto();
      case OpCgCpu: lto_codegen_set_cpu(cg, ltoGetString(&in, nullptr)); return true;
      case OpCgOptions: {
        List l(in);
        setOptions(cg, l.items);
        return true;
      }
      case OpCgOptionText: lto_codegen_debug_options(cg, ltoGetString(&in, nullptr)); return true;
      case OpCgAssembler: lto_codegen_set_assembler_path(cg, ltoGetString(&in, nullptr)); return true;
      case OpCgSetModule: {
        uint64_t id = ltoGetNumber(&in);
        Object* m = findObject(OpModuleCreate, id);
        lto_codegen_set_module(cg, m->handle);
        // The code generator owns the module now, which may still read its bitcode.
        o->memory.insert(o->memory.end(), m->memory.begin(), m->memory.end());
        m->memory.clear();
        removeObject(id, m);
        return true;
      }
      case OpCgInternalize: lto_codegen_set_should_internalize(cg, ltoGetNumber(&in)); return true;
      case OpCgUselists: lto_codegen_set_should_embed_uselists(cg, ltoGetNumber(&in)); return true;
      case OpCgWriteMerged: return !lto_codegen_write_merged_modules(cg, ltoGetString(&in, nullptr)) || failLto();
      case OpCgOptimize: return !lto_codegen_optimize(cg) || failLto();
      case OpCgCompile: {
        size_t size = 0;
        const void* data = ltoGetNumber(&in) ? lto_codegen_compile(cg, &size) : lto_codegen_compile_optimized(cg, &size);
        return data ? sendObject(data, size) : failLto();
      }
    }
  }

  if (op >= OpThinAddModule && op <= OpThinObject) {
    Object* o = findObject(OpThinCreate, ltoGetNumber(&in));
    Handle cg = o->handle;
    switch (op) {
      case OpThinAddModule: {
        const char* id = ltoGetString(&in, nullptr);
        Memory m = takeBuffer();
        o->memory.push_back(m);
        if (m.size > INT32_MAX)
          return fail("a module is too large for ThinLTO");
        o->identifiers.emplace_back(id ? id : "");
        thinlto_codegen_add_module(cg, o->identifiers.back().c_str(), (const char*)m.data, (int)m.size);
        return true;
      }
      case OpThinPreserve:
      case OpThinCrossRef: {
        List l(in);
        for (size_t i = 0; i < l.items.size(); i++) {
          const char* s = l.items[i] ? l.items[i] : "";
          if (op == OpThinPreserve)
            thinlto_codegen_add_must_preserve_symbol(cg, s, (int)l.sizes[i]);
          else
            thinlto_codegen_add_cross_referenced_symbol(cg, s, (int)l.sizes[i]);
        }
        return true;
      }
      case OpThinPicModel: return !thinlto_codegen_set_pic_model(cg, (int)ltoGetNumber(&in)) || failLto();
      case OpThinCpu: thinlto_codegen_set_cpu(cg, ltoGetString(&in, nullptr)); return true;
      case OpThinSaveTemps: thinlto_codegen_set_savetemps_dir(cg, ltoGetString(&in, nullptr)); return true;
      case OpThinObjectsDir: thinlto_set_generated_objects_dir(cg, ltoGetString(&in, nullptr)); return true;
      case OpThinCacheDir: thinlto_codegen_set_cache_dir(cg, ltoGetString(&in, nullptr)); return true;
      case OpThinCodegenOnly: thinlto_codegen_set_codegen_only(cg, ltoGetNumber(&in)); return true;
      case OpThinNoCodegen: thinlto_codegen_disable_codegen(cg, ltoGetNumber(&in)); return true;
      case OpThinCachePruning: thinlto_codegen_set_cache_pruning_interval(cg, (int)ltoGetNumber(&in)); return true;
      case OpThinCacheSize:
        thinlto_codegen_set_final_cache_size_relative_to_available_space(cg, (unsigned)ltoGetNumber(&in));
        return true;
      case OpThinCacheExpiry: thinlto_codegen_set_cache_entry_expiration(cg, (unsigned)ltoGetNumber(&in)); return true;
      case OpThinProcess: {
        thinlto_codegen_process(cg);
        ltoPutNumber(&out, thinlto_module_get_num_objects(cg));
        unsigned n = thinlto_module_get_num_object_files(cg);
        ltoPutNumber(&out, n);
        for (unsigned i = 0; i < n; i++)
          ltoPutString(&out, thinlto_module_get_object_file(cg, i));
        return true;
      }
      case OpThinObject: {
        ObjectBuffer b = thinlto_module_get_object(cg, (unsigned)ltoGetNumber(&in));
        return sendObject(b.data, b.size);
      }
    }
  }
  protocolError("unknown operation");
}

void* serve(void* arg) {
  Connection c;
  c.fd = (int)(intptr_t)arg;
  LtoHeader h;
  char* data;
  int none;
  while (!ltoReceive(c.fd, &h, &data, &none)) {
    LtoOut out = {};
    int fd = -1;
    std::string error;
    bool ok = run(c, h.op, LtoIn{data, data + h.size, 0}, out, fd, error);
    if (!ok) {
      out.size = 0;
      ltoPutString(&out, error.c_str());
    }
    int gone = ltoSend(c.fd, h.op, ok ? 0 : 1, &out, ok ? fd : -1);
    free(out.data);
    free(data);
    if (fd != -1)
      close(fd);
    if (gone)
      break;
  }
  if (c.bufferFd != -1)
    close(c.bufferFd);
  close(c.fd);
  return nullptr;
}

} // namespace

int main() {
  // The descriptors of the linker, among them the bridge's end of the socket: with it, the end of the linker would not
  // be noticed.
#ifndef SYS_close_range
#define SYS_close_range 436
#endif
  if (syscall(SYS_close_range, LTO_SOCKET_FD + 1, ~0u, 0)) {
    if (DIR* dir = opendir("/proc/self/fd")) {
      while (dirent* e = readdir(dir)) {
        int fd = atoi(e->d_name);
        if (fd > LTO_SOCKET_FD && fd != dirfd(dir))
          close(fd);
      }
      closedir(dir);
    } else {
      for (long fd = LTO_SOCKET_FD + 1, n = sysconf(_SC_OPEN_MAX); fd < n; fd++)
        close((int)fd);
    }
  }
  if (fcntl(LTO_SOCKET_FD, F_SETFD, FD_CLOEXEC)) {
    dprintf(2, "lto-helper: the libLTO.dylib next to it starts this program\n");
    return 2;
  }

  std::string error = loadLibrary();
  LtoOut out = {};
  ltoPutString(&out, error.c_str());
  if (ltoSend(LTO_SOCKET_FD, OpHello, !error.empty(), &out, -1) || !error.empty())
    return 1;

  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
  // Passes of LLVM recurse deeply; Clang uses 8 MB for its threads.
  pthread_attr_setstacksize(&attr, 64 << 20);

  LtoHeader h;
  char* data;
  int none;
  while (!ltoReceive(LTO_SOCKET_FD, &h, &data, &none)) {
    int s[2];
    pthread_t t;
    free(data);
    out.size = 0;
    int e = socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, s) ? errno : 0;
    if (!e && (e = pthread_create(&t, &attr, serve, (void*)(intptr_t)s[0]))) {
      close(s[0]);
      close(s[1]);
    }
    if (e) {
      ltoPutString(&out, strerror(e));
      ltoSend(LTO_SOCKET_FD, OpConnect, 1, &out, -1);
      continue;
    }
    ltoSend(LTO_SOCKET_FD, OpConnect, 0, nullptr, s[1]);
    close(s[1]);
  }
  // The other threads may be in LLVM.
  _exit(0);
}
