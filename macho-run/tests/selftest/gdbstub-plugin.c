// The dylib of the debugger test (gdbstub_check in selftest.sh), loaded with dlopen by gdbstub-dl.c.
int plugin_triple(int x) {
  int r = x * 3;
  return r;
}
