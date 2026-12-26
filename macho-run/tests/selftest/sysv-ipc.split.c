//--- sysv-ipc.c
/* System V semaphores, shared memory and message queues. */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/sem.h>
#include <sys/shm.h>
#include <unistd.h>

#ifndef __APPLE__ /* the reference run on Linux */
union semun {
  int val;
  struct semid_ds* buf;
  unsigned short* array;
};
#endif

static const char* err(void) {
  return errno == EAGAIN ? "EAGAIN" : errno == EEXIST ? "EEXIST" : errno == ENOENT ? "ENOENT"
         : errno == EINVAL ? "EINVAL" : errno == E2BIG ? "E2BIG" : errno == ENOMSG ? "ENOMSG"
         : errno == EIDRM ? "EIDRM" : strerror(errno);
}

#define CHECK(x) do { if ((x) == -1) { printf("line %d: %s\n", __LINE__, err()); return 1; } } while (0)
#define FAILS(x) do { errno = 0; long r_ = (long)(x); printf("%s: %ld %s\n", #x, r_, r_ == -1 ? err() : ""); } while (0)

static int sem, queue;

static int op(int num, int delta, int flags) {
  struct sembuf b = {(unsigned short)num, (short)delta, (short)flags};
  return semop(sem, &b, 1);
}

struct message {
  long type;
  char text[16];
};

static void* waiter(void* arg) {
  struct message m;

  if (op(0, -1, 0) != 0) /* blocks until main posts */
    return arg;
  if (msgrcv(queue, &m, sizeof m.text, 7, 0) != 6) /* blocks until main sends */
    return arg;
  printf("thread got %ld %s\n", m.type, m.text);
  return op(1, 1, 0) ? arg : NULL;
}

