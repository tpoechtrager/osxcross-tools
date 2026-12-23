/* Pointers on several pages, in one chain of fixups for each. */
static int value = 1;
#define P8 &value, &value, &value, &value, &value, &value, &value, &value
#define P64 P8, P8, P8, P8, P8, P8, P8, P8
#define P512 P64, P64, P64, P64, P64, P64, P64, P64
static int* volatile pointers[] = {P512, P512, P512, P512, P512, P512, P512, P512, P512, P512};

int main(void) {
  for (int i = 0; i < 5120; i++)
    if (pointers[i] != &value)
      return 1;
  return 0;
}
