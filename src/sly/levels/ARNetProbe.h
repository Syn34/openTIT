// openTIT - TCP connect probes for the AR client discovery.
//
// The console opens non-blocking TCP sockets (sys_net socket + SO_NBIO) and
// tells "the peer answered" by a second connect() failing with EISCONN.
// These calls forward to the platform network layer (platform/Network.h).
#pragma once

#include <cstdint>

namespace sly {
namespace levels {

enum class ProbeState { Pending, Connected, Failed };

// A non-blocking TCP socket, or -1.
intptr_t ProbeOpen();
// Starts (or, called again, checks) a connection to ip:port.
ProbeState ProbeConnect(intptr_t socket, const uint8_t ip[4], uint16_t port);
void ProbeClose(intptr_t socket);

} // namespace levels
} // namespace sly
