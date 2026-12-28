// libLTO.dylib for Apple's ld: the functions of the C interface of libLTO that ld, ld-classic and the
// tools of cctools use. Each call goes to lto-helper, a
// program of the host next to this library, which has loaded the libLTO.so named by MACHO_RUN_LIBLTO. So the linker can
// read the bitcode of any Clang of the host.
//
// The functions are declared here from the documentation of the interface. It also builds for Linux, for the tests.
#include "protocol.h"
#include <dlfcn.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/wait.h>
#ifdef __APPLE__
#include <crt_externs.h>
#define ENVIRON (*_NSGetEnviron())
#else
extern char** environ;
#define ENVIRON environ
#endif

#define API __attribute__((visibility("default")))

typedef void (*DiagnosticHandler)(int severity, const char* text, void* context);

typedef struct Connection {
  struct Connection* next;
  int fd;
} Connection;

typedef struct Module {
  uint64_t id;
  char* reply; // the strings below point into it
  const char* triple;
  bool thin;
  const char* cpuError; // why it has no CPU type, or null
  unsigned cpu, cpuSubtype;
  unsigned symbolCount, undefCount;
  struct Symbol {
    const char* name;
    int attributes;
  }* symbols;
  const char** undefs;
} Module;

// The names of symbols are collected and sent before the next other call: ld passes thousands, one per call.
typedef struct Names {
  struct LtoOut out;
  uint64_t count;
} Names;

typedef struct CodeGen {
  uint64_t id;
  pthread_mutex_t lock; // of the names
  Names preserve;
  DiagnosticHandler handler;
  void* context;
  void* object;
  size_t objectSize;
} CodeGen;

typedef struct {
  const char* Buffer;
  size_t Size;
} ObjectBuffer;

typedef struct ThinCodeGen {
  uint64_t id;
  pthread_mutex_t lock; // of the names and the objects
  Names preserve, crossRef;
  char* reply; // the file names point into it
  unsigned objectCount, fileCount;
  ObjectBuffer* objects;
  const char** files;
} ThinCodeGen;

// A finished call. READ is the contents of the reply.
typedef struct Reply {
  char* data;
  struct LtoIn read;
  int fd;
} Reply;

static pthread_mutex_t gLock = PTHREAD_MUTEX_INITIALIZER; // of the variables below
static int gMain = -1;                                    // the first connection
static int gState;                                        // 0: not started, 1: runs, -1: gone or cannot start
static pid_t gPid;
static pid_t gOwner; // the process that started the helper
static Connection* gIdle;
static char* gStartError;

static pthread_mutex_t gErrorLock = PTHREAD_MUTEX_INITIALIZER;
static const char* gLastError = "";
static __thread const char* tLastError;

// A child of fork shares the sockets with its parent and must not use them. It must not take a lock either: a thread
// that it does not have may hold it.
static bool forked(void) { return gOwner && getpid() != gOwner; }

#define FORKED "lto-helper belongs to the parent process: libLTO does not work after fork"

// The interface does not say how long a message is valid, so none is freed. There are few.
static void setError(const char* text) {
  const char* copy = strdup(text ? text : "unknown error");
  tLastError = copy;
  if (forked())
    return;
  pthread_mutex_lock(&gErrorLock);
  gLastError = copy;
  pthread_mutex_unlock(&gErrorLock);
}

static char* format(const char* fmt, ...) {
  char* s = malloc(PATH_MAX * 2);
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(s, PATH_MAX * 2, fmt, ap);
  va_end(ap);
  return s;
}

// For the functions that cannot report an error. libLTO ends the program too when LLVM fails in one of them.
static _Noreturn void fatal(void) {
  fprintf(stderr, "libLTO: %s\n", tLastError);
  fflush(stderr);
  _exit(1);
}

