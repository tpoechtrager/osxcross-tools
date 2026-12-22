// An HTTPS request with the libcurl of OPTLIBS=curl, against the servers of tls-server.py. Arguments: the URL and
// optionally a CA file for CURLOPT_CAINFO. Verification is left at its default. The exit code is the CURLcode, or 200
// when the answer is wrong.
#include <curl/curl.h>
#include <stdio.h>
#include <string.h>

static char body[64];
static size_t got;

static size_t take(char* data, size_t size, size_t n, void* arg) {
  (void)arg;
  if (got + size * n < sizeof body) {
    memcpy(body + got, data, size * n);
    got += size * n;
  }
  return size * n;
}

int main(int argc, char** argv) {
  char error[CURL_ERROR_SIZE] = "";
  CURL* c = curl_easy_init();
  if (!c || argc < 2)
    return 201;
  curl_easy_setopt(c, CURLOPT_URL, argv[1]);
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, take);
  curl_easy_setopt(c, CURLOPT_ERRORBUFFER, error);
  curl_easy_setopt(c, CURLOPT_NOPROXY, "*");
  if (argc > 2)
    curl_easy_setopt(c, CURLOPT_CAINFO, argv[2]);
  CURLcode r = curl_easy_perform(c);
  fprintf(stderr, "%s\n", r ? error : "ok");
  curl_easy_cleanup(c);
  if (!r && strcmp(body, "hello tls\n"))
    return 200;
  return (int)r;
}
