/* readv, writev, preadv and pwritev are one operation of the host: a datagram and an appended record stay in one
   piece, and a read returns what is there although the first vector is full. */
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

// Not declared by the old SDKs.
ssize_t preadv(int, const struct iovec*, int, off_t);
ssize_t pwritev(int, const struct iovec*, int, off_t);

#define CHECK(c)                                                                                   \
  do {                                                                                             \
    if (!(c)) {                                                                                    \
      fprintf(stderr, "vector-io: line %d failed, errno %d\n", __LINE__, errno);                   \
      return 1;                                                                                    \
    }                                                                                              \
  } while (0)

enum { THREADS = 4, LINES = 300 };

static const char* path = "vector-io.tmp";

static void* append(void* arg) {
  int fd = open(path, O_WRONLY | O_APPEND);
  char head[8], tail[] = "-tail\n";
  snprintf(head, sizeof head, "%d", (int)(long)arg);
  struct iovec v[2] = {{head, strlen(head)}, {tail, 6}};

  for (int i = 0; i < LINES; i++)
    if (writev(fd, v, 2) != (ssize_t)(strlen(head) + 6))
      return (void*)1;

  close(fd);
  return 0;
}

int main(void) {
  int p[2], s[2];
  char a[4], b[64];
  struct iovec v[2] = {{a, 4}, {b, 64}};
  struct iovec w[3] = {{"head", 4}, {"", 0}, {"body", 4}};

  /* A datagram socket: one datagram per call. */
  CHECK(socketpair(AF_UNIX, SOCK_DGRAM, 0, s) == 0);
  CHECK(writev(s[0], w, 3) == 8);
  CHECK(recv(s[1], b, 64, 0) == 8 && !memcmp(b, "headbody", 8));
  CHECK(send(s[0], "headONE", 7, 0) == 7 && send(s[0], "TWO", 3, 0) == 3);
  CHECK(readv(s[1], v, 2) == 7 && !memcmp(a, "head", 4) && !memcmp(b, "ONE", 3));
  CHECK(recv(s[1], b, 64, 0) == 3);

  /* Data that ends with the first vector: no wait for more. */
  CHECK(pipe(p) == 0 && write(p[1], "head", 4) == 4);
  CHECK(readv(p[0], v, 2) == 4 && !memcmp(a, "head", 4));
  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, s) == 0 && write(s[0], "head", 4) == 4);
  CHECK(readv(s[1], v, 2) == 4);

  /* Appended lines of two vectors from several threads do not mix. */
  int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0600);
  CHECK(fd >= 0);
  pthread_t t[THREADS];

  for (long i = 0; i < THREADS; i++)
    CHECK(pthread_create(&t[i], 0, append, (void*)i) == 0);

  for (int i = 0; i < THREADS; i++) {
    void* r;
    CHECK(pthread_join(t[i], &r) == 0 && !r);
  }

  FILE* f = fopen(path, "r");
  char line[64];
  int lines = 0;
  CHECK(f);

  while (fgets(line, sizeof line, f)) {
    CHECK(strlen(line) == 7 && !strcmp(line + 1, "-tail\n"));
    lines++;
  }

  fclose(f);
  CHECK(lines == THREADS * LINES);

  /* With an offset, and the errors. */
  CHECK(pwritev(fd, w, 3, 1) == 8);
  CHECK(preadv(fd, v, 2, 1) == 68 && !memcmp(a, "head", 4) && !memcmp(b, "body", 4));
  errno = 0;
  CHECK(preadv(fd, v, 2, -1) == -1 && errno == EINVAL);
  CHECK(preadv(p[0], v, 2, 0) == -1 && errno == ESPIPE);
  CHECK(readv(fd, v, -1) == -1 && errno == EINVAL);
  CHECK(writev(fd, v, 1025) == -1 && errno == EINVAL);
  CHECK(readv(fd, v, 0) == -1 && errno == EINVAL);
  CHECK(writev(fd, v, 0) == -1 && errno == EINVAL);
  struct iovec bad[2] = {{a, 4}, {(void*)1, 4}};
  CHECK(writev(fd, bad, 2) == -1 && errno == EFAULT);
  CHECK(readv(-1, v, 2) == -1 && errno == EBADF);
  struct iovec big[2] = {{b, (size_t)INT_MAX}, {b, 2}};
  CHECK(writev(fd, big, 2) == -1 && errno == EINVAL);

  close(fd);
  unlink(path);
  puts("ok");
  return 0;
}