static char* startHelper(void) {
  Dl_info info;
  char path[PATH_MAX], *slash;
  int s[2];

  if (!dladdr((void*)startHelper, &info) || !realpath(info.dli_fname, path) || !(slash = strrchr(path, '/')))
    return format("cannot find the directory of libLTO.dylib");
  if ((size_t)(slash + 1 - path) + sizeof "lto-helper" > sizeof path)
    return format("the path of lto-helper is too long");
  strcpy(slash + 1, "lto-helper");

  if (socketpair(AF_UNIX, SOCK_STREAM, 0, s))
    return format("socketpair: %s", strerror(errno));
  fcntl(s[0], F_SETFD, FD_CLOEXEC);
  // dup2 to the same number would keep the close-on-exec flag.
  int high = fcntl(s[1], F_DUPFD, LTO_SOCKET_FD + 1);
  close(s[1]);
  if (high == -1) {
    close(s[0]);
    return format("fcntl: %s", strerror(errno));
  }
  fcntl(high, F_SETFD, FD_CLOEXEC);

  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_adddup2(&actions, high, LTO_SOCKET_FD);
  char* argv[] = {path, NULL};
  int e = posix_spawn(&gPid, path, &actions, NULL, argv, ENVIRON);
  posix_spawn_file_actions_destroy(&actions);
  close(high);
  if (e) {
    close(s[0]);
    return format("cannot start %s: %s", path, strerror(e));
  }

  struct LtoHeader h;
  char* data;
  int fd;
  char* error = NULL;
  if (ltoReceive(s[0], &h, &data, &fd)) {
    error = format("%s ended at its start", path);
  } else if (h.status) {
    struct LtoIn in = {data, data + h.size, 0};
    const char* text = ltoGetString(&in, NULL);
    error = strdup(text ? text : "unknown error");
  }
  free(data);
  if (error) {
    close(s[0]);
    while (waitpid(gPid, NULL, 0) == -1 && errno == EINTR) {
    }
    return error;
  }
  gMain = s[0];
  return NULL;
}

// The helper is gone. All its modules are lost, so it is not started again. Called with gLock held.
static void helperGone(void) {
  if (gState == 1) {
    // It may still run if only the connection broke.
    kill(gPid, SIGKILL);
    int status = 0;
    pid_t r;
    do
      r = waitpid(gPid, &status, 0);
    while (r == -1 && errno == EINTR);
    if (r == gPid && WIFSIGNALED(status))
      gStartError = format("lto-helper was ended by signal %d (%s)", WTERMSIG(status), strsignal(WTERMSIG(status)));
    else if (r == gPid)
      gStartError = format("lto-helper ended with status %d; LLVM may have printed the reason", WEXITSTATUS(status));
    else
      gStartError = format("lto-helper ended");
    gState = -1;
  }
  setError(gStartError);
}

// Takes an idle connection or asks for a new one. Starts the helper at the first call.
static Connection* acquire(void) {
  Connection* c = NULL;
  if (forked()) {
    setError(FORKED);
    return NULL;
  }
  pthread_mutex_lock(&gLock);
  if (!gState) {
    gOwner = getpid();
    gStartError = startHelper();
    gState = gStartError ? -1 : 1;
  }
  if (gState == -1) {
    setError(gStartError);
  } else if (gIdle) {
    c = gIdle;
    gIdle = c->next;
  } else {
    struct LtoHeader h;
    char* data = NULL;
    int fd = -1;
    if (ltoSend(gMain, OpConnect, 0, NULL, -1) || ltoReceive(gMain, &h, &data, &fd)) {
      helperGone();
    } else if (!h.status && fd != -1) {
      fcntl(fd, F_SETFD, FD_CLOEXEC);
      c = malloc(sizeof *c);
      c->fd = fd;
    } else {
      struct LtoIn in = {data, data + h.size, 0};
      const char* why = h.status ? ltoGetString(&in, NULL) : NULL;
      char* text = format("lto-helper gave no connection%s%s", why ? ": " : "", why ? why : "");
      setError(text);
      free(text);
    }
    free(data);
  }
  pthread_mutex_unlock(&gLock);
  return c;
}

