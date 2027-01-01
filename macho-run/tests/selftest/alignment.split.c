/* Loads and stores at addresses that are not aligned: which ones fault, with and without --check-align. */
//--- unaligned.c
/* A plain ldr from an address that is not word aligned works on ARMv7. */
int main(void)
{
  static int data[8] __attribute__((aligned(8))) = { 0x01020304, 0x05060708 };
  volatile char *p = (char *) data + 1;
  return *(volatile int *) p == 0x08010203 ? 0 : 1;
}
//--- ldrd.c
/* ldrd needs a word aligned address, even when unaligned access is allowed. */
int main(void)
{
  static int data[8] __attribute__((aligned(8)));
  volatile char *p = (char *) data + 2;
  __asm__ volatile ("ldrd r2, r3, [%0]" : : "r" (p) : "r2", "r3");
  return 0;
}
//--- ldm.c
int main(void)
{
  static int data[8] __attribute__((aligned(8)));
  volatile char *p = (char *) data + 2;
  __asm__ volatile ("ldm %0, {r2, r3}" : : "r" (p) : "r2", "r3");
  return 0;
}
//--- stm.c
int main(void)
{
  static int data[8] __attribute__((aligned(8)));
  volatile char *p = (char *) data + 1;
  __asm__ volatile ("stm %0, {r2, r3}" : : "r" (p) : "r2", "r3", "memory");
  return 0;
}
//--- strd.c
int main(void)
{
  static int data[8] __attribute__((aligned(8)));
  volatile char *p = (char *) data + 4 + 2;
  __asm__ volatile ("strd r2, r3, [%0]" : : "r" (p) : "r2", "r3", "memory");
  return 0;
}
//--- vldm.c
int main(void)
{
  static int data[8] __attribute__((aligned(8)));
  volatile char *p = (char *) data + 2;
  __asm__ volatile ("vldmia %0, {d0, d1}" : : "r" (p) : "d0", "d1");
  return 0;
}
//--- vstm.c
int main(void)
{
  static int data[8] __attribute__((aligned(8)));
  volatile char *p = (char *) data + 2;
  __asm__ volatile ("vstmia %0, {d0, d1}" : : "r" (p) : "memory");
  return 0;
}
//--- ldrexd.c
/* ldrexd needs an 8 byte aligned address, a word aligned one is not enough.  */
int main(void)
{
  static int data[8] __attribute__((aligned(8)));
  volatile char *p = (char *) data + 4;
  __asm__ volatile ("ldrexd r2, r3, [%0]" : : "r" (p) : "r2", "r3");
  return 0;
}
//--- aligned-multi.c
/* Aligned multiple word accesses, and plain ldr/str at odd addresses, pass.  */
int main(void)
{
  static int data[8] __attribute__((aligned(8)));
  volatile char *q = (char *) data + 1;
  __asm__ volatile ("ldrd r2, r3, [%0]\n\tstrd r2, r3, [%0, #8]\n\tldm %0, {r2, r3}\n\tstm %0, {r2, r3}\n\t"
		    "vldmia %0, {d0, d1}\n\tvstmia %0, {d0, d1}\n\tldrexd r2, r3, [%0]\n\tclrex"
		    : : "r" (data) : "r2", "r3", "memory");
  *(volatile int *) q = 5;
  return *(volatile int *) q - 5;
}
//--- hint.c
/* A vld1 with a 128 bit alignment hint at an address that is only word aligned.  */
int main(void)
{
  static int data[16] __attribute__ ((aligned (32)));
  volatile char *p = (char *) data + 4;
  __asm__ volatile ("vld1.64 {d16, d17}, [%0:128]" : : "r" (p) : "d16", "d17");
  return 0;
}
//--- hint-store.c
int main(void)
{
  static int data[16] __attribute__ ((aligned (32)));
  volatile char *p = (char *) data + 8;
  __asm__ volatile ("vst1.64 {d16, d17}, [%0:64]" : : "r" (p) : "memory");
  __asm__ volatile ("vst1.64 {d16, d17}, [%0:128]" : : "r" (p) : "memory");
  return 0;
}
//--- hint-ok.c
/* Hints on aligned addresses and vectors without a hint at any address.  */
int main(void)
{
  static int data[16] __attribute__ ((aligned (32)));
  volatile char *p = (char *) data + 16, *q = (char *) data + 4, *r = (char *) data;
  __asm__ volatile ("vld1.64 {d16, d17}, [%0:128]\n\tvst1.64 {d16, d17}, [%0:64]\n\tvld1.32 {d16, d17}, [%1]\n\t"
		    "vst1.32 {d16, d17}, [%1]\n\tvld1.64 {d16-d19}, [%2:256]" : : "r" (p), "r" (q), "r" (r) : "memory", "d16", "d17", "d18", "d19");
  return 0;
}
//--- it-access.c
/* A load or store inside an IT block, and a branch behind the block: the instructions after the branch run, none of
   them as a part of the block. */
int main(void)
{
  static int data[8] __attribute__((aligned(8)));
  int v = 0;
  __asm__ volatile ("cmp %1, #0\n\t"
                    "itt ne\n\t"
                    "ldrne r2, [%2]\n\t"
                    "cmpne r2, #0\n\t"
                    "bne 1f\n\t"
                    "add %0, %0, #1\n\t"
                    "add %0, %0, #1\n"
                    "1:\n\t"
                    "cmp %1, #0\n\t"
                    "it ne\n\t"
                    "ldrne r2, [%2]\n\t"
                    "cmp %1, %1\n\t"
                    "b 2f\n"
                    "2:\n\t"
                    "add %0, %0, #1\n\t"
                    "cmp %1, #0\n\t"
                    "it ne\n\t"
                    "strne r2, [%2]\n\t"
                    "cmp %1, %1\n\t"
                    "b 3f\n"
                    "3:\n\t"
                    "add %0, %0, #1\n"
                    : "+r" (v) : "r" (1), "r" (data) : "r2", "cc", "memory");
  return v == 4 ? 0 : 1;
}
//--- a64-unaligned.c
/* Plain loads and stores from addresses that are not aligned work on arm64 (no alignment fault). */
int main(void)
{
  static int data[8] __attribute__((aligned(8))) = { 0x01020304, 0x05060708 };
  volatile char *p = (char *) data + 1;
  *(volatile int *) p = 0x11223344;
  return *(volatile int *) p == 0x11223344 ? 0 : 1;
}
//--- a64-exclusive.c
/* A load-exclusive from an address that is not 4 byte aligned: the hardware faults. A CPU with FEAT_LSE2
   (the Dimensity 9000) does not fault on one inside 16 bytes, so the word crosses a 16 byte boundary. */
int main(void)
{
  static int data[8] __attribute__((aligned(16)));
  char *p = (char *) data + 13;
  unsigned int v;
  __asm__ volatile ("ldxr %w0, [%1]" : "=r" (v) : "r" (p) : "memory");
  return (int) (v & 0);
}
//--- a64-ldar.c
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
