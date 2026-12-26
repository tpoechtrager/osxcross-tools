/* Pseudo terminals: openpty, forkpty, the controlling terminal and process groups. */
//--- pty.c
/* Pseudo terminals: posix_openpt, grantpt, unlockpt, ptsname, openpty, forkpty, login_tty, termios, window size and the
   terminal functions. The expected output is what macOS 26 prints. The names of the slaves differ (/dev/ttysNNN,
   /dev/pts/N), so only their directories are checked. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#include <util.h>

static int name_ok(const char* n) {
  return n && (strncmp(n, "/dev/ttys", 9) == 0 || strncmp(n, "/dev/pts/", 9) == 0);
}

static void print_termios(const char* what, const struct termios* t) {
  printf("%s: i %lx o %lx c %lx l %lx min %d time %d intr %d eof %d ispeed %lu ospeed %lu\n", what, (unsigned long)t->c_iflag,
         (unsigned long)t->c_oflag, (unsigned long)t->c_cflag, (unsigned long)t->c_lflag, t->c_cc[VMIN], t->c_cc[VTIME],
         t->c_cc[VINTR], t->c_cc[VEOF], (unsigned long)t->c_ispeed, (unsigned long)t->c_ospeed);
}

/* Reads what is available now, with a short wait. */
static ssize_t read_some(int fd, char* buf, size_t n) {
  fd_set set;
  struct timeval tv = {2, 0};

  FD_ZERO(&set);
  FD_SET(fd, &set);

  if (select(fd + 1, &set, NULL, NULL, &tv) <= 0)
    return -1;
  return read(fd, buf, n);
}

static void show_data(const char* what, int fd) {
  char buf[64];
  ssize_t n = read_some(fd, buf, sizeof buf - 1);

  if (n < 0) {
    printf("%s: nothing\n", what);
    return;
  }

  printf("%s: %zd bytes:", what, n);
  for (ssize_t i = 0; i < n; i++)
    printf(" %02x", (unsigned char)buf[i]);
  printf("\n");
}

