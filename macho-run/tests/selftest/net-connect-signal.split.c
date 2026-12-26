//--- net-connect-signal.c
/* connect of a socket that does not block, while another thread sends signals: it starts the connection and never fails with
   EINTR. Go programs get a signal at any time and wait for the connection afterwards. */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>

static pthread_t target;
static volatile int stop;
static volatile sig_atomic_t seen;

static void handler(int sig) {
  (void)sig;
  seen = 1;
}

static void* send_signals(void* arg) {
  while (!stop) {
    pthread_kill(target, SIGURG);
    usleep(20);
  }
  return arg;
}

int main(void) {
  struct sockaddr_in addr = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  socklen_t size = sizeof addr;
  struct sigaction sa = {.sa_handler = handler};
  int listener = socket(AF_INET, SOCK_STREAM, 0), interrupted = 0, failed = 0;
  pthread_t t;

  if (bind(listener, (struct sockaddr*)&addr, sizeof addr) || listen(listener, 16) ||
      getsockname(listener, (struct sockaddr*)&addr, &size))
    return 1;
  target = pthread_self();
  sigaction(SIGURG, &sa, 0);
  pthread_create(&t, 0, send_signals, 0);

  for (int i = 0; i < 500; i++) {
    int s = socket(AF_INET, SOCK_STREAM, 0), r, peer;
    struct pollfd p = {s, POLLOUT, 0};

    fcntl(s, F_SETFL, O_NONBLOCK);
    r = connect(s, (struct sockaddr*)&addr, sizeof addr);
    if (r && errno == EINTR)
      interrupted++;
    else if (r && errno != EINPROGRESS)
      failed++;
    else {
      while ((r = poll(&p, 1, 5000)) < 0 && errno == EINTR) {
      }
      failed += r != 1;
      while ((peer = accept(listener, 0, 0)) < 0 && errno == EINTR) {
      }
      close(peer);
    }
    close(s);
  }

  stop = 1;
  pthread_join(t, 0);
  printf("interrupted %d, failed %d, signals %d\n", interrupted, failed, seen);
  return interrupted || failed;
}
//--- net-connect-signal.expected
interrupted 0, failed 0, signals 1
