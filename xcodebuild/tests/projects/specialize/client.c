// An iOS tool that links two libraries of the project that also support
// macOS, their own platform. Only multi allows platform specialization.
int multi(void);
int single(void);

int main(void) {
    return multi() + single();
}