int main(void) {
  union semun u;
  struct semid_ds sds;
  unsigned short values[3] = {4, 5, 6};
  pthread_t t;
  void* result;

  int probe = semget(IPC_PRIVATE, 1, 0600);
  if (probe == -1 && errno == ENOSYS) {
    printf("limit: the kernel has no System V IPC\n");
    return 0;
  }
  CHECK(probe);
  CHECK(semctl(probe, 0, IPC_RMID));

  /* Semaphores */
  key_t key = ftok("/", 'e');
  CHECK(key);
  printf("ftok id byte %d\n", (int)((unsigned)key >> 24));
  CHECK(sem = semget(IPC_PRIVATE, 3, IPC_CREAT | 0600));
  u.val = 2;
  CHECK(semctl(sem, 0, SETVAL, u));
  printf("val %d\n", semctl(sem, 0, GETVAL));
  CHECK(op(0, -2, 0));
  FAILS(op(0, -1, IPC_NOWAIT));
  printf("pid %d\n", semctl(sem, 0, GETPID) == getpid());
  u.array = values;
  CHECK(semctl(sem, 0, SETALL, u));
  memset(values, 0, sizeof values);
  CHECK(semctl(sem, 0, GETALL, u));
  printf("all %d %d %d ncnt %d zcnt %d\n", values[0], values[1], values[2], semctl(sem, 1, GETNCNT),
         semctl(sem, 1, GETZCNT));
  u.buf = &sds;
  CHECK(semctl(sem, 0, IPC_STAT, u));
  printf("nsems %d mode %o uid %d ctime %d\n", (int)sds.sem_nsems, sds.sem_perm.mode & 0777,
         sds.sem_perm.uid == getuid(), sds.sem_ctime != 0);
  sds.sem_perm.mode = 0640;
  CHECK(semctl(sem, 0, IPC_SET, u));
  CHECK(semctl(sem, 0, IPC_STAT, u));
  printf("mode %o\n", sds.sem_perm.mode & 0777);
  FAILS(semget(IPC_PRIVATE, 0, 0600));

  /* Shared memory */
  struct shmid_ds mds;
  int shm;
  CHECK(shm = shmget(IPC_PRIVATE, 100000, IPC_CREAT | 0600));
  char* a = shmat(shm, NULL, 0);
  char* b = shmat(shm, NULL, 0);
  const char* ro = shmat(shm, NULL, SHM_RDONLY);
  printf("attached %d\n", a != (char*)-1 && b != (char*)-1 && ro != (char*)-1 && a != b);
  strcpy(a + 99990, "hello");
  printf("%s %s %d\n", b + 99990, ro + 99990, b[0]);
  CHECK(shmctl(shm, IPC_STAT, &mds));
  printf("segsz %d nattch %d cpid %d\n", (int)mds.shm_segsz, (int)mds.shm_nattch, mds.shm_cpid == getpid());
  fflush(stdout);
  if (write(1, "write from the segment: ", 24) != 24 || write(1, ro + 99990, 5) != 5 || write(1, "\n", 1) != 1)
    return 1;
  CHECK(shmdt(b));
  CHECK(shmdt(ro));
  CHECK(shmctl(shm, IPC_STAT, &mds));
  printf("nattch %d\n", (int)mds.shm_nattch);
  CHECK(shmctl(shm, IPC_RMID, NULL));
  printf("after IPC_RMID %s\n", a + 99990);
  CHECK(shmdt(a));
  FAILS(shmdt(a));
  FAILS(shmctl(shm, IPC_STAT, &mds));

  /* Message queues */
  struct msqid_ds qds;
  struct message m;
  key_t named = (key_t)(0x6d650000 | (getpid() & 0xffff));
  CHECK(queue = msgget(named, IPC_CREAT | IPC_EXCL | 0600));
  FAILS(msgget(named, IPC_CREAT | IPC_EXCL | 0600));
  printf("same %d\n", msgget(named, 0) == queue);
  m.type = 3;
  strcpy(m.text, "three");
  CHECK(msgsnd(queue, &m, 6, 0));
  m.type = 2;
  strcpy(m.text, "second");
  CHECK(msgsnd(queue, &m, 7, 0));
  CHECK(msgctl(queue, IPC_STAT, &qds));
  printf("qnum %d cbytes %d lspid %d\n", (int)qds.msg_qnum, (int)qds.msg_cbytes, qds.msg_lspid == getpid());
  FAILS(msgrcv(queue, &m, 2, 3, IPC_NOWAIT));
  FAILS(msgrcv(queue, &m, sizeof m.text, 9, IPC_NOWAIT));
  memset(&m, 0, sizeof m);
  FAILS(msgrcv(queue, &m, sizeof m.text, -2, 0));
  printf("got %ld %s\n", m.type, m.text);
  memset(&m, 0, sizeof m);
  FAILS(msgrcv(queue, &m, 2, 0, MSG_NOERROR));
  printf("got %ld %.2s\n", m.type, m.text);

  /* A thread that blocks in semop and msgrcv */
  u.val = 0;
  CHECK(semctl(sem, 0, SETVAL, u));
  CHECK(semctl(sem, 1, SETVAL, u));
  if (pthread_create(&t, NULL, waiter, &t))
    return 1;
  usleep(20000);
  CHECK(op(0, 1, 0));
  usleep(20000);
  m.type = 7;
  strcpy(m.text, "seven");
  CHECK(msgsnd(queue, &m, 6, 0));
  CHECK(op(1, -1, 0));
  if (pthread_join(t, &result) || result)
    return 1;

  CHECK(msgctl(queue, IPC_RMID, NULL));
  FAILS(msgget(named, 0));
  CHECK(semctl(sem, 0, IPC_RMID));
  FAILS(semctl(sem, 0, GETVAL));
  puts("done");
  return 0;
}
//--- sysv-ipc.expected
ftok id byte 101
val 2
op(0, -1, IPC_NOWAIT): -1 EAGAIN
pid 1
all 4 5 6 ncnt 0 zcnt 0
nsems 3 mode 600 uid 1 ctime 1
mode 640
semget(IPC_PRIVATE, 0, 0600): -1 EINVAL
attached 1
hello hello 0
segsz 100000 nattch 3 cpid 1
write from the segment: hello
nattch 1
after IPC_RMID hello
shmdt(a): -1 EINVAL
shmctl(shm, IPC_STAT, &mds): -1 EINVAL
msgget(named, IPC_CREAT | IPC_EXCL | 0600): -1 EEXIST
same 1
qnum 2 cbytes 13 lspid 1
msgrcv(queue, &m, 2, 3, IPC_NOWAIT): -1 E2BIG
msgrcv(queue, &m, sizeof m.text, 9, IPC_NOWAIT): -1 ENOMSG
msgrcv(queue, &m, sizeof m.text, -2, 0): 7 
got 2 second
msgrcv(queue, &m, 2, 0, MSG_NOERROR): 2 
got 3 th
thread got 7 seven
msgget(named, 0): -1 ENOENT
semctl(sem, 0, GETVAL): -1 EINVAL
done
