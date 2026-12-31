/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

#ifndef OSXCROSS_MACHO_RUN_DEBUGGER_GDB_CONNECTION_H
#define OSXCROSS_MACHO_RUN_DEBUGGER_GDB_CONNECTION_H

#include <string>

// The TCP side of the GDB stub: one debugger on 127.0.0.1 and the packet
// framing of the protocol ($...#sum, escapes, acks). Owned by GdbStub and used
// by its thread only; no lock.
class GdbConnection {
public:
  enum class Poll { NOTHING, BYTE, GONE };

  GdbConnection() = default;
  ~GdbConnection() { closeSockets(); }
  GdbConnection(const GdbConnection &) = delete;
  GdbConnection &operator=(const GdbConnection &) = delete;

  // Listen on 127.0.0.1:PORT (0: a free port, which PORT then is), print the
  // port and wait for the debugger.
  void waitForDebugger(int &port);

  bool isOpen() const { return fd >= 0; }
  void closeSockets();
  // Wait for the next packet. Acks, and 0x03 while the program is stopped, are
  // skipped. False: the connection is gone.
  bool readPacket(std::string &out);
  // Send a packet, again while the debugger answers '-' (3 times at most).
  // Closes the connection when it cannot write; does nothing without one.
  void send(const std::string &payload);
  // Reads one byte if one is there. GONE: the end of the connection or an error
  // of recv.
  Poll pollByte(char &c);
  // QStartNoAckMode: no more '+' after a packet, in both directions.
  void stopAcks() { noAck = true; }

private:
  int listenFd = -1, fd = -1;
  bool noAck = false;
};

#endif // OSXCROSS_MACHO_RUN_DEBUGGER_GDB_CONNECTION_H