static void release(Connection* c) {
  pthread_mutex_lock(&gLock);
  c->next = gIdle;
  gIdle = c;
  pthread_mutex_unlock(&gLock);
}

// A connection broke.
static void lost(Connection* c) {
  close(c->fd);
  free(c);
  pthread_mutex_lock(&gLock);
  helperGone();
  pthread_mutex_unlock(&gLock);
}

// One request and its reply. Returns 0 after an error, which setError has. CG gets the diagnostics.
static bool exchange(Connection** pc, uint32_t op, const struct LtoOut* out, CodeGen* cg, Reply* reply) {
  Connection* c = *pc;
  struct LtoHeader h;
  char* data;
  int fd;
  memset(reply, 0, sizeof *reply);
  reply->fd = -1;
  if (ltoSend(c->fd, op, 0, out, -1))
    goto gone;
  for (;;) {
    if (ltoReceive(c->fd, &h, &data, &fd))
      goto gone;
    reply->read = (struct LtoIn){data, data + h.size, 0};
    if (h.op != OpDiagnostic)
      break;
    int severity = (int)ltoGetNumber(&reply->read);
    const char* text = ltoGetString(&reply->read, NULL);
    if (cg && cg->handler)
      cg->handler(severity, text ? text : "", cg->context);
    free(data);
    if (forked()) { // in the handler
      setError(FORKED);
      *pc = NULL;
      return false;
    }
    if (ltoSend(c->fd, OpDiagnostic, 0, NULL, -1))
      goto gone;
  }
  if (fd != -1)
    fcntl(fd, F_SETFD, FD_CLOEXEC);
  if (h.status) {
    setError(ltoGetString(&reply->read, NULL));
    free(data);
    if (fd != -1)
      close(fd);
    return false;
  }
  reply->data = data;
  reply->fd = fd;
  return true;
gone:
  lost(c);
  *pc = NULL;
  return false;
}

// Like exchange, on a connection of its own, and frees OUT. BUFFER, if not null, is passed as a memory file first.
static bool call(uint32_t op, struct LtoOut* out, const void* buffer, size_t size, CodeGen* cg, Reply* reply) {
  Connection* c = acquire();
  Reply own;
  bool ok = c;
  if (ok && buffer) {
    struct LtoOut n = {0};
    ltoPutNumber(&n, size);
    ok = exchange(&c, OpBuffer, &n, NULL, &own);
    free(n.data);
    if (ok) {
      if (ltoWriteAll(own.fd, buffer, size)) {
        setError("cannot write the bitcode for lto-helper");
        ok = false;
      }
      close(own.fd);
      free(own.data);
    }
  }
  if (ok)
    ok = exchange(&c, op, out, cg, reply ? reply : &own);
  if (c)
    release(c);
  if (ok && !reply) {
    free(own.data);
    if (own.fd != -1)
      close(own.fd);
  }
  if (out)
    free(out->data);
  return ok;
}

static void addName(pthread_mutex_t* lock, Names* names, const char* name, size_t size) {
  if (forked())
    return;
  pthread_mutex_lock(lock);
  ltoPutBytes(&names->out, name, size);
  names->count++;
  pthread_mutex_unlock(lock);
}

static bool sendNames(pthread_mutex_t* lock, Names* names, uint32_t op, uint64_t id) {
  bool ok = true;
  if (forked())
    return ok; // the call that follows fails
  pthread_mutex_lock(lock);
  if (names->count) {
    struct LtoOut out = {0};
    ltoPutNumber(&out, id);
    ltoPutNumber(&out, names->count);
    ltoPut(&out, names->out.data, names->out.size);
    names->count = names->out.size = 0;
    ok = call(op, &out, NULL, 0, NULL, NULL);
  }
  pthread_mutex_unlock(lock);
  return ok;
}

// The helper keeps the working directory in which it was started.
static void putPath(struct LtoOut* out, const char* path) {
  char cwd[PATH_MAX];
  if (path && *path && *path != '/' && getcwd(cwd, sizeof cwd)) {
    char* s = malloc(strlen(cwd) + strlen(path) + 2);
    sprintf(s, "%s/%s", cwd, path);
    ltoPutString(out, s);
    free(s);
  } else {
    ltoPutString(out, path);
  }
}

