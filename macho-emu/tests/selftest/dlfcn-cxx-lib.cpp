// For dlfcn-cxx.cpp: inline functions, a template and operator new, used by the program and by this dylib. dyld
// binds them all to one definition, the program's.
#include "dlfcn-cxx.h"
int* lib_counter() { return &shared_counter(); }
int* lib_template() { return &Holder<int>::value; }
int* lib_new() { return new int(5); }