int main(void) {
  struct termios t, u;
  struct winsize ws;
  int master = posix_openpt(O_RDWR | O_NOCTTY), slave;

  printf("posix_openpt: %s\n", master >= 0 ? "ok" : "failed");
  printf("grantpt %d unlockpt %d\n", grantpt(master), unlockpt(master));

  char* name = ptsname(master);
  char again[128];

  printf("ptsname: %s\n", name_ok(name) ? "ok" : "bad");
  printf("ptsname_r: %d %s\n", ptsname_r(master, again, sizeof again), name && strcmp(name, again) == 0 ? "same" : "different");
  printf("ptsname_r small buffer: %d\n", ptsname_r(master, again, 3));

  slave = open(name, O_RDWR | O_NOCTTY);
  printf("open slave: %s, isatty slave %d\n", slave >= 0 ? "ok" : "failed", isatty(slave));

  /* known attributes: the defaults of the systems differ */
  memset(&t, 0, sizeof t);
  t.c_iflag = ICRNL | IXON;
  t.c_oflag = OPOST | ONLCR;
  t.c_cflag = CS8 | CREAD | CLOCAL;
  t.c_lflag = ECHO | ECHOE | ICANON | ISIG | IEXTEN;
  t.c_cc[VMIN] = 1;
  t.c_cc[VTIME] = 0;
  t.c_cc[VINTR] = 3;
  t.c_cc[VEOF] = 4;
  t.c_cc[VERASE] = 127;
  t.c_cc[VKILL] = 21;
  cfsetspeed(&t, B9600);
  printf("tcsetattr: %d\n", tcsetattr(slave, TCSANOW, &t));
  memset(&u, 0, sizeof u);
  printf("tcgetattr: %d\n", tcgetattr(slave, &u));
  print_termios("read back", &u);
  printf("cc: erase %d kill %d same as set %d\n", u.c_cc[VERASE], u.c_cc[VKILL], u.c_cc[VERASE] == 127 && u.c_cc[VKILL] == 21);

  t.c_lflag &= ~(ECHO | ECHOE);
  t.c_cflag = CS8 | CREAD | CLOCAL | HUPCL; /* Linux keeps a pseudo terminal at 8 bits without parity */
  cfsetspeed(&t, B115200);
  printf("tcsetattr drain: %d\n", tcsetattr(slave, TCSADRAIN, &t));
  tcgetattr(slave, &u);
  print_termios("second", &u);
  printf("speed: in %lu out %lu\n", (unsigned long)cfgetispeed(&u), (unsigned long)cfgetospeed(&u));
  printf("tcsetattr bad action: %d errno %d\n", tcsetattr(slave, 7, &t), errno);

  /* cooked mode with echo off: the line ends at the newline; the output has its newline converted */
  t.c_lflag = ICANON | ISIG;
  t.c_cflag = CS8 | CREAD | CLOCAL;
  tcsetattr(slave, TCSANOW, &t);
  write(master, "hi\n", 3);
  show_data("slave reads", slave);
  write(slave, "a\n", 2);
  show_data("master reads", master);

  /* raw mode */
  cfmakeraw(&t);
  print_termios("cfmakeraw", &t);
  tcsetattr(slave, TCSANOW, &t);
  write(master, "xy", 2);
  show_data("raw slave reads", slave);
  write(slave, "z\n", 2);
  show_data("raw master reads", master);

  /* window size */
  memset(&ws, 0, sizeof ws);
  ws.ws_row = 30;
  ws.ws_col = 100;
  printf("TIOCSWINSZ: %d\n", ioctl(master, TIOCSWINSZ, &ws));
  memset(&ws, 0, sizeof ws);
  printf("TIOCGWINSZ: %d %d x %d\n", ioctl(slave, TIOCGWINSZ, &ws), ws.ws_row, ws.ws_col);

  printf("tcflush %d tcdrain %d\n", tcflush(slave, TCIOFLUSH), tcdrain(slave));
  close(slave);
  close(master);

  /* openpty with attributes and a window size */
  {
    int m, s;
    char nm[128] = "";
    struct termios in = t;

    ws.ws_row = 24;
    ws.ws_col = 80;
    printf("openpty: %d\n", openpty(&m, &s, nm, &in, &ws));
    printf("name %s, isatty %d\n", name_ok(nm) ? "ok" : "bad", isatty(s));
    tcgetattr(s, &u);
    print_termios("openpty termios", &u);
    memset(&ws, 0, sizeof ws);
    ioctl(m, TIOCGWINSZ, &ws);
    printf("window %d x %d\n", ws.ws_row, ws.ws_col);

    int m2, s2;

    printf("openpty without arguments: %d\n", openpty(&m2, &s2, NULL, NULL, NULL));
    close(m2);
    close(s2);
    close(m);
    close(s);
  }

  /* errors */
  {
    int fds[2];

    pipe(fds);
    printf("grantpt on a pipe: %d errno %d\n", grantpt(fds[0]), errno);
    printf("ptsname on a pipe: %s errno %d\n", ptsname(fds[0]) ? "name" : "NULL", errno);
    printf("tcgetattr on a pipe: %d errno %d\n", tcgetattr(fds[0], &u), errno);
    printf("isatty on a pipe: %d\n", isatty(fds[0]));
    close(fds[0]);
    close(fds[1]);
  }

  return 0;
}
//--- pty.expected
posix_openpt: ok
grantpt 0 unlockpt 0
ptsname: ok
ptsname_r: 0 same
ptsname_r small buffer: -1
open slave: ok, isatty slave 1
tcsetattr: 0
tcgetattr: 0
read back: i 300 o 3 c 8b00 l 58a min 1 time 0 intr 3 eof 4 ispeed 9600 ospeed 9600
cc: erase 127 kill 21 same as set 1
tcsetattr drain: 0
second: i 300 o 3 c cb00 l 580 min 1 time 0 intr 3 eof 4 ispeed 115200 ospeed 115200
speed: in 115200 out 115200
tcsetattr bad action: -1 errno 22
slave reads: 3 bytes: 68 69 0a
master reads: 3 bytes: 61 0d 0a
cfmakeraw: i 1 o 2 c 8b00 l 0 min 1 time 0 intr 3 eof 4 ispeed 115200 ospeed 115200
raw slave reads: 2 bytes: 78 79
raw master reads: 2 bytes: 7a 0a
TIOCSWINSZ: 0
TIOCGWINSZ: 0 30 x 100
tcflush 0 tcdrain 0
openpty: 0
name ok, isatty 1
openpty termios: i 1 o 2 c 8b00 l 0 min 1 time 0 intr 3 eof 4 ispeed 115200 ospeed 115200
window 24 x 80
openpty without arguments: 0
grantpt on a pipe: -1 errno 25
ptsname on a pipe: NULL errno 25
tcgetattr on a pipe: -1 errno 25
isatty on a pipe: 0
//--- pty-fork.c
/* forkpty with a program that writes to its standard output. The expected output is what macOS 26 prints. */
#include <stdio.h>
#include <stdlib.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <unistd.h>
#include <util.h>

