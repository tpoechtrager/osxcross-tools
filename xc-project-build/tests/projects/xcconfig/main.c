#include <stdio.h>

int main(void) {
#ifdef FROM_BASE
    puts("base");
#endif
#ifdef FROM_TARGET
    puts("target");
#endif
    return 0;
}
