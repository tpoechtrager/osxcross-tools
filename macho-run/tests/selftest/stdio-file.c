// stdio on files: modes, buffering, positions, pushback, errors, lines, and the memory and function streams.
// Exit 0 when all checks pass, else 1; stderr names the first check that failed.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

// The stdio.h of the iPhoneOS 4.2 SDK (armv6) lacks these; in the other SDKs the declarations are the same.
ssize_t getline(char**, size_t*, FILE*);
ssize_t getdelim(char**, size_t*, int, FILE*);
FILE* fmemopen(void*, size_t, const char*);
FILE* open_memstream(char**, size_t*);

#define CHECK(c)                                                  \
  do {                                                            \
    if (!(c)) {                                                   \
      fprintf(stderr, "stdio-file: line %d: %s\n", __LINE__, #c); \
      return 1;                                                   \
    }                                                             \
  } while (0)

static char path[96], path2[96];

// The bytes that a file has now, read with the descriptor functions (what has reached the file).
static long slurp(const char* p, char* buf, size_t size) {
  int fd = open(p, O_RDONLY);
  long n;

  if (fd < 0)
    return -1;
  n = read(fd, buf, size);
  close(fd);
  return n;
}

static int put_file(const char* p, const char* data) {
  int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0666);

  if (fd < 0)
    return -1;
  write(fd, data, strlen(data));
  return close(fd);
}

static int modes(void) {
  char buf[256];
  FILE* f;

  f = fopen(path, "w");
  CHECK(f);
  CHECK(fputs("hello\n", f) == 6); // Darwin returns the length
  CHECK(slurp(path, buf, sizeof buf) == 0); // fully buffered: nothing has reached the file
  CHECK(fflush(f) == 0);
  CHECK(slurp(path, buf, sizeof buf) == 6 && !memcmp(buf, "hello\n", 6));
  CHECK(fclose(f) == 0);

  f = fopen(path, "a");
  CHECK(f && ftell(f) == 6);
  CHECK(fputs("world", f) >= 0 && ftell(f) == 11);
  CHECK(fseek(f, 0, SEEK_SET) == 0);
  CHECK(fputs("!", f) >= 0); // append mode: at the end, wherever the position was
  CHECK(fclose(f) == 0);
  CHECK(slurp(path, buf, sizeof buf) == 12 && !memcmp(buf, "hello\nworld!", 12));

  CHECK(!fopen(path, "wx") && errno == EEXIST);
  CHECK(!fopen(path, "z") && errno == EINVAL);
  CHECK(!fopen("/nonexistent-dir/x", "r") && errno == ENOENT);
  CHECK(!fopen("", "r"));
  unlink(path2);
  f = fopen(path2, "wbx");
  CHECK(f && fclose(f) == 0);
  f = fopen(path2, "r+b");
  CHECK(f && fclose(f) == 0);
  f = fopen(path2, "re");
  CHECK(f && fclose(f) == 0);
  f = fopen(path2, "w+b");
  CHECK(f && fclose(f) == 0);
  unlink(path2);

  // fopen "w" truncates, "r+" does not
  f = fopen(path, "r+");
  CHECK(f && fgetc(f) == 'h');
  CHECK(fclose(f) == 0);
  CHECK(slurp(path, buf, sizeof buf) == 12);
  f = fopen(path, "w");
  CHECK(f && fclose(f) == 0);
  CHECK(slurp(path, buf, sizeof buf) == 0);
  return 0;
}

