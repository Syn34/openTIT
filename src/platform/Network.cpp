// openTIT - Network layer: non-blocking TCP connect probes (PC sockets).
#include "platform/Network.h"

#include <cstring>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace plat {

namespace {
#if defined(_WIN32)
bool EnsureWinsock()
{
    static const bool ready = [] {
        WSADATA data;
        return WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }();
    return ready;
}
#endif
} // namespace

intptr_t TcpOpenNonBlocking()
{
#if defined(_WIN32)
    if (!EnsureWinsock())
        return -1;
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET)
        return -1;
    u_long nonBlocking = 1;
    ioctlsocket(s, FIONBIO, &nonBlocking);
    return intptr_t(s);
#else
    const int s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s < 0)
        return -1;
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
    return s;
#endif
}

TcpConnectState TcpConnect(intptr_t socket, const uint8_t ip[4], uint16_t port)
{
    if (socket < 0)
        return TcpConnectState::Failed;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    std::memcpy(&address.sin_addr, ip, 4);
#if defined(_WIN32)
    if (connect(SOCKET(socket), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0)
        return TcpConnectState::Connected;
    const int error = WSAGetLastError();
    if (error == WSAEISCONN)
        return TcpConnectState::Connected;
    if (error == WSAEWOULDBLOCK || error == WSAEALREADY || error == WSAEINVAL)
        return TcpConnectState::Pending;
#else
    if (connect(int(socket), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0)
        return TcpConnectState::Connected;
    if (errno == EISCONN)
        return TcpConnectState::Connected;
    if (errno == EINPROGRESS || errno == EALREADY)
        return TcpConnectState::Pending;
#endif
    return TcpConnectState::Failed;
}

void TcpClose(intptr_t socket)
{
    if (socket < 0)
        return;
#if defined(_WIN32)
    closesocket(SOCKET(socket));
#else
    close(int(socket));
#endif
}

} // namespace plat
