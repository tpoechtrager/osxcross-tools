/* What a program sees when the other end is closed (poll on a pipe, read on a pty), the credentials of the peer of a local
   socket, and the errors of a rwlock. The .expected file is the output on macOS 27. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/ucred.h>
#include <sys/un.h>
#include <unistd.h>

#ifndef SOL_LOCAL /* of <sys/un.h>, not in old SDKs */
#define SOL_LOCAL 0
#endif
#ifndef LOCAL_PEERPID
#define LOCAL_PEERPID 2
#endif

int main(void) {
  int p[2], master, slave;
  char buf[8];
  struct pollfd pfd;
  struct xucred cred;
  pid_t pid = 0;
  socklen_t len;
  pthread_rwlock_t lock = PTHREAD_RWLOCK_INITIALIZER;

  pipe(p);
  close(p[1]);
  pfd = (struct pollfd){p[0], POLLIN, 0};
  printf("poll %d", poll(&pfd, 1, 1000));
  printf(" %#x\n", pfd.revents);

  master = posix_openpt(O_RDWR | O_NOCTTY);
  if (master < 0 || grantpt(master) || unlockpt(master) || (slave = open(ptsname(master), O_RDWR | O_NOCTTY)) < 0) {
    printf("no pty\n");
    return 1;
  }
  close(slave);
  printf("read %d\n", (int)read(master, buf, sizeof buf));

  socketpair(AF_UNIX, SOCK_STREAM, 0, p);
  len = sizeof cred;
  printf("LOCAL_PEERCRED %d", getsockopt(p[0], SOL_LOCAL, LOCAL_PEERCRED, &cred, &len));
  printf(" %d %d %d\n", (int)len, cred.cr_uid == geteuid(), cred.cr_groups[0] == getegid());
  len = sizeof pid;
  printf("LOCAL_PEERPID %d", getsockopt(p[0], SOL_LOCAL, LOCAL_PEERPID, &pid, &len));
  printf(" %d %d\n", (int)len, pid == getpid());

  pthread_rwlock_wrlock(&lock);
  printf("rdlock %d\n", pthread_rwlock_rdlock(&lock) == EDEADLK);
  printf("wrlock %d\n", pthread_rwlock_wrlock(&lock) == EDEADLK);
  printf("destroy %d\n", pthread_rwlock_destroy(&lock) == EBUSY);
  pthread_rwlock_unlock(&lock);
  printf("destroy %d\n", pthread_rwlock_destroy(&lock));
  return 0;
}
