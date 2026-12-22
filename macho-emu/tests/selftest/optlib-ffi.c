// A program that links /usr/lib/libffi.dylib (OPTLIBS=ffi): calls with integers, floating point values, structures and
// variable arguments, and closures, more of them than one page of trampolines holds. SDKs without ffi headers have no
// test. The exit code is the number of the first failed check.
#include <ffi/ffi.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static int n;

// Old SDK headers lack the declaration.
ffi_status ffi_prep_cif_var(ffi_cif* cif, ffi_abi abi, unsigned int nfixed, unsigned int ntotal, ffi_type* rtype,
                            ffi_type** atypes);
void* ffi_closure_alloc(size_t size, void** code);
void ffi_closure_free(void* closure);
ffi_status ffi_prep_closure_loc(ffi_closure* closure, ffi_cif* cif, void (*fun)(ffi_cif*, void*, void**, void*),
                                void* user_data, void* codeloc);
#define CHECK(c)   \
  do {             \
    n++;           \
    if (!(c))      \
      return n;    \
  } while (0)

struct pair {
  double d;
  int i;
  char c;
};

static struct pair make(int a, double b, long long c, float d, char e) {
  struct pair p = {b + d, a + (int)c, e};
  return p;
}

#ifndef OLD_STUB
static void add(ffi_cif* cif, void* ret, void** args, void* data) {
  (void)cif;
  *(ffi_arg*)ret = *(int*)args[0] + *(int*)args[1] + *(int*)data;
}
#endif

int main(void) {
  ffi_type* pair_members[] = {&ffi_type_double, &ffi_type_sint32, &ffi_type_sint8, 0};
  ffi_type pair_type = {0, 0, FFI_TYPE_STRUCT, pair_members};
  ffi_type* args[] = {&ffi_type_sint32, &ffi_type_double, &ffi_type_sint64, &ffi_type_float, &ffi_type_sint8};
  int a = 5;
  double b = 1.5;
  long long c = 100;
  float d = 2.25f;
  char e = 'x';
  void* values[] = {&a, &b, &c, &d, &e};
  struct pair r;
  ffi_cif cif;
  CHECK(ffi_prep_cif(&cif, FFI_DEFAULT_ABI, 5, &pair_type, args) == FFI_OK);
  ffi_call(&cif, FFI_FN(make), &r, values);
  CHECK(r.d == 3.75 && r.i == 105 && r.c == 'x');

#ifndef OLD_STUB
  ffi_type* pargs[] = {&ffi_type_pointer, &ffi_type_pointer, &ffi_type_sint32, &ffi_type_double};
  char out[32];
  char* op = out;
  const char* fmt = "%d %.2f";
  void* pvalues[] = {&op, &fmt, &a, &b};
  ffi_arg len;
  CHECK(ffi_prep_cif_var(&cif, FFI_DEFAULT_ABI, 2, 4, &ffi_type_sint32, pargs) == FFI_OK);
  ffi_call(&cif, FFI_FN(sprintf), &len, pvalues);
  CHECK(!strcmp(out, "5 1.50"));
#endif

#ifndef OLD_STUB // the stubs of some old SDKs lack closures and variable arguments
  static ffi_type* iargs[] = {&ffi_type_sint32, &ffi_type_sint32};
  static ffi_cif icif;
  static int bias[600];
  static int (*fn[600])(int, int);
  static ffi_closure* cl[600];
  CHECK(ffi_prep_cif(&icif, FFI_DEFAULT_ABI, 2, &ffi_type_sint32, iargs) == FFI_OK);
  for (int i = 0; i < 600; i++) {
    void* code = 0;
    bias[i] = i;
    cl[i] = ffi_closure_alloc(sizeof(ffi_closure), &code);
    CHECK(cl[i] && code);
    CHECK(ffi_prep_closure_loc(cl[i], &icif, add, &bias[i], code) == FFI_OK);
    fn[i] = (int (*)(int, int))code;
  }
  for (int i = 0; i < 600; i++)
    CHECK(fn[i](1000, 2000) == 3000 + i);
  for (int i = 0; i < 600; i++)
    ffi_closure_free(cl[i]);
#endif
  return 0;
}
