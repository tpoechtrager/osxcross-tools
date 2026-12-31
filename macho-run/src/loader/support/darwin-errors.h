#pragma once

// What the loader reports to a program as Darwin numbers it: errno values and
// the results of Mach kernel calls.
namespace darwin {
// sys/errno.h. 35 and up differ from Linux, and so does EDEADLK (11).
enum Error {
  NotPermitted = 1,                // EPERM
  NoEntry = 2,                     // ENOENT
  NoProcess = 3,                   // ESRCH
  Interrupted = 4,                 // EINTR
  ArgumentListTooLong = 7,         // E2BIG
  BadDescriptor = 9,               // EBADF
  Deadlock = 11,                   // EDEADLK
  NoMemory = 12,                   // ENOMEM
  PermissionDenied = 13,           // EACCES
  BadAddress = 14,                 // EFAULT
  FileExists = 17,                 // EEXIST
  NoDevice = 19,                   // ENODEV
  InvalidArgument = 22,            // EINVAL
  TooManyOpenFiles = 24,           // EMFILE
  NotTerminal = 25,                // ENOTTY
  OutOfRange = 34,                 // ERANGE
  WouldBlock = 35,                 // EAGAIN
  InProgress = 36,                 // EINPROGRESS
  AlreadyInProgress = 37,          // EALREADY
  NotSocket = 38,                  // ENOTSOCK
  NoDestinationAddress = 39,       // EDESTADDRREQ
  MessageTooLong = 40,             // EMSGSIZE
  WrongProtocolType = 41,          // EPROTOTYPE
  NoProtocolOption = 42,           // ENOPROTOOPT
  ProtocolNotSupported = 43,       // EPROTONOSUPPORT
  SocketTypeNotSupported = 44,     // ESOCKTNOSUPPORT
  NotSupported = 45,               // ENOTSUP
  ProtocolFamilyNotSupported = 46, // EPFNOSUPPORT
  AddressFamilyNotSupported = 47,  // EAFNOSUPPORT
  AddressInUse = 48,               // EADDRINUSE
  AddressNotAvailable = 49,        // EADDRNOTAVAIL
  NetworkDown = 50,                // ENETDOWN
  NetworkUnreachable = 51,         // ENETUNREACH
  NetworkReset = 52,               // ENETRESET
  ConnectionAborted = 53,          // ECONNABORTED
  ConnectionReset = 54,            // ECONNRESET
  NoBufferSpace = 55,              // ENOBUFS
  AlreadyConnected = 56,           // EISCONN
  NotConnected = 57,               // ENOTCONN
  SocketShutDown = 58,             // ESHUTDOWN
  TooManyReferences = 59,          // ETOOMANYREFS
  TimedOut = 60,                   // ETIMEDOUT
  ConnectionRefused = 61,          // ECONNREFUSED
  TooManySymbolicLinks = 62,       // ELOOP
  NameTooLong = 63,                // ENAMETOOLONG
  HostDown = 64,                   // EHOSTDOWN
  HostUnreachable = 65,            // EHOSTUNREACH
  NotEmpty = 66,                   // ENOTEMPTY
  TooManyUsers = 68,               // EUSERS
  QuotaExceeded = 69,              // EDQUOT
  StaleHandle = 70,                // ESTALE
  TooManyRemoteLevels = 71,        // EREMOTE
  NoLocks = 77,                    // ENOLCK
  NotImplemented = 78,             // ENOSYS
  ValueTooLarge = 84,              // EOVERFLOW
  Canceled = 89,                   // ECANCELED
  IdentifierRemoved = 90,          // EIDRM
  NoMessage = 91,                  // ENOMSG
  IllegalSequence = 92,            // EILSEQ
  NoAttribute = 93,                // ENOATTR
  BadMessage = 94,                 // EBADMSG
  Multihop = 95,                   // EMULTIHOP
  NoDataAvailable = 96,            // ENODATA
  NoLink = 97,                     // ENOLINK
  NoStreamResources = 98,          // ENOSR
  NotStream = 99,                  // ENOSTR
  ProtocolError = 100,             // EPROTO
  StreamTimeout = 101,             // ETIME
  NotSupportedOnSocket = 102,      // EOPNOTSUPP
  NotRecoverable = 104,            // ENOTRECOVERABLE
  OwnerDied = 105,                 // EOWNERDEAD
};

// mach/kern_return.h. The names are not those of the header, which are macros
// on a Darwin host.
enum KernelResult {
  MachSuccess = 0,
  MachNoSpace = 3,
  MachInvalidArgument = 4,
  MachFailure = 5,
  MachTerminated = 37
};
} // namespace darwin
