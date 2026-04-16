// Console client (the "ticket machine") for ticket_vending_server.

#include "ticket_vending/tcp_socket.hpp"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

using ticket_vending::net::TcpSocket;

struct Reply {
    bool ok{false};
    std::string status;
    std::string rest;
};

struct Catalog {
    struct Entry {
        int kindNumber{};
        long long priceCents{};
        int available{};
        std::string name;
    };
    std::vector<Entry> entries;
};

Reply sendAndReceive(TcpSocket& sock, const std::string& command) {
    Reply r;
    if (!sock.sendLine(command)) {
        r.status = "DISCONNECTED";
        return r;
    }
    std::string line;
    if (!sock.readLine(line)) {
        r.status = "DISCONNECTED";
        return r;
    }
    std::istringstream is(line);
    is >> r.status;
    std::getline(is, r.rest);
    if (!r.rest.empty() && r.rest.front() == ' ') r.rest.erase(r.rest.begin());
    r.ok = (r.status == "OK");
    return r;
}

std::string formatMoney(long long cents) {
    const long long abs = cents < 0 ? -cents : cents;
    std::ostringstream os;
    os << (cents < 0 ? "-" : "") << (abs / 100) << '.';
    if (abs % 100 < 10) os << '0';
    os << (abs % 100) << " zl";
    return os.str();
}

void printCoinsHumanReadable(const std::string& encoded) {
    if (encoded == "-" || encoded.empty()) {
        std::cout << "  (none)\n";
        return;
    }
    std::istringstream is(encoded);
    std::string piece;
    while (std::getline(is, piece, ',')) {
        const auto sep = piece.find('x');
        if (sep == std::string::npos) continue;
        const long long value = std::stoll(piece.substr(0, sep));
        const int count = std::stoi(piece.substr(sep + 1));
        std::cout << "  " << count << " x " << formatMoney(value) << '\n';
    }
}

std::string promptLine(const std::string& prompt) {
    std::cout << prompt;
    std::cout.flush();
    std::string line;
    std::getline(std::cin, line);
    return line;
}

// Parse "OK <count> n|price|avail|name;n|..." into a Catalog struct.
bool parseCatalogReply(const Reply& r, Catalog& out) {
    out.entries.clear();
    if (!r.ok) return false;
    std::istringstream head(r.rest);
    int count = 0;
    head >> count;
    std::string payload;
    std::getline(head, payload);
    if (!payload.empty() && payload.front() == ' ') payload.erase(payload.begin());
    if (count == 0) return true;

    std::size_t pos = 0;
    while (pos < payload.size() && static_cast<int>(out.entries.size()) < count) {
        const auto sc = payload.find(';', pos);
        const std::string entry = payload.substr(pos, (sc == std::string::npos ? payload.size() : sc) - pos);
        // entry format: kind|price|avail|name (name may contain spaces)
        std::vector<std::string> fields;
        std::size_t fp = 0;
        while (fp <= entry.size() && fields.size() < 3) {
            const auto pipe = entry.find('|', fp);
            if (pipe == std::string::npos) { fields.push_back(entry.substr(fp)); break; }
            fields.push_back(entry.substr(fp, pipe - fp));
            fp = pipe + 1;
        }
        if (fields.size() < 3 || fp > entry.size()) return false;
        Catalog::Entry ce;
        try {
            ce.kindNumber = std::stoi(fields[0]);
            ce.priceCents = std::stoll(fields[1]);
            ce.available = std::stoi(fields[2]);
        } catch (...) { return false; }
        ce.name = entry.substr(fp);
        out.entries.push_back(std::move(ce));
        if (sc == std::string::npos) break;
        pos = sc + 1;
    }
    return true;
}

void printCatalog(const Catalog& cat) {
    if (cat.entries.empty()) {
        std::cout << "(no tickets configured)\n";
        return;
    }
    std::size_t nameWidth = 4;
    for (const auto& e : cat.entries) nameWidth = std::max(nameWidth, e.name.size());

    std::cout << "Available tickets:\n";
    for (const auto& e : cat.entries) {
        std::cout << "  " << e.kindNumber << ") " << e.name;
        for (std::size_t pad = e.name.size(); pad < nameWidth; ++pad) std::cout << ' ';
        std::cout << "   " << formatMoney(e.priceCents)
                  << "   (in stock: " << e.available << ")\n";
    }
}

bool fetchAndPrintCatalog(TcpSocket& sock, Catalog& out) {
    const auto r = sendAndReceive(sock, "LIST");
    if (!parseCatalogReply(r, out)) {
        std::cout << "Could not load ticket list (server said: "
                  << r.status << ' ' << r.rest << ")\n";
        return false;
    }
    printCatalog(out);
    return true;
}

