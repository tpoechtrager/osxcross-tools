/* Load-acquire from an address that is not 4 byte aligned: the hardware faults (not every check of
   Unicorn does, --check-align makes the loader check it). A CPU with FEAT_LSE2 (the Dimensity 9000) does
   not fault on one inside 16 bytes, so the word crosses a 16 byte boundary. */
int main(void)
{
  static int data[8] __attribute__((aligned(16)));
  char *p = (char *) data + 13;
  unsigned int v;
  __asm__ volatile ("ldar %w0, [%1]" : "=r" (v) : "r" (p) : "memory");
  return (int) (v & 0);
}
