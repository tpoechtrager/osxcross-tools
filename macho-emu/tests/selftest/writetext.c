#include <ptrauth.h>
int main(void) { *(volatile int *) ptrauth_strip((void *) main, ptrauth_key_asia) = 0; return 0; }
