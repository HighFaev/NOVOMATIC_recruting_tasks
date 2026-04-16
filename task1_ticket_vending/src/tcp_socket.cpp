#include "ticket_vending/tcp_socket.hpp"

#include <cstring>
#include <utility>

#ifdef _WIN32
    #include <winsock2.h>
    #include <ws2tcpip.h>
    #pragma comment(lib, "ws2_32.lib")
    using socklen_arg = int;
    static int closeSock(SOCKET s) { return ::closesocket(s); }
    static int lastErr() { return WSAGetLastError(); }
#else
    #include <arpa/inet.h>
    #include <netdb.h>
    #include <netinet/in.h>
    #include <sys/socket.h>
    #include <sys/types.h>
    #include <unistd.h>
    #include <errno.h>
    using socklen_arg = socklen_t;
    static int closeSock(int s) { return ::close(s); }
    static int lastErr() { return errno; }
    #define SOCKET_ERROR (-1)
    #define INVALID_SOCKET (-1)
#endif

namespace ticket_vending::net {

namespace {

[[noreturn]] void throwSockError(const char* what) {
    throw SocketError(std::string(what) + " (errno=" + std::to_string(lastErr()) + ")");
}

}

NetSubsystem::NetSubsystem() {
#ifdef _WIN32
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        throw SocketError("WSAStartup failed");
    }
#endif
}

NetSubsystem::~NetSubsystem() {
#ifdef _WIN32
    WSACleanup();
#endif
}

SocketHandle invalidSocket() noexcept {
    return static_cast<SocketHandle>(static_cast<std::intptr_t>(-1));
}

TcpSocket::~TcpSocket() {
    close();
}

TcpSocket::TcpSocket(TcpSocket&& other) noexcept : h_(other.h_), buf_(std::move(other.buf_)) {
    other.h_ = invalidSocket();
}

TcpSocket& TcpSocket::operator=(TcpSocket&& other) noexcept {
    if (this != &other) {
        close();
        h_ = other.h_;
        buf_ = std::move(other.buf_);
        other.h_ = invalidSocket();
    }
    return *this;
}

void TcpSocket::close() noexcept {
    if (h_ != invalidSocket()) {
        closeSock(static_cast<decltype(INVALID_SOCKET)>(h_));
        h_ = invalidSocket();
    }
}

bool TcpSocket::sendLine(const std::string& line) {
    if (!valid()) return false;
    std::string out = line;
    out.push_back('\n');

    const char* p = out.data();
    int remaining = static_cast<int>(out.size());
    while (remaining > 0) {
        const int n = ::send(static_cast<decltype(INVALID_SOCKET)>(h_), p, remaining, 0);
        if (n <= 0) {
            return false;
        }
        p += n;
        remaining -= n;
    }
    return true;
}

bool TcpSocket::readLine(std::string& out) {
    if (!valid()) return false;
    while (true) {
        const auto nl = buf_.find('\n');
        if (nl != std::string::npos) {
            out.assign(buf_, 0, nl);
            // strip optional CR
            if (!out.empty() && out.back() == '\r') {
                out.pop_back();
            }
            buf_.erase(0, nl + 1);
            return true;
        }

        char chunk[512];
        const int n = ::recv(static_cast<decltype(INVALID_SOCKET)>(h_), chunk, sizeof(chunk), 0);
        if (n <= 0) {
            return false;
        }
        buf_.append(chunk, chunk + n);
    }
}

TcpListener::~TcpListener() {
    shutdown();
}

void TcpListener::listenOn(const std::string& host, std::uint16_t port) {
    auto s = ::socket(AF_INET, SOCK_STREAM, 0);
    if (s == INVALID_SOCKET) {
        throwSockError("socket() failed");
    }

    int yes = 1;
    ::setsockopt(s, SOL_SOCKET, SO_REUSEADDR,
                 reinterpret_cast<const char*>(&yes), sizeof(yes));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (host.empty() || host == "0.0.0.0") {
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
    } else {
        if (::inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
            closeSock(s);
            throw SocketError("Invalid bind address: " + host);
        }
    }

    if (::bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        closeSock(s);
        throwSockError("bind() failed");
    }
    if (::listen(s, 16) == SOCKET_ERROR) {
        closeSock(s);
        throwSockError("listen() failed");
    }

    // If port was 0, find out which one the OS gave us.
    sockaddr_in actual{};
    socklen_arg actualLen = sizeof(actual);
    if (::getsockname(s, reinterpret_cast<sockaddr*>(&actual), &actualLen) == 0) {
        port_ = ntohs(actual.sin_port);
    } else {
        port_ = port;
    }

    h_ = static_cast<SocketHandle>(s);
}

TcpSocket TcpListener::accept() {
    if (h_ == invalidSocket()) {
        return TcpSocket{};
    }
    sockaddr_in client{};
    socklen_arg clientLen = sizeof(client);
    auto s = ::accept(static_cast<decltype(INVALID_SOCKET)>(h_),
                      reinterpret_cast<sockaddr*>(&client), &clientLen);
    if (s == INVALID_SOCKET) {
        return TcpSocket{};
    }
    return TcpSocket{static_cast<SocketHandle>(s)};
}

void TcpListener::shutdown() noexcept {
    if (h_ != invalidSocket()) {
        // Closing the listening socket unblocks accept().
        closeSock(static_cast<decltype(INVALID_SOCKET)>(h_));
        h_ = invalidSocket();
    }
}

TcpSocket connectTo(const std::string& host, std::uint16_t port) {
    auto s = ::socket(AF_INET, SOCK_STREAM, 0);
    if (s == INVALID_SOCKET) {
        throwSockError("socket() failed");
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (::inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
        closeSock(s);
        throw SocketError("Invalid host: " + host);
    }

    if (::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        closeSock(s);
        throwSockError("connect() failed");
    }
    return TcpSocket{static_cast<SocketHandle>(s)};
}

}
