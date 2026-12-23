#include <stdio.h>
#include "version.h"

int main(int argc, char **argv) {
    printf("tool %s %d\n", TOOL_VERSION, argc);
    (void)argv;
    return 0;
}