static int update(void) {
  char buf[64];
  FILE* f;

  CHECK(put_file(path, "abcdefghij") == 0);
  f = fopen(path, "r+");
  CHECK(f);
  CHECK(fgetc(f) == 'a' && fgetc(f) == 'b');
  // C needs a seek between reading and writing. Darwin writes at the end of what was read ahead without it.
  CHECK(fseek(f, 0, SEEK_CUR) == 0);
  CHECK(fputc('X', f) == 'X'); // written at 2, not after what was read ahead
  CHECK(ftell(f) == 3);
  CHECK(fseek(f, 0, SEEK_CUR) == 0);
  CHECK(fgetc(f) == 'd');
  CHECK(fseek(f, 0, SEEK_CUR) == 0);
  CHECK(fputc('Y', f) == 'Y');
  CHECK(fflush(f) == 0);
  CHECK(slurp(path, buf, sizeof buf) == 10 && !memcmp(buf, "abXdYfghij", 10));
  CHECK(fseek(f, -2, SEEK_END) == 0);
  CHECK(fgetc(f) == 'i' && ftell(f) == 9);
  CHECK(fseek(f, 1, SEEK_CUR) == 0 && ftell(f) == 10 && fgetc(f) == EOF && feof(f));
  CHECK(fseek(f, 0, SEEK_SET) == 0 && !feof(f) && fgetc(f) == 'a');
  CHECK(fclose(f) == 0);

  f = fopen(path, "w+");
  CHECK(f && fputs("one two", f) >= 0);
  rewind(f);
  CHECK(fread(buf, 1, 3, f) == 3 && !memcmp(buf, "one", 3));
  CHECK(fseek(f, 0, SEEK_CUR) == 0);
  CHECK(fputs("-", f) >= 0); // replaces the blank at 3
  CHECK(fseek(f, 0, SEEK_SET) == 0 && fgets(buf, sizeof buf, f) && !strcmp(buf, "one-two"));
  CHECK(fclose(f) == 0);

  f = fopen(path, "a+");
  CHECK(f);
  rewind(f);
  CHECK(fgetc(f) == 'o');
  CHECK(fseek(f, 0, SEEK_CUR) == 0);
  CHECK(fputs("!", f) >= 0 && fflush(f) == 0);
  CHECK(slurp(path, buf, sizeof buf) == 8 && !memcmp(buf, "one-two!", 8));
  CHECK(fgetc(f) == EOF);
  CHECK(fclose(f) == 0);
  return 0;
}

static int pushback(void) {
  char buf[400];
  FILE* f;
  int i;

  CHECK(put_file(path, "xyz\n") == 0);
  f = fopen(path, "r");
  CHECK(f);
  CHECK(ungetc('Q', f) == 'Q'); // the one that is guaranteed, before any read
  CHECK(fgetc(f) == 'Q' && fgetc(f) == 'x');
  CHECK(ungetc('x', f) == 'x' && ftell(f) == 0);
  CHECK(ungetc('a', f) == 'a' && ungetc('b', f) == 'b' && ungetc('c', f) == 'c' && ungetc('d', f) == 'd');
  CHECK(fgetc(f) == 'd' && fgetc(f) == 'c' && fgetc(f) == 'b' && fgetc(f) == 'a' && fgetc(f) == 'x');
  CHECK(fgetc(f) == 'y' && ftell(f) == 2);
  CHECK(ungetc(EOF, f) == EOF);
  for (i = 0; i < 300; i++)
    CHECK(ungetc('0' + i % 10, f) != EOF);
  for (i = 299; i >= 0; i--)
    CHECK(fgetc(f) == '0' + i % 10);
  CHECK(fgets(buf, sizeof buf, f) && !strcmp(buf, "z\n"));
  CHECK(fgetc(f) == EOF && feof(f));
  CHECK(ungetc('k', f) == 'k' && !feof(f)); // pushback clears EOF
  CHECK(fgetc(f) == 'k' && fgetc(f) == EOF);
  CHECK(fclose(f) == 0);

  return 0;
}

static int errors(void) {
  char buf[16];
  FILE* f;
  int fd;

  CHECK(put_file(path, "abc") == 0);
  f = fopen(path, "r");
  CHECK(f);
  errno = 0;
  CHECK(fputc('x', f) == EOF && errno == EBADF && ferror(f));
  clearerr(f);
  CHECK(!ferror(f));
  CHECK(fputs("x", f) == EOF && fwrite("x", 1, 1, f) == 0);
  CHECK(fprintf(f, "x") == EOF); // the error flag stays set, as in the BSD libc
  clearerr(f);
  CHECK(fread(buf, 1, 10, f) == 3 && feof(f) && !ferror(f));
  CHECK(fread(buf, 1, 10, f) == 0 && feof(f));
  CHECK(fread(buf, 0, 10, f) == 0 && fread(buf, 10, 0, f) == 0);
  // new data after the end is seen after clearerr
  fd = open(path, O_WRONLY | O_APPEND);
  CHECK(fd >= 0 && write(fd, "def", 3) == 3 && close(fd) == 0);
  clearerr(f);
  CHECK(fgetc(f) == 'd' && fread(buf, 1, 10, f) == 2);
  CHECK(fclose(f) == 0);

  f = fopen(path, "w");
  CHECK(f);
  errno = 0;
  CHECK(fgetc(f) == EOF && errno == EBADF && ferror(f));
  CHECK(fgets(buf, sizeof buf, f) == NULL);
  CHECK(fclose(f) == 0);

  f = fopen(path, "r");
  CHECK(f && fileno(f) > 2);
  fd = fileno(f);
  CHECK(fclose(f) == 0);
  CHECK(close(fd) == -1); // fclose closed it
  return 0;
}

