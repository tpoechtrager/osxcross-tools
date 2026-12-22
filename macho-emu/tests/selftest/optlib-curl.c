// A program that links /usr/lib/libcurl.4.dylib (OPTLIBS=curl): requests to an HTTP server that the program runs on a
// thread of its own, with the easy and the multi interface, a POST, a compressed answer and errors. The exit code is
// the number of the first failed check.
#include <arpa/inet.h>
#include <curl/curl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int n;
#define CHECK(c)   \
  do {             \
    n++;           \
    if (!(c))      \
      return n;    \
  } while (0)

static const unsigned char gz[] = {31,  139, 8,   0,   0,   0,  0,   0,   2,   255, 75,  206, 207, 45,  40,
                                   74,  45,  46,  78,  77,  81, 200, 72,  205, 201, 201, 231, 2,   0,   43,
                                   137, 147, 16,  17,  0,   0,  0};
#define REQUESTS 4

static void* serve(void* arg) {
  int ls = *(int*)arg;

  for (int i = 0; i < REQUESTS; i++) {
    int s = accept(ls, 0, 0);
    char req[4096] = "", head[256], *end = 0;
    size_t len = 0;
    ssize_t r;

    while (!end && len < sizeof req - 1 && (r = read(s, req + len, sizeof req - 1 - len)) > 0) {
      req[len += r] = 0;
      end = strstr(req, "\r\n\r\n");
    }
    if (!end) {
      close(s);
      continue;
    }
    const char* body = "hello from the server\n";
    size_t bodyLen = strlen(body);
    const char* extra = "";
    const char* status = "200 OK";
    if (!strncmp(req, "POST ", 5)) {
      char* cl = strstr(req, "Content-Length: ");
      size_t want = cl ? (size_t)atoi(cl + 16) : 0;
      while (strlen(end + 4) < want && (r = read(s, req + len, sizeof req - 1 - len)) > 0)
        req[len += r] = 0;
      body = end + 4;
      bodyLen = strlen(body);
    } else if (!strncmp(req, "GET /gzip ", 10)) {
      body = (const char*)gz;
      bodyLen = sizeof gz;
      extra = "Content-Encoding: gzip\r\n";
    } else if (!strncmp(req, "GET /missing ", 13)) {
      status = "404 Not Found";
    }
    int h = snprintf(head, sizeof head, "HTTP/1.1 %s\r\nContent-Length: %zu\r\nConnection: close\r\n%s\r\n", status,
                     bodyLen, extra);
    if (write(s, head, h) == h)
      (void)!write(s, body, bodyLen);
    close(s);
  }
  return 0;
}

static char got[1024];

static size_t collect(char* p, size_t size, size_t count, void* d) {
  (void)d;
  strncat(got, p, size * count);
  return size * count;
}

int main(void) {
  int ls = socket(AF_INET, SOCK_STREAM, 0);
  struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  socklen_t alen = sizeof a;
  CHECK(ls >= 0 && !bind(ls, (void*)&a, sizeof a) && !listen(ls, 4) && !getsockname(ls, (void*)&a, &alen));
  pthread_t t;
  CHECK(!pthread_create(&t, 0, serve, &ls));
  unsetenv("http_proxy");
  unsetenv("all_proxy");
  unsetenv("ALL_PROXY");

  CHECK(curl_global_init(CURL_GLOBAL_ALL) == CURLE_OK);
  CURL* c = curl_easy_init();
  CHECK(c);
  char url[128];
  int port = ntohs(a.sin_port);
  snprintf(url, sizeof url, "http://127.0.0.1:%d/", port);
  curl_easy_setopt(c, CURLOPT_URL, url);
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, collect);
  curl_easy_setopt(c, CURLOPT_TIMEOUT, 60L);
  CHECK(curl_easy_perform(c) == CURLE_OK && !strcmp(got, "hello from the server\n"));
  long code = 0;
  CHECK(curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code) == CURLE_OK && code == 200);

  got[0] = 0;
  curl_easy_setopt(c, CURLOPT_POSTFIELDS, "field=value");
  CHECK(curl_easy_perform(c) == CURLE_OK && !strcmp(got, "field=value"));

  got[0] = 0;
  snprintf(url, sizeof url, "http://127.0.0.1:%d/gzip", port);
  curl_easy_setopt(c, CURLOPT_URL, url);
  curl_easy_setopt(c, CURLOPT_HTTPGET, 1L);
  curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");
  CHECK(curl_easy_perform(c) == CURLE_OK && !strcmp(got, "compressed hello\n"));

  got[0] = 0;
  snprintf(url, sizeof url, "http://localhost:%d/missing", port);
  curl_easy_setopt(c, CURLOPT_URL, url);
  curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
  CURLM* m = curl_multi_init();
  CHECK(m && curl_multi_add_handle(m, c) == CURLM_OK);
  int running = 1, left = 0;
  while (running) {
    CHECK(curl_multi_perform(m, &running) == CURLM_OK);
    n--;
    if (running)
      curl_multi_wait(m, 0, 0, 1000, 0);
  }
  CURLMsg* msg = curl_multi_info_read(m, &left);
  CHECK(msg && msg->data.result == CURLE_HTTP_RETURNED_ERROR);
  curl_multi_remove_handle(m, c);
  curl_multi_cleanup(m);

  // No TLS in this library.
  curl_easy_setopt(c, CURLOPT_URL, "https://127.0.0.1/");
  CHECK(curl_easy_perform(c) == CURLE_UNSUPPORTED_PROTOCOL);
  curl_easy_cleanup(c);
  curl_global_cleanup();
  pthread_join(t, 0);
  close(ls);
  return 0;
}