static void putList(struct LtoOut* out, const char* const* list, int count) {
  ltoPutNumber(out, count > 0 ? (uint64_t)count : 0);
  for (int i = 0; i < count; i++)
    ltoPutString(out, list[i]);
}

static void* mapObject(Reply* r, size_t* size) {
  *size = (size_t)ltoGetNumber(&r->read);
  void* p = mmap(NULL, *size ? *size : 1, PROT_READ, MAP_PRIVATE, r->fd, 0);
  close(r->fd);
  free(r->data);
  if (p == MAP_FAILED) {
    setError("cannot map an object of lto-helper");
    return NULL;
  }
  return p;
}

// ---- the library ----

API const char* lto_get_error_message(void) {
  if (tLastError)
    return tLastError;
  if (forked())
    return gLastError;
  pthread_mutex_lock(&gErrorLock);
  const char* e = gLastError;
  pthread_mutex_unlock(&gErrorLock);
  return e;
}

API unsigned lto_api_version(void) {
  Reply r;
  if (!call(OpApiVersion, NULL, NULL, 0, NULL, &r))
    return 0;
  unsigned v = (unsigned)ltoGetNumber(&r.read);
  free(r.data);
  return v;
}

API const char* lto_get_version(void) {
  static const char* version;
  static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
  Reply r;
  if (forked())
    return version ? version : "unknown (libLTO is not available)";
  pthread_mutex_lock(&lock);
  if (!version) {
    if (call(OpVersion, NULL, NULL, 0, NULL, &r))
      version = ltoGetString(&r.read, NULL); // never freed
    else
      version = "unknown (libLTO is not available)";
  }
  pthread_mutex_unlock(&lock);
  return version;
}

API const char* const* lto_runtime_lib_symbols_list(size_t* size) {
  static const char** list;
  static size_t count;
  static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
  Reply r;
  if (forked()) {
    setError(FORKED);
    fatal();
  }
  pthread_mutex_lock(&lock);
  if (!list) {
    if (!call(OpRuntimeSymbols, NULL, NULL, 0, NULL, &r))
      fatal();
    count = (size_t)ltoGetNumber(&r.read);
    list = calloc(count + 1, sizeof *list);
    for (size_t i = 0; i < count; i++)
      list[i] = ltoGetString(&r.read, NULL);
  }
  pthread_mutex_unlock(&lock);
  *size = count;
  return list;
}

API bool lto_module_has_objc_category(const void* data, size_t size) {
  Reply r;
  if (!call(OpHasObjcCategory, NULL, data, size, NULL, &r))
    return false;
  bool yes = ltoGetNumber(&r.read);
  free(r.data);
  return yes;
}

// TRIPLE is null for any target.
static bool isObject(const void* data, size_t size, const char* triple) {
  struct LtoOut out = {0};
  Reply r;
  ltoPutString(&out, triple);
  if (!call(OpIsObject, &out, data, size, NULL, &r))
    return false;
  bool yes = ltoGetNumber(&r.read);
  free(r.data);
  return yes;
}

API bool lto_module_is_object_file_in_memory(const void* data, size_t size) { return isObject(data, size, NULL); }
API bool lto_module_is_object_file_in_memory_for_target(const void* data, size_t size, const char* triple) {
  return isObject(data, size, triple ? triple : "");
}

// ---- modules ----