static int positions(void) {
  char buf[64];
  fpos_t pos;
  FILE* f;

  CHECK(put_file(path, "0123456789") == 0);
  f = fopen(path, "r");
  CHECK(f);
  CHECK(ftell(f) == 0 && ftello(f) == 0);
  CHECK(fread(buf, 1, 4, f) == 4 && ftell(f) == 4);
  CHECK(fgetpos(f, &pos) == 0);
  CHECK(fseek(f, 0, SEEK_END) == 0 && ftell(f) == 10);
  CHECK(fsetpos(f, &pos) == 0 && fgetc(f) == '4');
  CHECK(fseeko(f, 2, SEEK_SET) == 0 && fgetc(f) == '2');
  CHECK(fseek(f, 2, SEEK_CUR) == 0 && fgetc(f) == '5'); // relative to the stream, not to the buffer
  CHECK(fseek(f, -1, SEEK_SET) == -1 && errno == EINVAL);
  CHECK(fseek(f, 0, 77) == -1 && errno == EINVAL);
  CHECK(fgetc(f) == '6'); // a failed seek does not move
  rewind(f);
  CHECK(ftell(f) == 0 && fgetc(f) == '0');
  CHECK(fclose(f) == 0);
  return 0;
}

static int buffering(void) {
  char buf[512], mine[32];
  FILE* f;

  f = fopen(path, "w");
  CHECK(f && setvbuf(f, NULL, _IONBF, 0) == 0);
  CHECK(fputc('a', f) == 'a');
  CHECK(slurp(path, buf, sizeof buf) == 1); // unbuffered: at once
  CHECK(fputs("bcd", f) >= 0 && slurp(path, buf, sizeof buf) == 4);
  CHECK(fclose(f) == 0);

  f = fopen(path, "w");
  CHECK(f && setvbuf(f, NULL, _IOLBF, 0) == 0);
  CHECK(fputs("ab", f) >= 0 && fputc('c', f) == 'c' && slurp(path, buf, sizeof buf) == 0);
  CHECK(fputs("d\nef", f) >= 0 && slurp(path, buf, sizeof buf) == 5); // up to the last newline
  CHECK(putc('g', f) == 'g' && putc('\n', f) == '\n' && slurp(path, buf, sizeof buf) == 9);
  CHECK(fclose(f) == 0);

  f = fopen(path, "w");
  CHECK(f && setvbuf(f, mine, _IOFBF, sizeof mine) == 0);
  CHECK(fwrite("0123456789", 1, 10, f) == 10);
  CHECK(slurp(path, buf, sizeof buf) == 0); // less than the buffer holds
  CHECK(fwrite("0123456789012345678901234567890123456789", 1, 40, f) == 40);
  CHECK(slurp(path, buf, sizeof buf) >= 32); // more than the buffer holds: written out
  CHECK(fclose(f) == 0);
  CHECK(slurp(path, buf, sizeof buf) == 50);

  // setvbuf on a stream that has read ahead keeps the position
  f = fopen(path, "r");
  CHECK(f && fgetc(f) == '0' && fgetc(f) == '1');
  CHECK(setvbuf(f, NULL, _IONBF, 0) == 0);
  CHECK(fgetc(f) == '2' && ftell(f) == 3);
  CHECK(fclose(f) == 0);
  CHECK(setvbuf(stdin, NULL, 77, 0) != 0);

  // the inline putc and getc across the end of the buffer
  {
    int i;

    f = fopen(path, "w");
    CHECK(f);
    for (i = 0; i < 20000; i++)
      CHECK(putc_unlocked('a' + i % 26, f) == 'a' + i % 26);
    CHECK(fclose(f) == 0);
    f = fopen(path, "r");
    CHECK(f);
    for (i = 0; i < 20000; i++)
      CHECK(getc_unlocked(f) == 'a' + i % 26);
    CHECK(getc_unlocked(f) == EOF && feof(f));
    CHECK(fclose(f) == 0);

    f = fopen(path, "w");
    CHECK(f && setvbuf(f, NULL, _IOLBF, 64) == 0);
    for (i = 0; i < 100; i++)
      CHECK(putc_unlocked('x', f) == 'x');
    CHECK(slurp(path, buf, sizeof buf) == 64); // a full line buffer is written out
    CHECK(putc_unlocked('\n', f) == '\n' && slurp(path, buf, sizeof buf) == 101);
    CHECK(fclose(f) == 0);
  }
  return 0;
}

