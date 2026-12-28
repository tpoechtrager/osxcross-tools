// A libLTO.so for run.sh, for what that of LLVM does not do on demand: a call that does not return, a diagnostic and two
// failures at the same time. run.sh adds weak functions that return 0 for all others.
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef void (*DiagnosticHandler)(int severity, const char* text, void* context);

static char gError[64];
static DiagnosticHandler gHandler;
static void* gContext;

// With LTO_TEST_BLOCKED, creates that file and never returns.
static void block(void) {
  const char* path = getenv("LTO_TEST_BLOCKED");
  if (!path)
    return;
  FILE* f = fopen(path, "w");
  if (!f || fclose(f))
    exit(3);
  for (;;)
    pause();
}

static void* module(const char* data) {
  static int failed;
  if (strncmp(data, "fail", 4))
    return (void*)1;
  snprintf(gError, sizeof gError, "%s", data);
  // The messages of both failures are stored before either call returns.
  __atomic_add_fetch(&failed, 1, __ATOMIC_SEQ_CST);
  for (int i = 0; i < 500 && __atomic_load_n(&failed, __ATOMIC_SEQ_CST) < 2; i++)
    usleep(10000);
  return NULL;
}

const char* lto_get_error_message(void) { return gError; }
void* lto_module_create_in_local_context(const void* data, size_t size, const char* path) { return module(data); }
void* lto_module_create_in_codegen_context(const void* data, size_t size, const char* path, void* cg) {
  return module(data);
}
bool lto_module_is_thinlto(void* m) { return true; }
void* lto_codegen_create_in_local_context(void) { return (void*)1; }
void* thinlto_create_codegen(void) { return (void*)1; }
void thinlto_codegen_process(void* cg) { block(); }

void lto_codegen_set_diagnostic_handler(void* cg, DiagnosticHandler handler, void* context) {
  gHandler = handler;
  gContext = context;
}

bool lto_codegen_optimize(void* cg) {
  block();
  if (gHandler)
    gHandler(1, "fake warning", gContext);
  else
    fprintf(stderr, "fake: the handler of LLVM\n");
  return false;
}
