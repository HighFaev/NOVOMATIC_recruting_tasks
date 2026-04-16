#pragma once

/**
 * @file
 * @brief Tiny cross-platform TCP socket wrapper.
 *
 * Covers Windows (WinSock) and Linux/macOS (POSIX). The wrapper is line-based:
 * reads split on '\n' and a trailing '\r' (if any) is dropped silently.
 */

#include <cstdint>
#include <stdexcept>
#include <string>

namespace ticket_vending::net {

/** @brief Thrown on socket errors we can't recover from. */
struct SocketError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

/**
 * @brief RAII wrapper around WSAStartup / WSACleanup.
 *
 * On POSIX it does nothing. Make exactly one of these in main() before you
 * touch any socket code.
 */
struct NetSubsystem {
    NetSubsystem();
    ~NetSubsystem();
    NetSubsystem(const NetSubsystem&) = delete;
    NetSubsystem& operator=(const NetSubsystem&) = delete;
};

using SocketHandle = std::uintptr_t;

/** @brief Sentinel for "no socket". Same idea as INVALID_SOCKET on Windows. */
SocketHandle invalidSocket() noexcept;

/**
 * @brief Owning handle to a connected TCP socket.
 *
 * Move-only. Closes the underlying socket in the destructor.
 */
class TcpSocket {
public:
    TcpSocket() = default;
    explicit TcpSocket(SocketHandle h) noexcept : h_(h) {}
    ~TcpSocket();

    TcpSocket(const TcpSocket&) = delete;
    TcpSocket& operator=(const TcpSocket&) = delete;
    TcpSocket(TcpSocket&& other) noexcept;
    TcpSocket& operator=(TcpSocket&& other) noexcept;

    /** @brief True if the handle is open. */
    bool valid() const noexcept { return h_ != invalidSocket(); }

    /** @brief Close the socket if open. Safe to call more than once. */
    void close() noexcept;

    /**
     * @brief Send one line followed by '\n'.
     * @return False if the peer disconnected.
     */
    bool sendLine(const std::string& line);

    /**
     * @brief Read one line into @p out (without the newline).
     * @return False on EOF or error.
     */
    bool readLine(std::string& out);

private:
    SocketHandle h_{invalidSocket()};
    std::string buf_; ///< Read-ahead buffer used by readLine().
};

/**
 * @brief Listening socket.
 *
 * accept() blocks until a client shows up. shutdown() can be called from
 * another thread to wake it up and close the listener.
 */
class TcpListener {
public:
    TcpListener() = default;
    ~TcpListener();
    TcpListener(const TcpListener&) = delete;
    TcpListener& operator=(const TcpListener&) = delete;

    /**
     * @brief Bind the socket and start listening.
     * @param host Interface to bind to (e.g. "0.0.0.0").
     * @param port Port number, or 0 to let the OS pick a free one.
     */
    void listenOn(const std::string& host, std::uint16_t port);

    /**
     * @brief Block until a client connects.
     * @return The accepted socket, or an invalid one after shutdown().
     */
    TcpSocket accept();

    /** @brief Close the listener. Safe to call from any thread. */
    void shutdown() noexcept;

    /** @brief Port the listener is actually bound to. */
    std::uint16_t port() const noexcept { return port_; }

private:
    SocketHandle h_{invalidSocket()};
    std::uint16_t port_{0};
};

/**
 * @brief Open a TCP conection to the given host/port.
 * @throws SocketError if the connect fails.
 */
TcpSocket connectTo(const std::string& host, std::uint16_t port);

}
