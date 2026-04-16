// TCP front-end for the ticket vending machine.
//
// Protocol is line-oriented ASCII. One request -> one response line. Telnet-friendly.
//
//   LIST
//       -> OK <count> <n1>|<price1>|<avail1>|<name1>;<n2>|<price2>|<avail2>|<name2>;...
//       (names with ';' or '|' are not supported; we control the catalog.)
//
//   RESERVE <kindNumber>
//       -> OK <reservationId> <priceCents> <name>
//       -> ERR no_ticket
//       -> ERR bad_kind
//
//   FINALIZE <reservationId> <coins> <name...>
//       coins format: "100x2,50x1" or "-" for none.
//       -> OK <receiptNo> <changeCoins>
//       -> REJECTED <returnedCoins>
//
//   CANCEL <reservationId>          -> OK | ERR not_found
//   AVAILABLE <kindNumber>          -> OK <count>
//   CASH                            -> OK <inventory>
//   QUIT                            -> closes the connection

#include "ticket_vending/tcp_socket.hpp"
#include "ticket_vending/ticket_vending.hpp"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using ticket_vending::CatalogEntry;
using ticket_vending::CoinInventory;
using ticket_vending::MoneyCents;
using ticket_vending::PurchaseResult;
using ticket_vending::ReservationId;
using ticket_vending::TicketPoolItem;
using ticket_vending::TicketServer;
using ticket_vending::net::TcpListener;
using ticket_vending::net::TcpSocket;