static Module* moduleCreate(uint64_t kind, const void* data, size_t size, const char* path, CodeGen* cg) {
  struct LtoOut out = {0};
  Reply r;
  ltoPutNumber(&out, kind);
  ltoPutString(&out, path);
  ltoPutNumber(&out, cg ? cg->id : 0);
  if (!call(OpModuleCreate, &out, data, size, cg, &r))
    return NULL;
  Module* m = calloc(1, sizeof *m);
  m->reply = r.data;
  m->id = ltoGetNumber(&r.read);
  m->triple = ltoGetString(&r.read, NULL);
  m->thin = ltoGetNumber(&r.read);
  m->cpuError = ltoGetString(&r.read, NULL);
  m->cpu = (unsigned)ltoGetNumber(&r.read);
  m->cpuSubtype = (unsigned)ltoGetNumber(&r.read);
  m->symbolCount = (unsigned)ltoGetNumber(&r.read);
  m->symbols = calloc(m->symbolCount + 1, sizeof *m->symbols);
  for (unsigned i = 0; i < m->symbolCount; i++) {
    m->symbols[i].attributes = (int)ltoGetNumber(&r.read);
    m->symbols[i].name = ltoGetString(&r.read, NULL);
  }
  m->undefCount = (unsigned)ltoGetNumber(&r.read);
  m->undefs = calloc(m->undefCount + 1, sizeof *m->undefs);
  for (unsigned i = 0; i < m->undefCount; i++)
    m->undefs[i] = ltoGetString(&r.read, NULL);
  return m;
}

API Module* lto_module_create_in_local_context(const void* data, size_t size, const char* path) {
  return moduleCreate(ModuleLocal, data, size, path, NULL);
}

API Module* lto_module_create_in_codegen_context(const void* data, size_t size, const char* path, CodeGen* cg) {
  return moduleCreate(ModuleInCodeGen, data, size, path, cg);
}

API Module* lto_module_create_from_memory(const void* data, size_t size) {
  return moduleCreate(ModuleGlobal, data, size, NULL, NULL);
}

API Module* lto_module_create_from_memory_with_path(const void* data, size_t size, const char* path) {
  return moduleCreate(ModuleGlobalWithPath, data, size, path, NULL);
}

static void freeModule(Module* m) {
  free(m->symbols);
  free(m->undefs);
  free(m->reply);
  free(m);
}

API void lto_module_dispose(Module* m) {
  struct LtoOut out = {0};
  if (!m)
    return;
  ltoPutNumber(&out, m->id);
  call(OpModuleDispose, &out, NULL, 0, NULL, NULL);
  freeModule(m);
}

API const char* lto_module_get_target_triple(Module* m) { return m->triple; }
API bool lto_module_get_macho_cputype(Module* m, unsigned* cpu, unsigned* subtype) {
  if (m->cpuError) {
    setError(m->cpuError);
    return true;
  }
  *cpu = m->cpu;
  *subtype = m->cpuSubtype;
  return false;
}
API bool lto_module_is_thinlto(Module* m) { return m->thin; }
API unsigned lto_module_get_num_symbols(Module* m) { return m->symbolCount; }
API const char* lto_module_get_symbol_name(Module* m, unsigned i) {
  return i < m->symbolCount ? m->symbols[i].name : NULL;
}
API int lto_module_get_symbol_attribute(Module* m, unsigned i) {
  return i < m->symbolCount ? m->symbols[i].attributes : 0;
}
API unsigned lto_module_get_num_asm_undef_symbols(Module* m) { return m->undefCount; }
API const char* lto_module_get_asm_undef_symbol_name(Module* m, unsigned i) {
  return i < m->undefCount ? m->undefs[i] : NULL;
}

// ---- the code generator of full LTO ----

static CodeGen* cgCreate(bool local) {
  struct LtoOut out = {0};
  Reply r;
  ltoPutNumber(&out, local);
  if (!call(OpCgCreate, &out, NULL, 0, NULL, &r))
    return NULL;
  CodeGen* cg = calloc(1, sizeof *cg);
  cg->id = ltoGetNumber(&r.read);
  pthread_mutex_init(&cg->lock, NULL);
  free(r.data);
  return cg;
}

API CodeGen* lto_codegen_create_in_local_context(void) { return cgCreate(true); }
API CodeGen* lto_codegen_create(void) { return cgCreate(false); }

