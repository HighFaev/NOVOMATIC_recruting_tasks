// Smoke tests for the TCP front-end. The server logic itself is covered by
// ticket_vending_tests.cpp; here we just verify the wire protocol.

#include <gtest/gtest.h>

#include "ticket_vending/tcp_socket.hpp"
#include "ticket_vending/ticket_vending.hpp"

#include <atomic>
#include <chrono>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <thread>

using ticket_vending::CoinInventory;
using ticket_vending::TicketPoolItem;
using ticket_vending::TicketServer;
using ticket_vending::net::NetSubsystem;
using ticket_vending::net::TcpListener;
using ticket_vending::net::TcpSocket;

namespace {

// Re-export of the small helpers from ticket_vending_server.cpp - kept inline here
// rather than exposing them in a header just for tests.
std::string encodeCoins(const std::vector<ticket_vending::MoneyCents>& coins) {
    if (coins.empty()) return "-";
    std::map<ticket_vending::MoneyCents, int> grouped;
    for (auto c : coins) ++grouped[c];
    std::string out;
    for (auto it = grouped.rbegin(); it != grouped.rend(); ++it) {
        if (!out.empty()) out += ',';
        out += std::to_string(it->first);
        out += 'x';
        out += std::to_string(it->second);
    }
    return out;
}

bool decodeCoins(const std::string& token, CoinInventory& out) {
    out.clear();
    if (token == "-" || token.empty()) return true;
    std::size_t pos = 0;
    while (pos < token.size()) {
        const auto comma = token.find(',', pos);
        const auto piece = token.substr(pos, (comma == std::string::npos ? token.size() : comma) - pos);
        const auto sep = piece.find('x');
        if (sep == std::string::npos) return false;
        out[std::stoll(piece.substr(0, sep))] += std::stoi(piece.substr(sep + 1));
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    return true;
}

// Same Connection logic as in the server binary, copied here so we can exercise
// the protocol without spawning a child process.
class Connection {
public:
    Connection(TcpSocket s, TicketServer& srv) : s_(std::move(s)), srv_(srv) {}
    void run() {
        std::string line;
        while (s_.readLine(line)) {
            if (!handle(line)) break;
        }
    }
private:
    bool handle(const std::string& line) {
        std::istringstream is(line);
        std::string cmd;
        is >> cmd;
        if (cmd == "RESERVE") {
            int kind = 0; if (!(is >> kind)) return s_.sendLine("ERR bad_args");
            auto rid = srv_.reserveTicket(kind);
            if (!rid) return s_.sendLine("ERR no_ticket");
            const auto cat = srv_.catalog();
            const auto& chosen = cat[static_cast<std::size_t>(kind - 1)];
            return s_.sendLine("OK " + std::to_string(*rid) + ' '
                               + std::to_string(chosen.priceCents) + ' ' + chosen.name);
        }
        if (cmd == "FINALIZE") {
            long long rid = 0;
            std::string coins;
            if (!(is >> rid >> coins)) return s_.sendLine("ERR bad_args");
            std::string name;
            std::getline(is, name);
            if (!name.empty() && name.front() == ' ') name.erase(name.begin());
            CoinInventory inv;
            decodeCoins(coins, inv);
            auto r = srv_.finalizePurchase(rid, name, inv);
            if (r.success) {
                return s_.sendLine("OK " + std::to_string(*r.ticketReceiptNumber)
                                   + ' ' + encodeCoins(r.changeCoins));
            }
            return s_.sendLine("REJECTED " + encodeCoins(r.returnedCoins));
        }
        if (cmd == "CANCEL") {
            long long rid = 0; is >> rid;
            return s_.sendLine(srv_.cancelReservation(rid) ? "OK" : "ERR not_found");
        }
        if (cmd == "AVAILABLE") {
            int kind = 0; is >> kind;
            return s_.sendLine("OK " + std::to_string(srv_.availableTickets(kind)));
        }
        if (cmd == "QUIT") return false;
        return s_.sendLine("ERR unknown_command");
    }
    TcpSocket s_;
    TicketServer& srv_;
};

struct Fixture {
    NetSubsystem net;
    std::unique_ptr<TicketServer> server;
    TcpListener listener;
    std::thread acceptor;

    Fixture() {
        CoinInventory cash;
        cash[200] = 1;
        cash[100] = 5;
        cash[50] = 2;
        std::vector<TicketPoolItem> pool{TicketPoolItem{"Single", 350, 1}};
        server = std::make_unique<TicketServer>(std::move(pool), std::move(cash),
                                                std::chrono::seconds(5));

        listener.listenOn("127.0.0.1", 0);
        acceptor = std::thread([this] {
            for (;;) {
                TcpSocket sock = listener.accept();
                if (!sock.valid()) return;
                std::thread([s = std::move(sock), srv = server.get()]() mutable {
                    Connection(std::move(s), *srv).run();
                }).detach();
            }
        });
    }

    ~Fixture() {
        listener.shutdown();
        if (acceptor.joinable()) acceptor.join();
    }

    std::uint16_t port() const { return listener.port(); }
};

std::string callOnce(TcpSocket& s, const std::string& cmd) {
    EXPECT_TRUE(s.sendLine(cmd));
    std::string line;
    EXPECT_TRUE(s.readLine(line));
    return line;
}

}

TEST(Network, ReserveAndFinalizeRoundTrip) {
    Fixture fx;
    TcpSocket sock = ticket_vending::net::connectTo("127.0.0.1", fx.port());

    const std::string r = callOnce(sock, "RESERVE 1");
    ASSERT_EQ(r.substr(0, 3), "OK ");
    // Reply is "OK <rid> <price> <name>" - we only need the reservation id.
    std::istringstream is(r.substr(3));
    std::string rid;
    is >> rid;

    const std::string buy = callOnce(sock, "FINALIZE " + rid + " 500x1 Jan Kowalski");
    EXPECT_EQ(buy.substr(0, 3), "OK ");

    const std::string avail = callOnce(sock, "AVAILABLE 1");
    EXPECT_EQ(avail, "OK 0");

    sock.sendLine("QUIT");
}

TEST(Network, ReserveSecondCustomerSeesNoTicket) {
    Fixture fx;
    TcpSocket alice = ticket_vending::net::connectTo("127.0.0.1", fx.port());
    TcpSocket bob = ticket_vending::net::connectTo("127.0.0.1", fx.port());

    EXPECT_EQ(callOnce(alice, "RESERVE 1").substr(0, 3), "OK ");
    EXPECT_EQ(callOnce(bob, "RESERVE 1"), "ERR no_ticket");
}

TEST(Network, RejectsTransactionWhenChangeUnavailable) {
    NetSubsystem net;
    auto cash = CoinInventory{{200, 10}};
    auto srv = std::make_unique<TicketServer>(
        std::vector<TicketPoolItem>{{"Day pass", 280, 1}}, cash, std::chrono::seconds(5));
    TcpListener listener;
    listener.listenOn("127.0.0.1", 0);
    std::thread acceptor([&] {
        TcpSocket s = listener.accept();
        if (s.valid()) Connection(std::move(s), *srv).run();
    });

    TcpSocket sock = ticket_vending::net::connectTo("127.0.0.1", listener.port());
    const auto r = callOnce(sock, "RESERVE 1");
    ASSERT_EQ(r.substr(0, 3), "OK ");
    std::istringstream is(r.substr(3));
    std::string rid;
    is >> rid;
    const auto buy = callOnce(sock, "FINALIZE " + rid + " 500x1 Anna");
    EXPECT_EQ(buy, "REJECTED 500x1");
    sock.sendLine("QUIT");

    listener.shutdown();
    if (acceptor.joinable()) acceptor.join();
}
