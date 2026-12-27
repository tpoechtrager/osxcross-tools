// NSURLRequest and synchronous loading with NSURLConnection, against a server of this program on 127.0.0.1. The
// .expected file is the output on macOS 27.
#import <Foundation/Foundation.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int listener, port;

static void reply(int fd, const char* text) {
  if (write(fd, text, strlen(text)) < 0)
    perror("write");
}

static int by_text(const void* a, const void* b) {
  return strcasecmp(*(char* const*)a, *(char* const*)b);
}

// Reads one request with its body, and answers by the path.
static void* serve(void* arg) {
  int fd = (int)(long)arg;
  char request[8192];
  size_t used = 0;
  char* body = NULL;

  for (;;) {
    ssize_t n = read(fd, request + used, sizeof request - 1 - used);
    if (n <= 0)
      break;
    used += n;
    request[used] = 0;

    if ((body = strstr(request, "\r\n\r\n"))) {
      char* length = strcasestr(request, "\r\ncontent-length:");
      if (!length || length > body || strlen(body + 4) >= (size_t)atoi(length + 17))
        break;
    }
  }

  if (!body) {
    close(fd);
    return NULL;
  }

  if (strstr(request, " /hello ")) {
    reply(fd, "HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\nX-Reply: one\r\nX-Reply: two\r\n"
              "Content-Length: 5\r\nConnection: close\r\n\r\nhello");
  } else if (strstr(request, " /echo ")) {
    // The order of the header fields is not fixed, so the lines are sorted.
    char out[9000], head[256], *save = NULL, *lines[64];
    size_t n = 0, count = 0;
    *body = 0;
    body += 4;
    for (char* line = strtok_r(request, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save))
      if (!strncmp(line, "POST", 4) || !strncmp(line, "PUT", 3) || !strncasecmp(line, "content-type:", 13) ||
          !strncasecmp(line, "content-length:", 15) || !strncasecmp(line, "x-", 2))
        if (count < 64)
          lines[count++] = line;
    qsort(lines, count, sizeof *lines, by_text);
    for (size_t i = 0; i < count; i++)
      n += snprintf(out + n, sizeof out - n, "%s\n", lines[i]);
    n += snprintf(out + n, sizeof out - n, "[%s]", body);
    snprintf(head, sizeof head, "HTTP/1.1 201 Created\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n", n);
    reply(fd, head);
    reply(fd, out);
  } else if (strstr(request, " /moved ")) {
    reply(fd, "HTTP/1.1 302 Found\r\nLocation: /hello\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
  } else if (strstr(request, " /missing ")) {
    reply(fd, "HTTP/1.1 404 Not Found\r\nContent-Length: 4\r\nConnection: close\r\n\r\ngone");
  } else if (strstr(request, " /slow ")) {
    sleep(5);
  }

  close(fd);
  return NULL;
}

static void* accept_all(void* arg) {
  for (;;) {
    int fd = accept(listener, NULL, NULL);
    pthread_t thread;
    if (fd < 0)
      return arg;
    pthread_create(&thread, NULL, serve, (void*)(long)fd);
    pthread_detach(thread);
  }
}

static void load(const char* name, NSURLRequest* request) {
  NSURLResponse* response = nil;
  NSError* error = nil;
  NSData* data = [NSURLConnection sendSynchronousRequest:request returningResponse:&response error:&error];

  if (error) {
    printf("%s: %s %ld, data %s, response %s\n", name, error.domain.UTF8String, (long)error.code,
           data ? "set" : "nil", response ? "set" : "nil");
    return;
  }

  NSHTTPURLResponse* http = (NSHTTPURLResponse*)response;
  NSString* text = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
  printf("%s: %ld %s, length %lld, path %s\n%s\n", name, (long)http.statusCode,
         [http isKindOfClass:[NSHTTPURLResponse class]] ? "HTTP" : "?", http.expectedContentLength,
         http.URL.path.UTF8String, text.UTF8String);
}

static NSURL* url(NSString* path) {
  return [NSURL URLWithString:[NSString stringWithFormat:@"http://127.0.0.1:%d%@", port, path]];
}

int main(void) {
  @autoreleasepool {
    struct sockaddr_in address = {0};
    socklen_t length = sizeof address;
    pthread_t thread;

    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    listener = socket(AF_INET, SOCK_STREAM, 0);
    if (bind(listener, (struct sockaddr*)&address, length) || listen(listener, 8) ||
        getsockname(listener, (struct sockaddr*)&address, &length))
      return 1;
    port = ntohs(address.sin_port);
    pthread_create(&thread, NULL, accept_all, NULL);

    NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:url(@"/echo")];
    printf("defaults: %s, %g s, policy %lu, body %s, field %s\n", request.HTTPMethod.UTF8String,
           request.timeoutInterval, (unsigned long)request.cachePolicy, request.HTTPBody ? "set" : "nil",
           [request valueForHTTPHeaderField:@"X-A"] ? "set" : "nil");
    [request setHTTPMethod:@"POST"];
    [request setValue:@"old" forHTTPHeaderField:@"X-A"];
    [request setValue:@"1" forHTTPHeaderField:@"x-a"];
    [request addValue:@"2" forHTTPHeaderField:@"X-A"];
    [request addValue:@"3" forHTTPHeaderField:@"X-B"];
    [request setHTTPBody:[@"name=value" dataUsingEncoding:NSUTF8StringEncoding]];
    printf("fields: %s, %s, %lu\n", [request valueForHTTPHeaderField:@"x-A"].UTF8String,
           [request valueForHTTPHeaderField:@"x-b"].UTF8String, (unsigned long)request.allHTTPHeaderFields.count);

    NSURLRequest* copy = [request copy];
    NSMutableURLRequest* other = [copy mutableCopy];
    [other setHTTPMethod:@"PUT"];
    [other setValue:nil forHTTPHeaderField:@"x-a"];
    printf("copies: %s %s %s, %s %lu\n", request.HTTPMethod.UTF8String, copy.HTTPMethod.UTF8String,
           [copy valueForHTTPHeaderField:@"X-A"].UTF8String, other.HTTPMethod.UTF8String,
           (unsigned long)other.allHTTPHeaderFields.count);

    load("post", request);
    load("put", other);
    NSMutableURLRequest* empty = [NSMutableURLRequest requestWithURL:url(@"/echo")];
    empty.HTTPMethod = @"POST";
    load("post without a body", empty);

    NSHTTPURLResponse* response = nil;
    NSData* data = [NSURLConnection sendSynchronousRequest:[NSURLRequest requestWithURL:url(@"/hello")]
                                         returningResponse:&response
                                                     error:NULL];
    printf("get: %ld, %lu bytes, %s, %s, type %s, encoding %s\n", (long)response.statusCode,
           (unsigned long)data.length, [response.allHeaderFields[@"X-Reply"] UTF8String],
           [response valueForHTTPHeaderField:@"x-reply"].UTF8String, response.MIMEType.UTF8String,
           response.textEncodingName.UTF8String);

    load("redirect", [NSURLRequest requestWithURL:url(@"/moved")]);
    load("not found", [NSURLRequest requestWithURL:url(@"/missing")]);
    load("no reply", [NSURLRequest requestWithURL:url(@"/close")]);
    load("time limit", [NSURLRequest requestWithURL:url(@"/slow") cachePolicy:0 timeoutInterval:1]);
    load("other scheme", [NSURLRequest requestWithURL:[NSURL URLWithString:@"nothing://127.0.0.1/"]]);
    printf("can handle: %d %d\n", [NSURLConnection canHandleRequest:[NSURLRequest requestWithURL:url(@"/")]],
           [NSURLConnection canHandleRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"nothing:x"]]]);

    close(listener);
    pthread_cancel(thread);
    // A port without a listener: bound and not listening until the request is over.
    int unused = socket(AF_INET, SOCK_STREAM, 0);
    address.sin_port = 0;
    length = sizeof address;
    if (bind(unused, (struct sockaddr*)&address, length) || getsockname(unused, (struct sockaddr*)&address, &length))
      return 1;
    port = ntohs(address.sin_port);
    load("refused", [NSURLRequest requestWithURL:url(@"/hello")]);
    close(unused);
  }

  return 0;
}