// A call that begins with the code generator, after the names that were collected for it.
static bool cgCall(CodeGen* cg, uint32_t op, struct LtoOut* rest, Reply* reply) {
  struct LtoOut out = {0};
  bool ok = sendNames(&cg->lock, &cg->preserve, OpCgPreserve, cg->id);
  ltoPutNumber(&out, cg->id);
  if (rest) {
    ltoPut(&out, rest->data, rest->size);
    free(rest->data);
  }
  if (!ok) {
    free(out.data);
    return false;
  }
  return call(op, &out, NULL, 0, cg, reply);
}

static void unmapObject(CodeGen* cg) {
  if (cg->object)
    munmap(cg->object, cg->objectSize ? cg->objectSize : 1);
  cg->object = NULL;
}

API void lto_codegen_dispose(CodeGen* cg) {
  if (!cg)
    return;
  cgCall(cg, OpCgDispose, NULL, NULL);
  unmapObject(cg);
  pthread_mutex_destroy(&cg->lock);
  free(cg->preserve.out.data);
  free(cg);
}

API void lto_codegen_set_diagnostic_handler(CodeGen* cg, DiagnosticHandler handler, void* context) {
  cg->context = context;
  cg->handler = handler;
  struct LtoOut out = {0};
  ltoPutNumber(&out, handler != NULL);
  if (!cgCall(cg, OpCgDiagnostics, &out, NULL))
    fatal();
}

API void lto_codegen_add_must_preserve_symbol(CodeGen* cg, const char* name) {
  addName(&cg->lock, &cg->preserve, name, strlen(name));
}

API bool lto_codegen_add_module(CodeGen* cg, Module* m) {
  struct LtoOut out = {0};
  ltoPutNumber(&out, m->id);
  return !cgCall(cg, OpCgAddModule, &out, NULL);
}

API bool lto_codegen_set_pic_model(CodeGen* cg, int model) {
  struct LtoOut out = {0};
  ltoPutNumber(&out, (uint64_t)model);
  return !cgCall(cg, OpCgPicModel, &out, NULL);
}

API void lto_codegen_set_cpu(CodeGen* cg, const char* cpu) {
  struct LtoOut out = {0};
  ltoPutString(&out, cpu);
  if (!cgCall(cg, OpCgCpu, &out, NULL))
    fatal();
}

API void lto_codegen_debug_options_array(CodeGen* cg, const char* const* options, int count) {
  struct LtoOut out = {0};
  putList(&out, options, count);
  if (!cgCall(cg, OpCgOptions, &out, NULL))
    fatal();
}

API void lto_codegen_debug_options(CodeGen* cg, const char* options) {
  struct LtoOut out = {0};
  ltoPutString(&out, options);
  if (!cgCall(cg, OpCgOptionText, &out, NULL))
    fatal();
}

API void lto_codegen_set_assembler_path(CodeGen* cg, const char* path) {
  struct LtoOut out = {0};
  putPath(&out, path);
  if (!cgCall(cg, OpCgAssembler, &out, NULL))
    fatal();
}

API void lto_codegen_set_module(CodeGen* cg, Module* m) {
  struct LtoOut out = {0};
  ltoPutNumber(&out, m->id);
  if (!cgCall(cg, OpCgSetModule, &out, NULL))
    fatal();
  freeModule(m); // it belongs to the code generator
}

API void lto_codegen_set_should_internalize(CodeGen* cg, bool internalize) {
  struct LtoOut out = {0};
  ltoPutNumber(&out, internalize);
  if (!cgCall(cg, OpCgInternalize, &out, NULL))
    fatal();
}

API void lto_codegen_set_should_embed_uselists(CodeGen* cg, bool embed) {
  struct LtoOut out = {0};
  ltoPutNumber(&out, embed);
  if (!cgCall(cg, OpCgUselists, &out, NULL))
    fatal();
}

API bool lto_codegen_write_merged_modules(CodeGen* cg, const char* path) {
  struct LtoOut out = {0};
  putPath(&out, path);
  return !cgCall(cg, OpCgWriteMerged, &out, NULL);
}