static int bulk(void) {
  enum { N = 300000 };
  char* a = malloc(N);
  char* b = malloc(N);
  FILE *f, *g;
  size_t i;

  CHECK(a && b);
  for (i = 0; i < N; i++)
    a[i] = (char)(i * 7 + i / 251);
  f = fopen(path, "w");
  CHECK(f);
  CHECK(fwrite(a, 100, 1000, f) == 1000);
  CHECK(fwrite(a + 100000, 1, 5, f) == 5);
  CHECK(fwrite(a + 100005, 3, 66665, f) == 66665);
  CHECK(fclose(f) == 0);
  f = fopen(path, "r");
  CHECK(f);
  CHECK(fread(b, 1, 10, f) == 10 && !memcmp(a, b, 10));
  CHECK(fread(b + 10, 2, (N - 10) / 2, f) == (N - 10) / 2);
  CHECK(!memcmp(a, b, N));
  CHECK(fread(b, 1, 1, f) == 0 && feof(f));
  CHECK(fclose(f) == 0);

  // a short read of items: a partial item is not counted
  CHECK(put_file(path, "1234567") == 0);
  f = fopen(path, "r");
  CHECK(f && fread(b, 3, 5, f) == 2 && feof(f));
  CHECK(fclose(f) == 0);

  // fprintf and the single character functions go to the same buffer
  f = fopen(path, "w");
  CHECK(f);
  CHECK(fprintf(f, "%d-%s", 42, "x") == 4 && fputc('|', f) == '|' && fprintf(f, "%c", 'z') == 1);
  CHECK(fclose(f) == 0);
  g = fopen(path, "r");
  CHECK(g && fread(b, 1, 10, g) == 6 && !memcmp(b, "42-x|z", 6));
  CHECK(fclose(g) == 0);
  free(a);
  free(b);
  return 0;
}

static int lines(void) {
  char* line = NULL;
  size_t cap = 0, i;
  char* big = malloc(20001);
  FILE* f;
  ssize_t n;

  CHECK(big);
  memset(big, 'L', 20000);
  big[20000] = 0;
  f = fopen(path, "w");
  CHECK(f);
  fputs("first\n\nthird", f);
  fputc('\n', f);
  fputs(big, f);
  fputs("\nlast,no newline", f);
  CHECK(fclose(f) == 0);

  f = fopen(path, "r");
  CHECK(f);
  CHECK((n = getline(&line, &cap, f)) == 6 && !strcmp(line, "first\n"));
  CHECK(getline(&line, &cap, f) == 1 && !strcmp(line, "\n"));
  CHECK(getline(&line, &cap, f) == 6 && !strcmp(line, "third\n"));
  CHECK(getline(&line, &cap, f) == 20001 && !memcmp(line, big, 20000) && line[20000] == '\n' && cap >= 20002);
  CHECK(getdelim(&line, &cap, ',', f) == 5 && !strcmp(line, "last,"));
  CHECK(getline(&line, &cap, f) == 10 && !strcmp(line, "no newline"));
  CHECK(getline(&line, &cap, f) == -1 && feof(f) && !ferror(f));
  CHECK(fclose(f) == 0);

  // fgets: lines that fit, lines that do not, a last line without newline
  f = fopen(path, "r");
  CHECK(f);
  {
    char small[4];

    CHECK(fgets(small, sizeof small, f) && !strcmp(small, "fir"));
    CHECK(fgets(small, sizeof small, f) && !strcmp(small, "st\n"));
    CHECK(fgets(small, 1, f) && small[0] == 0);
    CHECK(fgets(small, sizeof small, f) && !strcmp(small, "\n"));
  }
  CHECK(fclose(f) == 0);

  // a line buffer that is NULL or too small is allocated or grown
  free(line);
  line = NULL;
  cap = 0;
  f = fopen(path, "r");
  CHECK(f && getline(&line, &cap, f) == 6 && cap >= 7);
  CHECK(getline(NULL, &cap, f) == -1 && errno == EINVAL);
  CHECK(fclose(f) == 0);
  CHECK(put_file(path, "") == 0);
  f = fopen(path, "r");
  CHECK(f && getline(&line, &cap, f) == -1 && feof(f));
  CHECK(fclose(f) == 0);
  free(line);
  free(big);
  (void)i;
  return 0;
}

