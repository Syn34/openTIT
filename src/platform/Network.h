// openTIT - Network layer (PC replacement of the console's sys_net sockets).
//
// Only what the game uses: non-blocking TCP sockets whose connect() is
// polled, the way the AR client discovery probes its peers (sys_net socket
// with SO_NBIO; "connected" is told by a second connect() failing with
// EISCONN). BSD sockets on POSIX, Winsock on Windows.
#pragma once

#include <cstdint>

namespace plat {

enum class TcpConnectState { Pending, Connected, Failed };

// A non-blocking TCP socket, or -1.
intptr_t TcpOpenNonBlocking();
// Starts (or, called again, checks) a connection of `socket` to ip:port
// (IPv4 address bytes in network order).
TcpConnectState TcpConnect(intptr_t socket, const uint8_t ip[4], uint16_t port);
// Closes a socket from TcpOpenNonBlocking (nothing for -1).
void TcpClose(intptr_t socket);

} // namespace plat