API bool lto_codegen_optimize(CodeGen* cg) { return !cgCall(cg, OpCgOptimize, NULL, NULL); }

static const void* cgCompile(CodeGen* cg, bool optimize, size_t* size) {
  struct LtoOut out = {0};
  Reply r;
  *size = 0;
  ltoPutNumber(&out, optimize);
  if (!cgCall(cg, OpCgCompile, &out, &r))
    return NULL;
  // The object belongs to the code generator and is valid until the next compilation.
  unmapObject(cg);
  cg->object = mapObject(&r, &cg->objectSize);
  *size = cg->object ? cg->objectSize : 0;
  return cg->object;
}

API const void* lto_codegen_compile_optimized(CodeGen* cg, size_t* size) { return cgCompile(cg, false, size); }
API const void* lto_codegen_compile(CodeGen* cg, size_t* size) { return cgCompile(cg, true, size); }

// ---- the code generator of ThinLTO ----

API ThinCodeGen* thinlto_create_codegen(void) {
  Reply r;
  if (!call(OpThinCreate, NULL, NULL, 0, NULL, &r))
    return NULL;
  ThinCodeGen* cg = calloc(1, sizeof *cg);
  cg->id = ltoGetNumber(&r.read);
  pthread_mutex_init(&cg->lock, NULL);
  free(r.data);
  return cg;
}

API void thinlto_codegen_dispose(ThinCodeGen* cg) {
  struct LtoOut out = {0};
  if (!cg)
    return;
  ltoPutNumber(&out, cg->id);
  call(OpThinDispose, &out, NULL, 0, NULL, NULL);
  for (unsigned i = 0; i < cg->objectCount; i++)
    if (cg->objects[i].Buffer)
      munmap((void*)cg->objects[i].Buffer, cg->objects[i].Size ? cg->objects[i].Size : 1);
  pthread_mutex_destroy(&cg->lock);
  free(cg->preserve.out.data);
  free(cg->crossRef.out.data);
  free(cg->objects);
  free(cg->files);
  free(cg->reply);
  free(cg);
}

// REST and BUFFER follow the code generator. For the calls that cannot report an error.
static void thinCall(ThinCodeGen* cg, uint32_t op, struct LtoOut* rest, const void* buffer, size_t size, Reply* reply) {
  struct LtoOut out = {0};
  ltoPutNumber(&out, cg->id);
  if (rest) {
    ltoPut(&out, rest->data, rest->size);
    free(rest->data);
  }
  if (!call(op, &out, buffer, size, NULL, reply))
    fatal();
}

static void thinNumber(ThinCodeGen* cg, uint32_t op, uint64_t v) {
  struct LtoOut out = {0};
  ltoPutNumber(&out, v);
  thinCall(cg, op, &out, NULL, 0, NULL);
}

static void thinPath(ThinCodeGen* cg, uint32_t op, const char* path) {
  struct LtoOut out = {0};
  putPath(&out, path);
  thinCall(cg, op, &out, NULL, 0, NULL);
}

API void thinlto_codegen_add_module(ThinCodeGen* cg, const char* identifier, const char* data, int size) {
  struct LtoOut out = {0};
  ltoPutString(&out, identifier);
  thinCall(cg, OpThinAddModule, &out, data, (size_t)size, NULL);
}

API void thinlto_codegen_add_must_preserve_symbol(ThinCodeGen* cg, const char* name, int size) {
  addName(&cg->lock, &cg->preserve, name, (size_t)size);
}

API void thinlto_codegen_add_cross_referenced_symbol(ThinCodeGen* cg, const char* name, int size) {
  addName(&cg->lock, &cg->crossRef, name, (size_t)size);
}

API bool thinlto_codegen_set_pic_model(ThinCodeGen* cg, int model) {
  struct LtoOut out = {0};
  ltoPutNumber(&out, cg->id);
  ltoPutNumber(&out, (uint64_t)model);
  return !call(OpThinPicModel, &out, NULL, 0, NULL, NULL);
}