static int streams(void) {
  char buf[64], *mem;
  size_t len;
  FILE *f, *g;
  int fd, i;

  // fdopen
  fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0666);
  CHECK(fd >= 0);
  f = fdopen(fd, "r+");
  CHECK(f && fileno(f) == fd);
  CHECK(fputs("via fdopen", f) >= 0 && fflush(f) == 0);
  CHECK(lseek(fd, 0, SEEK_CUR) == 10);
  CHECK(fclose(f) == 0 && write(fd, "x", 1) == -1);
  errno = 0;
  CHECK(!fdopen(99, "r") && errno == EBADF);
  CHECK(!fdopen(0, "q"));

  // fflush(NULL) writes every stream, tmpfile
  f = fopen(path, "w");
  g = fopen(path2, "w");
  CHECK(f && g && fputs("f", f) >= 0 && fputs("gg", g) >= 0);
  CHECK(slurp(path, buf, sizeof buf) == 0 && slurp(path2, buf, sizeof buf) == 0);
  CHECK(fflush(NULL) == 0);
  CHECK(slurp(path, buf, sizeof buf) == 1 && slurp(path2, buf, sizeof buf) == 2);
  CHECK(fclose(f) == 0 && fclose(g) == 0);
  unlink(path2);
  f = tmpfile();
  CHECK(f && fputs("temporary", f) >= 0);
  rewind(f);
  CHECK(fgets(buf, sizeof buf, f) && !strcmp(buf, "temporary"));
  CHECK(fclose(f) == 0);

  // freopen: another file, the same descriptor number, errors cleared
  f = fopen(path, "r");
  CHECK(f);
  fd = fileno(f);
  CHECK(fread(buf, 1, 100, f) == 1 && feof(f));
  CHECK(freopen(path2, "w", f) == f && fileno(f) == fd && !feof(f));
  CHECK(fputs("second", f) >= 0 && fclose(f) == 0);
  CHECK(slurp(path2, buf, sizeof buf) == 6);
  f = fopen(path, "r");
  CHECK(f && freopen("/nonexistent-dir/x", "r", f) == NULL);
  unlink(path2);

  // fmemopen
  memset(buf, 'x', sizeof buf);
  f = fmemopen(buf, sizeof buf, "w");
  CHECK(f);
  CHECK(fputs("hello", f) >= 0 && fflush(f) == 0 && !strcmp(buf, "hello"));
  CHECK(fprintf(f, " %d", 12) == 3 && fclose(f) == 0 && !strcmp(buf, "hello 12"));
  f = fmemopen(buf, 5, "r");
  CHECK(f && fread(buf + 20, 1, 10, f) == 5 && feof(f));
  CHECK(fseek(f, 1, SEEK_SET) == 0 && fgetc(f) == 'e' && fseek(f, 6, SEEK_SET) == -1);
  CHECK(fclose(f) == 0);
  memset(buf, 0, sizeof buf);
  strcpy(buf, "hello");
  f = fmemopen(buf, 6, "a");
  CHECK(f && fputc('!', f) == '!' && fclose(f) == 0 && !strcmp(buf, "hello!"));
  f = fmemopen(NULL, 4, "w+");
  // The stream is unbuffered, as on Darwin: what fits is stored, then the write fails.
  CHECK(f && fputs("ab", f) == 2 && ftell(f) == 2);
  CHECK(fputs("cdef", f) == EOF && ferror(f) && ftell(f) == 4);
  CHECK(fflush(f) == 0);
  fclose(f);
  // Darwin ends the data after every write, except with "b" in the mode.
  memset(buf, 'z', 16);
  strcpy(buf, "hello");
  f = fmemopen(buf, 8, "r+");
  CHECK(f && fputs("AB", f) == 2 && !memcmp(buf, "AB\0lo\0zz", 8));
  CHECK(fclose(f) == 0);
  strcpy(buf, "hello");
  f = fmemopen(buf, 8, "r+b");
  CHECK(f && fputs("AB", f) == 2 && !memcmp(buf, "ABllo\0zz", 8));
  CHECK(fclose(f) == 0);
  f = fmemopen(buf, 8, "w");
  CHECK(f && buf[0] == 0 && fputs("ABCDEFGH", f) == 8 && !memcmp(buf, "ABCDEFGH", 8) && fclose(f) == 0);

  // open_memstream
  mem = NULL;
  f = open_memstream(&mem, &len);
  CHECK(f);
  for (i = 0; i < 1000; i++)
    CHECK(fprintf(f, "line %d\n", i) > 0);
  CHECK(fflush(f) == 0 && len == strlen(mem) && len > 6000 && !strncmp(mem, "line 0\nline 1\n", 14));
  CHECK(fseek(f, 5, SEEK_SET) == 0 && fputs("X", f) >= 0 && fclose(f) == 0);
  CHECK(len == 6 && mem[5] == 'X');
  free(mem);

  return 0;
}

