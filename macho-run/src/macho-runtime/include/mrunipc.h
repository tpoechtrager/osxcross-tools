/* System V IPC: the runtime (libc/process/sysv-ipc.c) calls the loader (syscalls/ipc.cpp) with an operation and a block of
   eight 64-bit arguments. The result is a value, or -errno of Darwin; -MRUN_IPC_RETRY: call again (loaders
   before interface 3). Keep the operations in sync with the loader. */
#pragma once

enum {
  IPC_MRUN_SEMGET,
  IPC_MRUN_SEMCTL,
  IPC_MRUN_SEMOP,
  IPC_MRUN_SHMGET,
  IPC_MRUN_SHMAT,
  IPC_MRUN_SHMDT,
  IPC_MRUN_SHMCTL,
  IPC_MRUN_MSGGET,
  IPC_MRUN_MSGSND,
  IPC_MRUN_MSGRCV,
  IPC_MRUN_MSGCTL
};

/* The 64-bit words of a status, for IPC_STAT and IPC_SET. */
enum {
  IPC_MRUN_UID,
  IPC_MRUN_GID,
  IPC_MRUN_CUID,
  IPC_MRUN_CGID,
  IPC_MRUN_MODE,
  IPC_MRUN_CTIME,
  IPC_MRUN_OTIME, /* semop, shmat or msgsnd */
  IPC_MRUN_RTIME, /* shmdt or msgrcv */
  IPC_MRUN_COUNT, /* semaphores, segment bytes, or messages */
  IPC_MRUN_CBYTES,
  IPC_MRUN_QBYTES,
  IPC_MRUN_LPID, /* the last shmat/shmdt or msgsnd */
  IPC_MRUN_CPID, /* the creator, or the last msgrcv */
  IPC_MRUN_NATTCH,
  IPC_MRUN_WORDS
};

#define MRUN_IPC_RETRY 0x4000
