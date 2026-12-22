/* The processor of --cpu for i386: penryn (the default, as Clang's for macOS 10.12) has SSE4.1, coreduo (the first
   Intel Macs, Clang's yonah) has SSE3 but neither SSSE3 nor SSE4.1. CPU=coreduo in the environment selects the
   second expectation. Exit status 0 when cpuid matches, 1 to 3 otherwise. */
#include <stdlib.h>
#include <string.h>

int main(void)
{
  unsigned a = 1, b, c, d;
  const char *cpu = getenv("CPU");

  __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d));
  if (!(d & (1u << 26)) || !(c & 1))  /* SSE2, SSE3 */
    return 1;
  if (cpu && !strcmp(cpu, "coreduo"))
    return c & ((1u << 9) | (1u << 19)) ? 2 : 0;  /* SSSE3, SSE4.1 */
  return c & (1u << 19) ? 0 : 3;
}
