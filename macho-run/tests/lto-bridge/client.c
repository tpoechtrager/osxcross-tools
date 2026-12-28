// Links bitcode with a libLTO: client <libLTO> full|thin|threads|old <output prefix> <bitcode>...
// The objects are written to <output prefix>.<number>. "threads" runs one full LTO per file, all at the same time;
// "old" is full LTO with the functions that ld-classic uses.
// run.sh compares the objects of the bridge with those of the libLTO.so of the host, and sets the CLIENT_ variables.
#include <dlfcn.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
  const char* Buffer;
  size_t Size;
} ObjectBuffer;

static void* lib;
static const char* prefix;
#define F(result, name, ...) ((result(*)(__VA_ARGS__))function(#name))

static void* function(const char* name) {
  void* f = dlsym(lib, name);
  if (!f) {
    fprintf(stderr, "no %s\n", name);
    exit(3);
  }
  return f;
}

static void check(bool ok, const char* what) {
  if (ok)
    return;
  printf("%s: %s\n", what, F(const char*, lto_get_error_message, void)());
  exit(1);
}

static char* readFile(const char* path, size_t* size) {
  FILE* f = fopen(path, "rb");
  if (!f) {
    perror(path);
    exit(3);
  }
  fseek(f, 0, SEEK_END);
  *size = (size_t)ftell(f);
  rewind(f);
  char* p = malloc(*size + 1);
  if (fread(p, 1, *size, f) != *size)
    exit(3);
  fclose(f);
  return p;
}

static void writeFile(int number, const void* data, size_t size) {
  char path[1024];
  snprintf(path, sizeof path, "%s.%d", prefix, number);
  FILE* f = fopen(path, "wb");
  if (!f || fwrite(data, 1, size, f) != size || fclose(f))
    exit(3);
}

// With CLIENT_PAUSE, writes the process ID to that file and waits for a line, so that run.sh can kill a process.
static void pauseHere(void) {
  const char* path = getenv("CLIENT_PAUSE");
  if (!path)
    return;
  char part[1024];
  snprintf(part, sizeof part, "%s.part", path);
  FILE* f = fopen(part, "w");
  if (!f || fprintf(f, "%d\n", (int)getpid()) < 0 || fclose(f) || rename(part, path))
    exit(3);
  getchar();
}

static void onDiagnostic(int severity, const char* text, void* context) {
  printf("diagnostic %d: %s\n", severity, text);
  ++*(int*)context;
}

static void preserve(void* module, void (*add)(void* cg, const char* name, int size), void* cg) {
  unsigned n = F(unsigned, lto_module_get_num_symbols, void*)(module);
  for (unsigned i = 0; i < n; i++) {
    const char* name = F(const char*, lto_module_get_symbol_name, void*, unsigned)(module, i);
    int attributes = F(int, lto_module_get_symbol_attribute, void*, unsigned)(module, i);
    if (!strcmp(name, "_main") || strstr(name, "keep"))
      add(cg, name, (int)strlen(name));
    if (getenv("CLIENT_SYMBOLS"))
      printf("%s %x\n", name, attributes);
  }
}

static void addFull(void* cg, const char* name, int size) {
  (void)size;
  F(void, lto_codegen_add_must_preserve_symbol, void*, const char*)(cg, name);
}

static void full(char** files, int count, int number) {
  int diagnostics = 0;
  void* cg = F(void*, lto_codegen_create_in_local_context, void)();
  check(cg, "lto_codegen_create_in_local_context");
  F(void, lto_codegen_set_diagnostic_handler, void*, void*, void*)(cg, onDiagnostic, &diagnostics);
  for (int i = 0; i < count; i++) {
    size_t size;
    char* data = readFile(files[i], &size);
    void* m = F(void*, lto_module_create_in_codegen_context, const void*, size_t, const char*, void*)(data, size,
                                                                                                    files[i], cg);
    check(m, "lto_module_create_in_codegen_context");
    if (getenv("CLIENT_SYMBOLS"))
      printf("triple %s\n", F(const char*, lto_module_get_target_triple, void*)(m));
    preserve(m, addFull, cg);
    check(!F(bool, lto_codegen_add_module, void*, void*)(cg, m), "lto_codegen_add_module");
    F(void, lto_module_dispose, void*)(m);
    free(data);
  }
  check(!F(bool, lto_codegen_set_pic_model, void*, int)(cg, 1), "lto_codegen_set_pic_model");
  if (getenv("CLIENT_OPTION")) {
    const char* options[] = {getenv("CLIENT_OPTION")};
    F(void, lto_codegen_debug_options_array, void*, const char* const*, int)(cg, options, 1);
  }
  if (getenv("CLIENT_MERGED"))
    check(!F(bool, lto_codegen_write_merged_modules, void*, const char*)(cg, getenv("CLIENT_MERGED")),
          "lto_codegen_write_merged_modules");
  pauseHere();
  check(!F(bool, lto_codegen_optimize, void*)(cg), "lto_codegen_optimize");
  size_t size;
  const void* object = F(const void*, lto_codegen_compile_optimized, void*, size_t*)(cg, &size);
  check(object, "lto_codegen_compile_optimized");
  writeFile(number, object, size);
}

