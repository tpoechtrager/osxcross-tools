// NSURLRequest and NSURLConnection: redirects, header fields, time limits and keyed archives, against two servers of
// this program on 127.0.0.1. Redirects, header fields and time limits are as measured on macOS 27. Unlike macOS,
// macho-run does not send a name with a line break, a caller's Content-Length or Transfer-Encoding, or a method with a
// line break, and it sends a request with a NUL in a field without that field.
#import <Foundation/Foundation.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static int listeners[2], ports[2], loops;

static void reply(int fd, const char* text) {
  if (write(fd, text, strlen(text)) < 0)
    perror("write");
}

// The request line, the fields that the test sets or that frame the body, and the body.
static void describe(char* request, char* body, char* out, size_t size) {
  size_t n = 0;
  char* save = NULL;
  const char* names[] = {"authorization", "proxy-authorization", "cookie", "content-type", "content-length",
                         "transfer-encoding", "content-encoding", "host: other", "x"};

  *body = 0;
  out[0] = 0;
  for (char* line = strtok_r(request, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
    int wanted = !out[0];
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
      wanted |= !strncasecmp(line, names[i], strlen(names[i]));
    if (!out[0])
      line[strcspn(line, " ")] = 0; // the method only
    if (wanted && n < size)
      n += snprintf(out + n, size - n, "{%s}", line);
  }
  if (n < size)
    snprintf(out + n, size - n, "[%s]", body + 4);
}

static void* serve(void* arg) {
  int server = (int)((long)arg >> 16), fd = (int)((long)arg & 0xffff);
  char request[8192], text[4096], out[5000], path[64] = "", where[16] = "";
  size_t used = 0;
  char* body = NULL;
  int code = 0;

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

  sscanf(request, "%*s %63s", path);

  if (sscanf(path, "/r/%d/%15s", &code, where) == 2) {
    int to = !strcmp(where, "other") ? !server : server;
    snprintf(out, sizeof out, "HTTP/1.1 %d Moved\r\nLocation: http://127.0.0.1:%d/final\r\nContent-Length: 0\r\n"
                              "Connection: close\r\n\r\n",
             code, ports[to]);
    reply(fd, out);
  } else if (!strncmp(path, "/loop/", 6)) {
    loops = atoi(path + 6);
    snprintf(out, sizeof out, "HTTP/1.1 302 Found\r\nLocation: /loop/%d\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",
             loops + 1);
    reply(fd, out);
  } else if (!strcmp(path, "/hex")) {
    char* value = strstr(request, "\r\nX-V:");
    size_t n = 0;
    text[0] = 0;
    for (value = value ? value + 6 : ""; *value && *value != '\r'; value++)
      n += snprintf(text + n, sizeof text - n, " %02x", (unsigned char)*value);
    snprintf(out, sizeof out, "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n%s", n, text);
    reply(fd, out);
  } else if (!strcmp(path, "/chunked")) {
    reply(fd, "HTTP/1.1 200 OK\r\ntransfer-encoding: chunked\r\nConnection: close\r\n\r\n2\r\nok\r\n0\r\n\r\n");
  } else if (!strcmp(path, "/names")) {
    reply(fd, "HTTP/1.1 200 OK\r\ncontent-length: 2\r\nCONTENT-TYPE: text/plain\r\netag: x\r\n"
              "www-authenticate: y\r\nX-mixed-Case: 1\r\nConnection: close\r\n\r\nok");
  } else if (!strcmp(path, "/drip")) {
    reply(fd, "HTTP/1.1 200 OK\r\nContent-Length: 6\r\nConnection: close\r\n\r\n");
    for (int i = 0; i < 6; i++) {
      usleep(400000);
      reply(fd, "x");
    }
  } else if (!strcmp(path, "/slow")) {
    sleep(5);
  } else {
    describe(request, body, text, sizeof text);
    snprintf(out, sizeof out, "HTTP/1.1 200 OK\r\nX-Server: %c\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n%s",
             "AB"[server], strlen(text), text);
    reply(fd, out);
  }

  close(fd);
  return NULL;
}

static void* accept_all(void* arg) {
  int server = (int)(long)arg;

  for (;;) {
    int fd = accept(listeners[server], NULL, NULL);
    pthread_t thread;
    if (fd < 0)
      return NULL;
    pthread_create(&thread, NULL, serve, (void*)(((long)server << 16) | fd));
    pthread_detach(thread);
  }
}

static NSURL* url(NSString* path) {
  return [NSURL URLWithString:[NSString stringWithFormat:@"http://127.0.0.1:%d%@", ports[0], path]];
}

static double now(void) {
  struct timespec t;

  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

static void load(NSURLRequest* request) {
  NSHTTPURLResponse* response = nil;
  NSError* error = nil;
  NSData* data = [NSURLConnection sendSynchronousRequest:request returningResponse:&response error:&error];

  if (error) {
    printf(" error %ld\n", (long)error.code);
    return;
  }

  printf(" %ld %s %s\n", (long)response.statusCode, [response.allHeaderFields[@"X-Server"] UTF8String],
         [[[[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] autorelease] UTF8String]);
}

static NSMutableURLRequest* post(NSString* path) {
  NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:url(path)];

  request.HTTPMethod = @"POST";
  request.HTTPBody = [@"data" dataUsingEncoding:NSUTF8StringEncoding];
  return request;
}

static void redirects(void) {
  const int codes[] = {301, 302, 303, 307, 308};

  for (NSString* method in @[ @"GET", @"POST", @"PUT", @"PATCH", @"HEAD" ])
    for (int c = 0; c < 5; c++)
      for (NSString* where in @[ @"same", @"other" ]) {
        NSMutableURLRequest* request =
            [NSMutableURLRequest requestWithURL:url([NSString stringWithFormat:@"/r/%d/%@", codes[c], where])];
        request.HTTPMethod = method;
        if (![method isEqualToString:@"GET"] && ![method isEqualToString:@"HEAD"])
          request.HTTPBody = [@"data" dataUsingEncoding:NSUTF8StringEncoding];
        [request setValue:@"a" forHTTPHeaderField:@"Authorization"];
        [request setValue:@"p" forHTTPHeaderField:@"Proxy-Authorization"];
        [request setValue:@"c=1" forHTTPHeaderField:@"Cookie"];
        [request setValue:@"x" forHTTPHeaderField:@"X-Auth"];
        [request setValue:@"text/x" forHTTPHeaderField:@"Content-Type"];
        [request setValue:@"identity" forHTTPHeaderField:@"Content-Encoding"];
        [request setValue:@"other" forHTTPHeaderField:@"Host"];
        printf("%s %d %s:", method.UTF8String, codes[c], where.UTF8String);
        load(request);
      }

  printf("endless:");
  load([NSURLRequest requestWithURL:url(@"/loop/0")]);
  printf("redirects followed: %d\n", loops);
}

static const char* field(NSMutableURLRequest* request, NSString* name) {
  return [request valueForHTTPHeaderField:name].UTF8String;
}

static void fields(void) {
  NSMutableURLRequest* request = post(@"/x");

  [request setValue:@"1" forHTTPHeaderField:@"X-A"];
  request.allHTTPHeaderFields = @{@"X-B" : @"2"};
  request.allHTTPHeaderFields = @{};
  request.allHTTPHeaderFields = nil;
  printf("set all adds: %lu\n", (unsigned long)request.allHTTPHeaderFields.count);
  request.allHTTPHeaderFields = request.allHTTPHeaderFields;
  printf("set all to itself: %lu\n", (unsigned long)request.allHTTPHeaderFields.count);

  [request setValue:@"old" forHTTPHeaderField:@"X-V"];
  [request setValue:@"a\nb" forHTTPHeaderField:@"x-v"];
  [request addValue:@"a\rb" forHTTPHeaderField:@"X-V"];
  [request addValue:@"two" forHTTPHeaderField:@"x-v"];
  request.allHTTPHeaderFields = @{@"X-V" : @"c\r\nX-Injected: 1", @"X-W" : @"w"};
  printf("values with line breaks: %s, %s\n", field(request, @"X-V"), field(request, @"X-W"));

  NSMutableString* value = [NSMutableString stringWithString:@"one"];
  [request setValue:value forHTTPHeaderField:@"X-M"];
  NSURLRequest* copy = [[request copy] autorelease];
  [value appendString:@"two"];
  printf("mutable value: %s %s\n", field(request, @"X-M"), [copy valueForHTTPHeaderField:@"X-M"].UTF8String);

  printf("methods:");
  for (NSString* method in @[ @"get", @"Head", @"post", @"put", @"delete", @"options", @"connect", @"patch", @"Foo" ]) {
    request.HTTPMethod = method;
    printf(" %s", request.HTTPMethod.UTF8String);
  }
  printf("\n");

  request = post(@"/x");
  // A value that gets a line break after it was set.
  value = [NSMutableString stringWithString:@"a"];
  [request setValue:value forHTTPHeaderField:@"X-CRLF"];
  [value appendString:@"\r\nX-Injected: 1"];
  [request setValue:[[[NSString alloc] initWithBytes:"a\0b" length:3 encoding:NSUTF8StringEncoding] autorelease]
      forHTTPHeaderField:@"X-NUL"];
  [request setValue:@"v" forHTTPHeaderField:@"X-Name\r\nX-Injected"];
  for (NSString* name in @[ @"content-length", @"Content-Length ", @"Content-Length: 7", @" Transfer-Encoding" ])
    [request setValue:@"100" forHTTPHeaderField:name];
  [request setValue:@"v" forHTTPHeaderField:@"X:Colon"];
  printf("unsendable fields:");
  load(request);

  request = post(@"/x");
  [request setValue:@"v" forHTTPHeaderField:@"X Space"];
  [request setValue:@"" forHTTPHeaderField:@"X-Empty"];
  printf("sent fields:");
  load(request);

  for (NSString* text in @[ @"\u00e9", @"a\u4e2d\u00e9", @"\u20ac" ]) {
    request = [NSMutableURLRequest requestWithURL:url(@"/hex")];
    [request setValue:text forHTTPHeaderField:@"X-V"];
    NSData* data = [NSURLConnection sendSynchronousRequest:request returningResponse:NULL error:NULL];
    printf("sent bytes:%.*s\n", (int)data.length, (const char*)data.bytes);
  }

  request = post(@"/x");
  request.HTTPMethod = @"GET / HTTP/1.1\r\nX-Injected: 1\r\n\r\nGET";
  printf("unsendable method:");
  load(request);

  NSHTTPURLResponse* response = nil;
  [NSURLConnection sendSynchronousRequest:[NSURLRequest requestWithURL:url(@"/names")]
                        returningResponse:&response
                                    error:NULL];
  printf("names:");
  for (NSString* name in [response.allHeaderFields.allKeys sortedArrayUsingSelector:@selector(compare:)])
    printf(" %s", name.UTF8String);
  printf("\n");
  NSDictionary* copied = [[response.allHeaderFields copy] autorelease];
  NSMutableDictionary* mutable = [[response.allHeaderFields mutableCopy] autorelease];
  printf("any case: %s %s %s %s\n", [response.allHeaderFields[@"ETAG"] UTF8String], [copied[@"x-MIXED-case"] UTF8String],
         [mutable[@"content-TYPE"] UTF8String], [response valueForHTTPHeaderField:@"www-AUTHENTICATE"].UTF8String);

  [NSURLConnection sendSynchronousRequest:[NSURLRequest requestWithURL:url(@"/chunked")]
                        returningResponse:&response
                                    error:NULL];
  printf("chunked: %s\n", [response.allHeaderFields[@"Transfer-Encoding"] UTF8String]);

  NSURL* address = url(@"/");
  for (NSDictionary* none in @[ @{}, (NSDictionary*)[NSNull null] ]) {
    NSHTTPURLResponse* bare =
        [[[NSHTTPURLResponse alloc] initWithURL:address
                                     statusCode:204
                                    HTTPVersion:nil
                                   headerFields:(id)none == [NSNull null] ? nil : none] autorelease];
    printf("no fields: %ld, type %d, length %lld\n", (long)bare.statusCode, bare.MIMEType != nil,
           bare.expectedContentLength);
  }
}

static void times(void) {
  double start = now();

  printf("time limit of 0.3 s:");
  load([NSURLRequest requestWithURL:url(@"/slow") cachePolicy:NSURLRequestUseProtocolCachePolicy timeoutInterval:0.3]);
  printf("ended in less than a second: %d\n", now() - start < 1);
  printf("data every 0.4 s, limit 1 s:");
  NSURLResponse* response = nil;
  NSData* data = [NSURLConnection
      sendSynchronousRequest:[NSURLRequest requestWithURL:url(@"/drip")
                                              cachePolicy:NSURLRequestUseProtocolCachePolicy
                                          timeoutInterval:1]
           returningResponse:&response
                       error:NULL];
  printf(" %lu bytes\n", (unsigned long)data.length);
}

static void archives(void) {
  NSMutableURLRequest* request = post(@"/x");
  request.HTTPMethod = @"PUT";
  request.timeoutInterval = 2.5;
  request.cachePolicy = NSURLRequestReloadIgnoringLocalCacheData;
  [request setValue:@"1" forHTTPHeaderField:@"X-A"];

  NSData* archive = [NSKeyedArchiver archivedDataWithRootObject:request requiringSecureCoding:YES error:NULL];
  NSMutableURLRequest* loaded = [NSKeyedUnarchiver unarchivedObjectOfClass:[NSMutableURLRequest class]
                                                                  fromData:archive
                                                                     error:NULL];
  printf("request: %s %s, %lu bytes, %g s, policy %lu, field %s\n", loaded.HTTPMethod.UTF8String,
         loaded.URL.path.UTF8String, (unsigned long)loaded.HTTPBody.length, loaded.timeoutInterval,
         (unsigned long)loaded.cachePolicy, [loaded valueForHTTPHeaderField:@"x-a"].UTF8String);

  NSHTTPURLResponse* response =
      [[[NSHTTPURLResponse alloc] initWithURL:url(@"/y")
                                   statusCode:201
                                  HTTPVersion:nil
                                 headerFields:@{@"Content-Type" : @"text/plain; charset=utf-8", @"Content-Length" : @"7"}]
          autorelease];
  archive = [NSKeyedArchiver archivedDataWithRootObject:response requiringSecureCoding:YES error:NULL];
  NSHTTPURLResponse* back = [NSKeyedUnarchiver unarchivedObjectOfClass:[NSHTTPURLResponse class]
                                                              fromData:archive
                                                                 error:NULL];
  printf("response: %ld %s, %s %s, length %lld, %lu fields\n", (long)back.statusCode, back.URL.path.UTF8String,
         back.MIMEType.UTF8String, back.textEncodingName.UTF8String, back.expectedContentLength,
         (unsigned long)back.allHeaderFields.count);
}

int main(void) {
  @autoreleasepool {
    setvbuf(stdout, NULL, _IOLBF, 0);

    for (int s = 0; s < 2; s++) {
      struct sockaddr_in address = {0};
      socklen_t length = sizeof address;
      pthread_t thread;
      address.sin_family = AF_INET;
      address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
      listeners[s] = socket(AF_INET, SOCK_STREAM, 0);
      if (bind(listeners[s], (struct sockaddr*)&address, length) || listen(listeners[s], 8) ||
          getsockname(listeners[s], (struct sockaddr*)&address, &length))
        return 1;
      ports[s] = ntohs(address.sin_port);
      pthread_create(&thread, NULL, accept_all, (void*)(long)s);
    }

    redirects();
    fields();
    times();
    archives();
  }

  return 0;
}