int main(void) {
  int m;
  pid_t pid = forkpty(&m, NULL, NULL, NULL);

  if (pid == 0) {
    execl("/bin/echo", "echo", "child", (char*)NULL);
    _exit(127);
  }

  printf("forkpty: %s\n", pid > 0 ? "parent" : "failed");

  fd_set set;
  struct timeval tv = {2, 0};
  char buf[64];

  FD_ZERO(&set);
  FD_SET(m, &set);

  if (select(m + 1, &set, NULL, NULL, &tv) > 0) {
    ssize_t n = read(m, buf, sizeof buf);

    printf("child output: %zd bytes:", n);
    for (ssize_t i = 0; i < n; i++)
      printf(" %02x", (unsigned char)buf[i]);
    printf("\n");
  }

  int status = -1;

  waitpid(pid, &status, 0);
  printf("child status %d\n", status);
  close(m);
  return 0;
}
//--- pty-fork.expected
forkpty: parent
child output: 7 bytes: 63 68 69 6c 64 0d 0a
child status 0
//--- pty-ctty.c
/* forkpty gives the child a new session with the slave as its controlling terminal: /dev/tty opens and the process group
   of the shell is the foreground group of the terminal. The expected output is what macOS 26 prints. */
#include <stdio.h>
#include <stdlib.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <unistd.h>
#include <util.h>

int main(void) {
  int m;
  pid_t pid = forkpty(&m, NULL, NULL, NULL);

  if (pid == 0) {
    execl("/bin/sh", "sh", "-c",
          "if (: < /dev/tty) 2>/dev/null; then echo opened; else echo not-opened; fi;"
          " p=$(ps -o pgid= -p $$); t=$(ps -o tpgid= -p $$); s=$(ps -o sess= -p $$ 2>/dev/null);"
          " if [ $p = $t ]; then echo foreground; else echo background; fi",
          (char*)NULL);
    _exit(127);
  }

  printf("forkpty: %s\n", pid > 0 ? "parent" : "failed");

  char buf[256];
  size_t total = 0;

  for (;;) {
    fd_set set;
    struct timeval tv = {3, 0};

    FD_ZERO(&set);
    FD_SET(m, &set);

    if (select(m + 1, &set, NULL, NULL, &tv) <= 0)
      break;

    ssize_t n = read(m, buf + total, sizeof buf - 1 - total);

    if (n <= 0)
      break;
    total += (size_t)n;
  }

  buf[total] = 0;
  for (size_t i = 0; i < total; i++)
    if (buf[i] == '\r')
      buf[i] = ' ';
  printf("child said: %s", buf);

  int status = -1;

  waitpid(pid, &status, 0);
  printf("child status %d\n", status);
  return 0;
}
//--- pty-ctty.expected
forkpty: parent
child said: opened 
foreground 
child status 0
//--- pty-pgrp.c
/* tcgetpgrp and tcsetpgrp on a pseudo terminal that is not the controlling terminal of the process, and on other
   descriptors. The expected output is what macOS 26 prints. */
#include <errno.h>
#include <stdio.h>
#include <unistd.h>
#include <util.h>

static void show(const char* what, int r) {
  printf("%s: %d errno %d\n", what, r, r < 0 ? errno : 0);
}

int main(void) {
  int m, s, p[2];

  openpty(&m, &s, NULL, NULL, NULL);
  errno = 0;
  show("tcgetpgrp slave", (int)tcgetpgrp(s));
  errno = 0;
  show("tcsetpgrp slave", tcsetpgrp(s, getpgrp()));
  errno = 0;
  show("tcgetpgrp bad descriptor", (int)tcgetpgrp(999));
  pipe(p);
  errno = 0;
  show("tcgetpgrp pipe", (int)tcgetpgrp(p[0]));
  errno = 0;
  show("tcsetpgrp pipe", tcsetpgrp(p[0], getpgrp()));
  return 0;
}
//--- pty-pgrp.expected
tcgetpgrp slave: -1 errno 25
tcsetpgrp slave: -1 errno 25
tcgetpgrp bad descriptor: -1 errno 9
tcgetpgrp pipe: -1 errno 25
tcsetpgrp pipe: -1 errno 25
