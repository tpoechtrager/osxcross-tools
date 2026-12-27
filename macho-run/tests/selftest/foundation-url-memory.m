// NSURLConnection without memory for the body: the request fails with an error. The program is linked with
// foundation-url-memory-dylib.c, which lets large reallocations fail. Only for macho-run.
#import <Foundation/Foundation.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int listener;

static void* serve(void* arg) {
  static char block[1 << 16];
  char request[4096];

  for (;;) {
    int fd = accept(listener, NULL, NULL);
    if (fd < 0)
      return arg;
    if (read(fd, request, sizeof request) > 0) {
      const char* head = "HTTP/1.1 200 OK\r\nContent-Length: 41943040\r\nConnection: close\r\n\r\n";
      if (write(fd, head, strlen(head)) > 0)
        for (int i = 0; i < 640 && write(fd, block, sizeof block) > 0; i++) {
        }
    }
    close(fd);
  }
}

int main(void) {
  @autoreleasepool {
    struct sockaddr_in address = {0};
    socklen_t length = sizeof address;
    pthread_t thread;

    signal(SIGPIPE, SIG_IGN);
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    listener = socket(AF_INET, SOCK_STREAM, 0);
    if (bind(listener, (struct sockaddr*)&address, length) || listen(listener, 8) ||
        getsockname(listener, (struct sockaddr*)&address, &length))
      return 1;
    pthread_create(&thread, NULL, serve, NULL);

    NSURL* url =
        [NSURL URLWithString:[NSString stringWithFormat:@"http://127.0.0.1:%d/", ntohs(address.sin_port)]];
    for (int i = 0; i < 2; i++) {
      NSURLResponse* response = nil;
      NSError* error = nil;
      NSData* data = [NSURLConnection sendSynchronousRequest:[NSURLRequest requestWithURL:url]
                                           returningResponse:&response
                                                       error:&error];
      printf("%s %ld, data %d, response %d\n", error.domain.UTF8String, (long)error.code, data != nil, response != nil);
    }
  }

  return 0;
}
