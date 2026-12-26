// The interpreter of the script_check scripts: prints its arguments.
#include <stdio.h>

int main(int argc, char** argv) {
  for (int i = 0; i < argc; i++)
    printf("[%s]\n", argv[i]);

  return 0;
}