bool actionPurchase(TcpSocket& sock) {
    Catalog cat;
    if (!fetchAndPrintCatalog(sock, cat) || cat.entries.empty()) return true;

    const std::string choice = promptLine("Pick ticket number (empty = back): ");
    if (choice.empty()) return true;
    int kind = 0;
    try { kind = std::stoi(choice); } catch (...) { kind = 0; }

    bool valid = false;
    long long expectedPrice = 0;
    std::string expectedName;
    for (const auto& e : cat.entries) {
        if (e.kindNumber == kind) {
            valid = true;
            expectedPrice = e.priceCents;
            expectedName = e.name;
            break;
        }
    }
    if (!valid) {
        std::cout << "No such ticket number.\n";
        return true;
    }

    const auto reserved = sendAndReceive(sock, "RESERVE " + std::to_string(kind));
    if (!reserved.ok) {
        std::cout << "Reservation failed: " << reserved.status << ' ' << reserved.rest << '\n';
        return true;
    }
    std::istringstream rh(reserved.rest);
    std::string reservationId;
    long long priceCents = 0;
    rh >> reservationId >> priceCents;
    std::string ticketName;
    std::getline(rh, ticketName);
    if (!ticketName.empty() && ticketName.front() == ' ') ticketName.erase(ticketName.begin());
    if (ticketName.empty()) ticketName = expectedName;
    if (priceCents == 0) priceCents = expectedPrice;

    std::cout << "Reserved \"" << ticketName << "\" for "
              << formatMoney(priceCents) << " (reservation #" << reservationId << ")\n";

    const std::string name = promptLine("Your name (empty = cancel): ");
    if (name.empty()) {
        const auto cancelled = sendAndReceive(sock, "CANCEL " + reservationId);
        std::cout << "Cancellation: " << cancelled.status << '\n';
        return true;
    }

    std::cout << "Insert coins as 'value count' pairs. Empty line = done.\n"
              << "Example: '500 1' inserts one 5.00 zl coin.\n";

    std::map<long long, int> inserted;
    while (true) {
        const std::string line = promptLine("> ");
        if (line.empty()) break;
        std::istringstream is(line);
        long long value = 0;
        int count = 0;
        if (!(is >> value >> count) || value <= 0 || count <= 0) {
            std::cout << "Invalid input, try again.\n";
            continue;
        }
        inserted[value] += count;
    }

    std::string coinsToken;
    for (auto it = inserted.rbegin(); it != inserted.rend(); ++it) {
        if (!coinsToken.empty()) coinsToken += ',';
        coinsToken += std::to_string(it->first);
        coinsToken += 'x';
        coinsToken += std::to_string(it->second);
    }
    if (coinsToken.empty()) coinsToken = "-";

    const auto answer = sendAndReceive(
        sock, "FINALIZE " + reservationId + ' ' + coinsToken + ' ' + name);

    if (answer.status == "OK") {
        std::istringstream is(answer.rest);
        std::string receipt, change;
        is >> receipt >> change;
        std::cout << "Purchase successful. Receipt #" << receipt
                  << " for \"" << ticketName << "\"\n";
        std::cout << "Change:\n";
        printCoinsHumanReadable(change);
    } else if (answer.status == "REJECTED") {
        std::cout << "Transaction rejected (insufficient money or no exact change).\n";
        std::cout << "Returned coins:\n";
        printCoinsHumanReadable(answer.rest);
    } else {
        std::cout << "Server: " << answer.status << ' ' << answer.rest << '\n';
    }
    return true;
}

bool actionCash(TcpSocket& sock) {
    const auto a = sendAndReceive(sock, "CASH");
    if (!a.ok) {
        std::cout << "Server: " << a.status << '\n';
        return true;
    }
    std::cout << "Cash drawer:\n";
    printCoinsHumanReadable(a.rest);
    return true;
}

void printMenu() {
    std::cout << "\nTicket machine\n"
              << "  1 - Show available tickets\n"
              << "  2 - Buy a ticket\n"
              << "  3 - Show machine cash drawer\n"
              << "  0 - Quit\n"
              << "Choice: ";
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
        }
    }

    try {
        ticket_vending::net::NetSubsystem net;
        TcpSocket sock = ticket_vending::net::connectTo(host, port);
        std::cout << "Connected to " << host << ':' << port << "\n\n";

        Catalog cat;
        fetchAndPrintCatalog(sock, cat);

        while (true) {
            printMenu();
            std::string choice;
            if (!std::getline(std::cin, choice)) break;
            if (choice == "0" || choice == "q") {
                sock.sendLine("QUIT");
                break;
            }
            if (choice == "1") { fetchAndPrintCatalog(sock, cat); }
            else if (choice == "2") { actionPurchase(sock); }
            else if (choice == "3") { actionCash(sock); }
            else if (!choice.empty()) { std::cout << "Unknown choice.\n"; }
        }
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
