// openTIT - TCP connect probes for the AR client discovery; the sockets
// themselves live in the platform network layer (platform/Network.h).
#include "sly/levels/ARNetProbe.h"

#include "platform/Network.h"

namespace sly {
namespace levels {

intptr_t ProbeOpen() { return plat::TcpOpenNonBlocking(); }

ProbeState ProbeConnect(intptr_t socket, const uint8_t ip[4], uint16_t port)
{
    switch (plat::TcpConnect(socket, ip, port)) {
    case plat::TcpConnectState::Connected: return ProbeState::Connected;
    case plat::TcpConnectState::Pending:   return ProbeState::Pending;
    default:                               return ProbeState::Failed;
    }
}

void ProbeClose(intptr_t socket) { plat::TcpClose(socket); }

} // namespace levels
} // namespace sly
