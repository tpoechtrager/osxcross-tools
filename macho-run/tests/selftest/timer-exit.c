/* The program ends while the interval timer fires and another thread runs: the timer thread of the loader must not
   signal the runner process that the end of the program kills. */
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <sys/time.h>
#include <unistd.h>

static volatile sig_atomic_t hits;

static void count(int sig) {
    (void)sig;
    hits++;
}

static void* spin(void* arg) {
    for (;;) {
        getpid();
    }

    return arg;
}

int main(void) {
    struct itimerval it = {{0, 100}, {0, 100}};
    pthread_t t;

    signal(SIGALRM, count);

    if (pthread_create(&t, NULL, spin, NULL) || setitimer(ITIMER_REAL, &it, NULL)) {
        printf("FAIL: no thread or timer\n");
        return 1;
    }

    while (hits < 20) {
        getpid();
    }

    printf("ok\n");
    return 0;
}