API void thinlto_codegen_set_cpu(ThinCodeGen* cg, const char* cpu) {
  struct LtoOut out = {0};
  ltoPutString(&out, cpu);
  thinCall(cg, OpThinCpu, &out, NULL, 0, NULL);
}

API void thinlto_codegen_set_codegen_only(ThinCodeGen* cg, bool only) { thinNumber(cg, OpThinCodegenOnly, only); }
API void thinlto_codegen_disable_codegen(ThinCodeGen* cg, bool disable) { thinNumber(cg, OpThinNoCodegen, disable); }
API void thinlto_codegen_set_savetemps_dir(ThinCodeGen* cg, const char* dir) { thinPath(cg, OpThinSaveTemps, dir); }
API void thinlto_set_generated_objects_dir(ThinCodeGen* cg, const char* dir) { thinPath(cg, OpThinObjectsDir, dir); }
API void thinlto_codegen_set_cache_dir(ThinCodeGen* cg, const char* dir) { thinPath(cg, OpThinCacheDir, dir); }
API void thinlto_codegen_set_cache_pruning_interval(ThinCodeGen* cg, int seconds) {
  thinNumber(cg, OpThinCachePruning, (uint64_t)(int64_t)seconds);
}
API void thinlto_codegen_set_final_cache_size_relative_to_available_space(ThinCodeGen* cg, unsigned percent) {
  thinNumber(cg, OpThinCacheSize, percent);
}
API void thinlto_codegen_set_cache_entry_expiration(ThinCodeGen* cg, unsigned seconds) {
  thinNumber(cg, OpThinCacheExpiry, seconds);
}

API void thinlto_debug_options(const char* const* options, int count) {
  struct LtoOut out = {0};
  putList(&out, options, count);
  if (!call(OpThinOptions, &out, NULL, 0, NULL, NULL))
    fatal();
}

API void thinlto_codegen_process(ThinCodeGen* cg) {
  Reply r;
  if (!sendNames(&cg->lock, &cg->preserve, OpThinPreserve, cg->id) ||
      !sendNames(&cg->lock, &cg->crossRef, OpThinCrossRef, cg->id))
    fatal();
  thinCall(cg, OpThinProcess, NULL, NULL, 0, &r);
  cg->reply = r.data;
  cg->objectCount = (unsigned)ltoGetNumber(&r.read);
  cg->objects = calloc(cg->objectCount + 1, sizeof *cg->objects);
  cg->fileCount = (unsigned)ltoGetNumber(&r.read);
  cg->files = calloc(cg->fileCount + 1, sizeof *cg->files);
  for (unsigned i = 0; i < cg->fileCount; i++)
    cg->files[i] = ltoGetString(&r.read, NULL);
}

API unsigned thinlto_module_get_num_objects(ThinCodeGen* cg) { return cg->objectCount; }
API unsigned thinlto_module_get_num_object_files(ThinCodeGen* cg) { return cg->fileCount; }
API const char* thinlto_module_get_object_file(ThinCodeGen* cg, unsigned i) {
  return i < cg->fileCount ? cg->files[i] : NULL;
}

API ObjectBuffer thinlto_module_get_object(ThinCodeGen* cg, unsigned i) {
  ObjectBuffer none = {NULL, 0};
  if (i >= cg->objectCount)
    return none;
  if (forked()) {
    if (cg->objects[i].Buffer)
      return cg->objects[i];
    setError(FORKED);
    fatal();
  }
  pthread_mutex_lock(&cg->lock);
  if (!cg->objects[i].Buffer) {
    struct LtoOut out = {0};
    Reply r;
    ltoPutNumber(&out, i);
    thinCall(cg, OpThinObject, &out, NULL, 0, &r);
    if (!(cg->objects[i].Buffer = mapObject(&r, &cg->objects[i].Size)))
      fatal();
  }
  pthread_mutex_unlock(&cg->lock);
  return cg->objects[i];
}
