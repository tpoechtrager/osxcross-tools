// A program that imports libxar (/usr/lib/libxar.1.dylib, built into the runtime directory, as ld-classic of the Command
// Line Tools does). No archive can be opened: xar_open returns a null pointer.
extern void* xar_open(const char*, int);
extern int xar_close(void*);

int main(void) {
  if (xar_open("/nonexistent.xar", 0) != 0)
    return 1;
  if (xar_close(0) != -1)
    return 2;
  return 0;
}
