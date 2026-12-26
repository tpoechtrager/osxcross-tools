/* An accepted socket has SO_NOSIGPIPE of the listening socket, as on macOS. */
#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

int main(void) {
  struct sockaddr_un name = {.sun_family = AF_UNIX};
  int on = 1, value = 0;
  socklen_t size = sizeof value;

  strcpy(name.sun_path, "accept-nosigpipe.sock");
  unlink(name.sun_path);

  int server = socket(AF_UNIX, SOCK_STREAM, 0), client = socket(AF_UNIX, SOCK_STREAM, 0);

  if (setsockopt(server, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on) || bind(server, (struct sockaddr*)&name, sizeof name) ||
      listen(server, 1) || connect(client, (struct sockaddr*)&name, sizeof name))
    return 1;

  int s = accept(server, 0, 0);

  unlink(name.sun_path);

  if (s < 0 || getsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &value, &size) || !value)
    return 2;

  close(client);

  /* SIGPIPE would end the program. */
  if (write(s, "x", 1) != -1 || errno != EPIPE)
    return 3;

  return 0;
}
