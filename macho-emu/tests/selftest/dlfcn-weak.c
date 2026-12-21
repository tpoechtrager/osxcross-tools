/* For dlfcn-main.c: linked with -DWITH_SYM, run without it, so that the weak import of weak_sym is 0. Also the
   dylibs libdlgone.dylib (-DGONE) and libdlmissing.dylib, which stay in a directory where the programs do not
   look for them. */
int weak_lib_value(void) { return 9; }
#ifdef WITH_SYM
int weak_sym(void) { return 1; }
#endif
#ifdef GONE
int gone_fn(void) { return 1; }
#endif
