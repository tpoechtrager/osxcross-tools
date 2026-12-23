/* The address of a Unix socket below /private/tmp, which is /tmp. The .expected file is the output on macOS 27. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

int main(void) {
  char dir[] = "/tmp/private-socket.XXXXXX";
  struct sockaddr_un a = {.sun_family = AF_UNIX};
  int s = socket(AF_UNIX, SOCK_STREAM, 0), c = socket(AF_UNIX, SOCK_STREAM, 0);

  if (!mkdtemp(dir))
    return 1;
  snprintf(a.sun_path, sizeof a.sun_path, "/private%s/s", dir);
  printf("bind %d\n", bind(s, (struct sockaddr*)&a, sizeof a));
  printf("listen %d\n", listen(s, 1));
  printf("connect %d\n", connect(c, (struct sockaddr*)&a, sizeof a));
  printf("in /tmp: %d\n", access(a.sun_path + strlen("/private"), F_OK));
  unlink(a.sun_path);
  rmdir(dir);
  return 0;
}
