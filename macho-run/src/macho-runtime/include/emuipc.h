/* System V IPC: the runtime (libc/process/sysv-ipc.c) calls the loader (syscalls/ipc.cpp) with an operation and a block of
   eight 64-bit arguments. The result is a value, or -errno of Darwin; -EMU_IPC_RETRY: the call would block and
   another thread ran, call again. Keep the operations in sync with the loader. */
#pragma once

enum {
  IPC_EMU_SEMGET,
  IPC_EMU_SEMCTL,
  IPC_EMU_SEMOP,
  IPC_EMU_SHMGET,
  IPC_EMU_SHMAT,
  IPC_EMU_SHMDT,
  IPC_EMU_SHMCTL,
  IPC_EMU_MSGGET,
  IPC_EMU_MSGSND,
  IPC_EMU_MSGRCV,
  IPC_EMU_MSGCTL
};

/* The 64-bit words of a status, for IPC_STAT and IPC_SET. */
enum {
  IPC_EMU_UID,
  IPC_EMU_GID,
  IPC_EMU_CUID,
  IPC_EMU_CGID,
  IPC_EMU_MODE,
  IPC_EMU_CTIME,
  IPC_EMU_OTIME, /* semop, shmat or msgsnd */
  IPC_EMU_RTIME, /* shmdt or msgrcv */
  IPC_EMU_COUNT, /* semaphores, segment bytes, or messages */
  IPC_EMU_CBYTES,
  IPC_EMU_QBYTES,
  IPC_EMU_LPID, /* the last shmat/shmdt or msgsnd */
  IPC_EMU_CPID, /* the creator, or the last msgrcv */
  IPC_EMU_NATTCH,
  IPC_EMU_WORDS
};

#define EMU_IPC_RETRY 0x4000
