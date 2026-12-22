/* Threads that make calls on files at the same time: both ends of a FIFO are opened at once, reads into memory that
   another thread unmaps, and the errors for memory that is not mapped. */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { printf("line %d: %s, errno %d\n", __LINE__, #x, errno); exit(1); } } while (0)
enum { BLOCK = 256 * 1024, ROUNDS = 100 };

static char fifo[64], file[64];
static char* volatile target;
static volatile int done;
static int fd;
static char* buffers[4][2];

static void* open_reader(void* a) {
  char b[4] = "";
  int f = open(fifo, O_RDONLY);

  (void)a;
  CHECK(f >= 0);
  CHECK(read(f, b, 4) == 3 && !strcmp(b, "abc"));
  close(f);
  return 0;
}

/* Reads into the mapping of the main thread, which may be gone. */
static void* reader(void* a) {
  int into = (int)(long)a;

  while (!done) {
    char* p = target;
    ssize_t n;

    if (!p)
      continue;
    n = into ? pread(fd, p, BLOCK, 0) : pwrite(fd, p, BLOCK, BLOCK);
    CHECK(n == BLOCK || (n >= 0 && n < BLOCK) || (n == -1 && errno == EFAULT));
  }

  return 0;
}

/* Reads its own part of the file into its own memory. */
static void* part(void* a) {
  long id = (long)a;
  char *p = buffers[id][0], *q = buffers[id][1];

  memset(p, 'a' + (int)id, BLOCK);
  for (int i = 0; i < ROUNDS; i++) {
    p[i] ^= 1;
    CHECK(pwrite(fd, p, BLOCK, (off_t)(2 + id) * BLOCK) == BLOCK);
    CHECK(pread(fd, q, BLOCK, (off_t)(2 + id) * BLOCK) == BLOCK);
    CHECK(!memcmp(p, q, BLOCK));
  }

  return 0;
}

int main(void) {
  pthread_t t[6];
  char* gone;
  int f;

  snprintf(file, sizeof file, "thr-files.%d", (int)getpid());

  if (getenv("FIFO")) {
    snprintf(fifo, sizeof fifo, "thr-files.%d.fifo", (int)getpid());
    CHECK(!mkfifo(fifo, 0600));
    CHECK(!pthread_create(&t[0], 0, open_reader, 0));
    usleep(20000);
    f = open(fifo, O_WRONLY);
    CHECK(f >= 0 && write(f, "abc", 3) == 3);
    CHECK(!pthread_join(t[0], 0) && !close(f) && !unlink(fifo));
  }

  fd = open(file, O_RDWR | O_CREAT | O_TRUNC, 0600);
  CHECK(fd >= 0 && !unlink(file) && !ftruncate(fd, 2 * BLOCK));

  /* Allocated before the mappings below: the readers may still write where those were, so nothing of the other
     threads must come to lie there. */
  for (int i = 0; i < 4; i++)
    CHECK((buffers[i][0] = malloc(BLOCK)) && (buffers[i][1] = malloc(BLOCK)));

  gone = mmap(0, BLOCK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  CHECK(gone != MAP_FAILED && !munmap(gone, BLOCK));
  errno = 0;
  CHECK(pread(fd, gone, 100, 0) == -1 && errno == EFAULT);
  errno = 0;
  CHECK(pwrite(fd, gone, 100, 0) == -1 && errno == EFAULT);
  errno = 0;
  CHECK(read(fd, gone, 100) == -1 && errno == EFAULT);
  errno = 0;
  CHECK(write(fd, gone, 100) == -1 && errno == EFAULT);

  for (long i = 0; i < 4; i++)
    CHECK(!pthread_create(&t[i], 0, part, (void*)i));
  for (long i = 4; i < 6; i++)
    CHECK(!pthread_create(&t[i], 0, reader, (void*)(i - 4)));

  for (int i = 0; i < ROUNDS; i++) {
    char *p = mmap(0, BLOCK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0), *q;

    CHECK(p != MAP_FAILED);
    target = p;
    usleep(100);
    target = 0;
    CHECK(!munmap(p, BLOCK));
    /* New memory is zero and stays so: no late data of a read into the old mapping. */
    q = mmap(0, BLOCK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    CHECK(q != MAP_FAILED);
    if (q != p)
      for (int k = 0; k < BLOCK; k += 512)
        CHECK(!q[k]);
    CHECK(!munmap(q, BLOCK));
  }

  done = 1;
  for (int i = 0; i < 6; i++)
    CHECK(!pthread_join(t[i], 0));
  printf("ok\n");
  return 0;
}
