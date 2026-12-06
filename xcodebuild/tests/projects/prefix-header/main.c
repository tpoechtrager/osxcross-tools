// Uses printf() and PREFIX_GREETING without including anything: both come
// from the prefix header.
int add(int a, int b);

int main(void) {
    printf("%s %d\n", PREFIX_GREETING, add(1, 2));
    return 0;
}