struct cookie {
  char data[64];
  int pos, len, closed;
};

static int cr(void* c, char* b, int n) {
  struct cookie* k = c;

  if (n > k->len - k->pos)
    n = k->len - k->pos;
  memcpy(b, k->data + k->pos, (size_t)n);
  k->pos += n;
  return n;
}

static int cw(void* c, const char* b, int n) {
  struct cookie* k = c;

  memcpy(k->data + k->len, b, (size_t)n);
  k->len += n;
  return n;
}

static fpos_t cs(void* c, fpos_t off, int w) {
  struct cookie* k = c;

  k->pos = (int)(w == SEEK_SET ? off : w == SEEK_CUR ? k->pos + off : k->len + off);
  return k->pos;
}

static int cc(void* c) {
  ((struct cookie*)c)->closed = 1;
  return 0;
}

static int cookies(void) {
  struct cookie k;
  FILE* f;
  char buf[32];

  memset(&k, 0, sizeof k);
  f = funopen(&k, cr, cw, cs, cc);
  CHECK(f && fileno(f) == -1);
  CHECK(fputs("one\ntwo\n", f) >= 0 && k.len == 0 && fflush(f) == 0 && k.len == 8);
  CHECK(fseek(f, 4, SEEK_SET) == 0 && fgets(buf, sizeof buf, f) && !strcmp(buf, "two\n"));
  CHECK(fclose(f) == 0 && k.closed);
  CHECK(!funopen(&k, NULL, NULL, NULL, NULL) && errno == EINVAL);
  return 0;
}

static int removing(void) {
  char dir[112];

  snprintf(dir, sizeof dir, "%s-dir", path);
  CHECK(put_file(path, "x") == 0);
  CHECK(remove(path) == 0 && !fopen(path, "r"));
  CHECK(remove(path) == -1 && errno == ENOENT);
  CHECK(mkdir(dir, 0700) == 0);
  CHECK(remove(dir) == 0);
  CHECK(!fopen(dir, "r"));
  return 0;
}

static int redirect(void) {
  char buf[64];

  CHECK(freopen(path, "w", stdout) == stdout);
  CHECK(fileno(stdout) == 1);
  printf("to the file %d\n", 7);
  puts("second");
  putchar('c');
  fflush(stdout);
  CHECK(slurp(path, buf, sizeof buf) == 22 && !memcmp(buf, "to the file 7\nsecond\nc", 22));
  return 0;
}

int main(void) {
  int (*tests[])(void) = {modes, update, pushback, errors, positions, buffering, bulk, lines, streams, cookies, removing, redirect};
  size_t i;

  snprintf(path, sizeof path, "/tmp/macho-run-stdio-%d-a", (int)getpid());
  snprintf(path2, sizeof path2, "/tmp/macho-run-stdio-%d-b", (int)getpid());

  for (i = 0; i < sizeof tests / sizeof *tests; i++) {
    int r = tests[i]();

    if (r) {
      fprintf(stderr, "stdio-file: part %d failed\n", (int)i);
      unlink(path);
      unlink(path2);
      return r;
    }
  }

  unlink(path);
  unlink(path2);
  return 0;
}
