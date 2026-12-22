/* Four threads that spend most of their time in the C library (snprintf, qsort, strtol, strtod, malloc), with short
   turns (--slice 1000). A turn that ends inside the C library goes on until the thread leaves it; when that took a run
   of the CPU per 200 instructions, this needed more than 30 s under Unicorn instead of about 1 s. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ROUNDS 25
#define N 400

static int cmp(const void* a, const void* b)
{
  int x = *(const int*)a, y = *(const int*)b;
  return (x > y) - (x < y);
}

static void* work(void* arg)
{
  long id = (long)arg, sum = 0;
  char buf[4096];

  for (int r = 0; r < ROUNDS; r++)
    {
      int* v = malloc(N * sizeof *v);
      size_t len = 0;

      for (int i = 0; i < N; i++)
        v[i] = (int)((i * 7919 + r * 104729 + id) % 100003);
      qsort(v, N, sizeof *v, cmp);
      for (int i = 0; i < 64 && len < sizeof buf - 32; i++)
        len += (size_t)snprintf(buf + len, sizeof buf - len, "%d %.3f ", v[i * 6], v[i * 6] / 7.0);
      for (char* p = buf; *p;)
        {
          char* end;
          sum += strtol(p, &end, 10);
          p = end + strspn(end, " ");
          strtod(p, &end);
          p = end + strspn(end, " ");
        }
      for (int i = 1; i < N; i++)
        if (v[i - 1] > v[i])
          return (void*)-1L;
      free(v);
    }
  return (void*)sum;
}

int main(void)
{
  pthread_t t[4];
  long sums[4];

  for (long i = 0; i < 4; i++)
    pthread_create(&t[i], 0, work, (void*)i);
  for (int i = 0; i < 4; i++)
    {
      void* r;
      pthread_join(t[i], &r);
      sums[i] = (long)r;
    }
  for (int i = 0; i < 4; i++)
    if (sums[i] <= 0)
      {
        printf("thread %d: wrong result\n", i);
        return 1;
      }
  puts("thr-libc-turns ok");
  return 0;
}