static void thin(char** files, int count) {
  void* cg = F(void*, thinlto_create_codegen, void)();
  if (getenv("CLIENT_CACHE")) {
    F(void, thinlto_codegen_set_cache_dir, void*, const char*)(cg, getenv("CLIENT_CACHE"));
    F(void, thinlto_codegen_set_cache_pruning_interval, void*, int)(cg, -1);
  }
  if (getenv("CLIENT_OBJECTS"))
    F(void, thinlto_set_generated_objects_dir, void*, const char*)(cg, getenv("CLIENT_OBJECTS"));
  for (int i = 0; i < count; i++) {
    size_t size;
    char* data = readFile(files[i], &size);
    void* m = F(void*, lto_module_create_in_local_context, const void*, size_t, const char*)(data, size, files[i]);
    check(m, "lto_module_create_in_local_context");
    check(F(bool, lto_module_is_thinlto, void*)(m), "lto_module_is_thinlto");
    preserve(m, F(void, thinlto_codegen_add_must_preserve_symbol, void*, const char*, int), cg);
    F(void, lto_module_dispose, void*)(m);
    F(void, thinlto_codegen_add_module, void*, const char*, const char*, int)(cg, files[i], data, (int)size);
  }
  check(!F(bool, thinlto_codegen_set_pic_model, void*, int)(cg, 1), "thinlto_codegen_set_pic_model");
  if (getenv("CLIENT_OPTION")) {
    const char* options[] = {getenv("CLIENT_OPTION")};
    F(void, thinlto_debug_options, const char* const*, int)(options, 1);
  }
  pauseHere();
  F(void, thinlto_codegen_process, void*)(cg);
  unsigned n = F(unsigned, thinlto_module_get_num_objects, void*)(cg);
  for (unsigned i = 0; i < n; i++) {
    ObjectBuffer b = F(ObjectBuffer, thinlto_module_get_object, void*, unsigned)(cg, i);
    writeFile((int)i, b.Buffer, b.Size);
  }
  unsigned files2 = F(unsigned, thinlto_module_get_num_object_files, void*)(cg);
  printf("%u objects, %u object files\n", n, files2);
  for (unsigned i = 0; i < files2; i++)
    printf("%s\n", F(const char*, thinlto_module_get_object_file, void*, unsigned)(cg, i));
}

static void old(char** files, int count) {
  void* cg = F(void*, lto_codegen_create, void)();
  for (int i = 0; i < count; i++) {
    size_t size;
    char* data = readFile(files[i], &size);
    unsigned cpu = 0, subtype = 0;
    printf("bitcode %d, for arm64 %d, a part of it %d\n",
           F(bool, lto_module_is_object_file_in_memory, const void*, size_t)(data, size),
           F(bool, lto_module_is_object_file_in_memory_for_target, const void*, size_t, const char*)(data, size, "arm64"),
           F(bool, lto_module_is_object_file_in_memory, const void*, size_t)(data + 64, size - 64));
    void* m = i ? F(void*, lto_module_create_from_memory, const void*, size_t)(data, size)
                : F(void*, lto_module_create_from_memory_with_path, const void*, size_t, const char*)(data, size, files[i]);
    check(m, "lto_module_create_from_memory");
    check(!F(bool, lto_module_get_macho_cputype, void*, unsigned*, unsigned*)(m, &cpu, &subtype), "cputype");
    printf("CPU %x %x\n", cpu, subtype);
    preserve(m, addFull, cg);
    if (i)
      check(!F(bool, lto_codegen_add_module, void*, void*)(cg, m), "lto_codegen_add_module");
    else
      F(void, lto_codegen_set_module, void*, void*)(cg, m);
  }
  F(void, lto_codegen_set_assembler_path, void*, const char*)(cg, "/usr/bin/as");
  F(void, lto_codegen_set_should_internalize, void*, bool)(cg, true);
  F(void, lto_codegen_debug_options, void*, const char*)(cg, "-disable-preinline");
  size_t size;
  const void* object = F(const void*, lto_codegen_compile, void*, size_t*)(cg, &size);
  check(object, "lto_codegen_compile");
  writeFile(0, object, size);
  F(void, lto_codegen_dispose, void*)(cg);
}

static char** threadFiles;
static void* fullThread(void* number) {
  full(threadFiles + (long)number, 1, (int)(long)number);
  return NULL;
}

int main(int argc, char** argv) {
  if (argc < 5)
    return 2;
  lib = dlopen(argv[1], RTLD_NOW);
  if (!lib) {
    fprintf(stderr, "%s\n", dlerror());
    return 3;
  }
  prefix = argv[3];
  if (getenv("CLIENT_CHDIR")) {
    // The helper runs before the directory changes.
    F(const char*, lto_get_version, void)();
    if (chdir(getenv("CLIENT_CHDIR")))
      return 3;
  }
  if (!strcmp(argv[2], "thin")) {
    thin(argv + 4, argc - 4);
  } else if (!strcmp(argv[2], "old")) {
    old(argv + 4, argc - 4);
  } else if (!strcmp(argv[2], "threads")) {
    pthread_t t[64];
    threadFiles = argv + 4;
    for (long i = 0; i < argc - 4 && i < 64; i++)
      pthread_create(&t[i], NULL, fullThread, (void*)i);
    for (int i = 0; i < argc - 4 && i < 64; i++)
      pthread_join(t[i], NULL);
  } else {
    full(argv + 4, argc - 4, 0);
  }
  return 0;
}
