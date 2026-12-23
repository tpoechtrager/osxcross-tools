/* A program that imports dep_value from libreex.dylib, which re-exports it from libreexdep.dylib. */
int dep_value(void);
int reexport_own(void);
int main(void) { return dep_value() == 17 && reexport_own() == 3 ? 0 : 1; }