std::string encodeCoins(const std::vector<MoneyCents>& coins) {
    if (coins.empty()) return "-";
    CoinInventory grouped;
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

std::string encodeInventory(const CoinInventory& inv) {
    if (inv.empty()) return "-";
    std::string out;
    for (auto it = inv.rbegin(); it != inv.rend(); ++it) {
        if (it->second <= 0) continue;
        if (!out.empty()) out += ',';
        out += std::to_string(it->first);
        out += 'x';
        out += std::to_string(it->second);
    }
    return out.empty() ? "-" : out;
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
        try {
            const auto value = static_cast<MoneyCents>(std::stoll(piece.substr(0, sep)));
            const int count = std::stoi(piece.substr(sep + 1));
            if (value <= 0 || count <= 0) return false;
            out[value] += count;
        } catch (...) {
            return false;
        }
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    return true;
}

std::string encodeCatalog(const std::vector<CatalogEntry>& cat) {
    std::string out;
    for (const auto& e : cat) {
        if (!out.empty()) out += ';';
        out += std::to_string(e.kindNumber);
        out += '|';
        out += std::to_string(e.priceCents);
        out += '|';
        out += std::to_string(e.available);
        out += '|';
        out += e.name;
    }
    return out;
}

class Connection {
public:
    Connection(TcpSocket socket, TicketServer& server)
        : socket_(std::move(socket)), server_(server) {}

    void run() {
        std::string line;
        while (socket_.readLine(line)) {
            if (!handleCommand(line)) break;
        }
    }

private:
    bool handleCommand(const std::string& line) {
        std::istringstream is(line);
        std::string cmd;
        is >> cmd;

        if (cmd == "LIST") return cmdList();
        if (cmd == "RESERVE") return cmdReserve(is);
        if (cmd == "FINALIZE") return cmdFinalize(is);
        if (cmd == "CANCEL") return cmdCancel(is);
        if (cmd == "AVAILABLE") return cmdAvailable(is);
        if (cmd == "CASH") return reply("OK " + encodeInventory(server_.cashSnapshot()));
        if (cmd == "QUIT" || cmd.empty()) return false;
        return reply("ERR unknown_command");
    }

    bool cmdList() {
        const auto cat = server_.catalog();
        return reply("OK " + std::to_string(cat.size()) + " " + encodeCatalog(cat));
    }

    bool cmdReserve(std::istringstream& is) {
        int kind = 0;
        if (!(is >> kind)) return reply("ERR bad_args");
        const auto cat = server_.catalog();
        if (kind < 1 || static_cast<std::size_t>(kind) > cat.size()) {
            return reply("ERR bad_kind");
        }
        const auto rid = server_.reserveTicket(kind);
        if (!rid) return reply("ERR no_ticket");
        const auto& chosen = cat[static_cast<std::size_t>(kind - 1)];
        return reply("OK " + std::to_string(*rid) + ' '
                     + std::to_string(chosen.priceCents) + ' ' + chosen.name);
    }

    bool cmdFinalize(std::istringstream& is) {
        long long rid = 0;
        std::string coinsToken;
        if (!(is >> rid >> coinsToken)) return reply("ERR bad_args");
        std::string name;
        std::getline(is, name);
        const auto start = name.find_first_not_of(' ');
        name = (start == std::string::npos) ? std::string{} : name.substr(start);
        if (name.empty()) return reply("ERR missing_name");

        CoinInventory coins;
        if (!decodeCoins(coinsToken, coins)) return reply("ERR bad_coins");

        const PurchaseResult res = server_.finalizePurchase(
            static_cast<ReservationId>(rid), name, coins);
        if (res.success) {
            return reply("OK " + std::to_string(*res.ticketReceiptNumber)
                         + ' ' + encodeCoins(res.changeCoins));
        }
        return reply("REJECTED " + encodeCoins(res.returnedCoins));
    }

    bool cmdCancel(std::istringstream& is) {
        long long rid = 0;
        if (!(is >> rid)) return reply("ERR bad_args");
        return reply(server_.cancelReservation(static_cast<ReservationId>(rid))
                         ? "OK" : "ERR not_found");
    }

    bool cmdAvailable(std::istringstream& is) {
        int kind = 0;
        if (!(is >> kind)) return reply("ERR bad_args");
        return reply("OK " + std::to_string(server_.availableTickets(kind)));
    }

    bool reply(const std::string& msg) { return socket_.sendLine(msg); }

    TcpSocket socket_;
    TicketServer& server_;
};

std::unique_ptr<TicketServer> makeDefaultServer() {
    CoinInventory cash{
        {500, 2}, {200, 3}, {100, 5}, {50, 4}, {20, 10}, {10, 10},
    };
    std::vector<TicketPoolItem> pool{
        TicketPoolItem{"Bilet jednoprzejazdowy", 350, 5},
        TicketPoolItem{"Bilet ulgowy",          170, 5},
        TicketPoolItem{"Bilet 24h",             280, 3},
    };
    return std::make_unique<TicketServer>(
        std::move(pool), std::move(cash), std::chrono::seconds(60));
}

void printUsage() {
    std::cerr << "Usage: ticket_vending_server [--host 127.0.0.1] [--port 5050]\n";
}

}

int main(int argc, char** argv) {
    std::string host = "127.0.0.1";
    std::uint16_t port = 5050;

    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if ((a == "--host" || a == "-h") && i + 1 < argc) {
            host = argv[++i];
        } else if ((a == "--port" || a == "-p") && i + 1 < argc) {
            port = static_cast<std::uint16_t>(std::stoi(argv[++i]));
        } else {
            printUsage();
            return EXIT_FAILURE;
        }
    }

    try {
        ticket_vending::net::NetSubsystem net;

        auto server = makeDefaultServer();
        TcpListener listener;
        listener.listenOn(host, port);
        std::cout << "Ticket server listening on " << host << ':' << listener.port() << '\n';

        std::vector<std::thread> workers;
        std::mutex workersMx;

        for (;;) {
            TcpSocket client = listener.accept();
            if (!client.valid()) break;
            std::lock_guard lk(workersMx);
            workers.emplace_back([sock = std::move(client), srv = server.get()]() mutable {
                Connection(std::move(sock), *srv).run();
            });
        }

        std::lock_guard lk(workersMx);
        for (auto& t : workers) {
            if (t.joinable()) t.join();
        }
    } catch (const std::exception& ex) {
        std::cerr << "Fatal: " << ex.what() << '\n';
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
