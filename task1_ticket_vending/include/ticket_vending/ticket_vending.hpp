#pragma once

/**
 * @file
 * @brief Ticket vending machine core.
 *
 * Holds the ticket pool, accepts coins, gives change back. Money is stored in
 * cents so we don't fight floating-point rounding. The server is thread-safe,
 * so the TCP front-end can talk to many clients at once.
 */

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace ticket_vending {

/** @brief Money amount in cents. 100 = 1.00 zl. */
using MoneyCents = int64_t;

/** @brief Id handed out to the client when they reserve a ticket. */
using ReservationId = uint64_t;

/**
 * @brief One row of the initial ticket pool.
 *
 * Tells the machine which kinds of tickets to put on sale and how many of each.
 */
struct TicketPoolItem {
    std::string name;        ///< Shown to the user, e.g. "Single ride".
    MoneyCents priceCents{}; ///< Price of one ticket in cents.
    int count{};             ///< How many tickets of this kind to load.
};

/** @brief Coin counts indexed by face value (in cents). */
using CoinInventory = std::map<MoneyCents, int>;

/**
 * @brief One row of the catalog the server sends to clients.
 */
struct CatalogEntry {
    int kindNumber{};        ///< 1-based number the user picks from.
    std::string name;        ///< Human-readable name.
    MoneyCents priceCents{}; ///< Price in cents.
    int available{};         ///< How many are still up for grabs.
};

/**
 * @brief What finalizePurchase() returns.
 *
 * On success we keep the paid coins and give back change. On faliure the
 * inserted coins are handed back in full.
 */
struct PurchaseResult {
    bool success{};                                ///< True if the sale went through.
    std::vector<MoneyCents> changeCoins{};         ///< Change given back (only on success).
    std::vector<MoneyCents> returnedCoins{};       ///< Coins refunded (only on failure).
    std::optional<uint64_t> ticketReceiptNumber{}; ///< Receipt number, if one was saved.
};

/**
 * @brief Saved record of a sold ticket.
 */
struct SaleReceipt {
    uint64_t receiptNumber{};
    std::string customerName{};
    std::string ticketName; ///< Name from the catalog at the time of sale.
    MoneyCents priceCents{};
};

/**
 * @brief The actual vending machine.
 *
 * Construct it once and share it between threads. A background thread cleans
 * up expired reservations; it is joined automatically in the destructor.
 */
class TicketServer {
public:
    /**
     * @param ticketPool         Tickets to put into the machine at startup.
     * @param initialCash        Coins already in the cash drawer.
     * @param reservationTimeout How long a reservation lives before it dies.
     */
    TicketServer(std::vector<TicketPoolItem> ticketPool,
                  CoinInventory initialCash,
                  std::chrono::seconds reservationTimeout);
    ~TicketServer();

    TicketServer(const TicketServer&) = delete;
    TicketServer& operator=(const TicketServer&) = delete;

    /**
     * @brief Current catalog snapshot.
     * @return One row per ticket kind. Kind numbers stay the same for the
     *         whole lifetime of the server.
     */
    std::vector<CatalogEntry> catalog() const;

    /**
     * @brief Reserve one ticket of the given kind.
     *
     * @param kindNumber 1-based kind number from catalog().
     * @return Reservation id on success, or std::nullopt if nothing is left.
     */
    std::optional<ReservationId> reserveTicket(int kindNumber);

    /**
     * @brief Pay for a reserved ticket.
     *
     * On success the change is given back and a receipt is stored. On failure
     * (wrong amount / no exact change / timeout) the inserted coins are
     * returned untouched.
     *
     * @param reservationId Id previously returned by reserveTicket().
     * @param customerName  Name written into the receipt.
     * @param insertedCoins Coins the user put into the slot.
     */
    PurchaseResult finalizePurchase(ReservationId reservationId,
                                     std::string customerName,
                                     CoinInventory insertedCoins);

    /**
     * @brief Drop a reservation early.
     * @return True if the id was actually active.
     */
    bool cancelReservation(ReservationId reservationId);

    /** @brief How many tickets of the given kind are still available. */
    int availableTickets(int kindNumber) const;

    /** @brief Look up a saved receipt by its number. */
    std::optional<SaleReceipt> getReceipt(uint64_t receiptNumber) const;

    /** @brief Snapshot of the coins currently in the drawer. */
    CoinInventory cashSnapshot() const;

private:
    enum class TicketStatus { Available, Reserved, Sold };

    struct TicketKind {
        std::string name;
        MoneyCents priceCents{};
    };

    struct Ticket {
        uint64_t index{};
        int kindIndex{}; ///< 0-based index into kinds_.
        TicketStatus status{TicketStatus::Available};
        std::optional<ReservationId> reservationId{};
    };

    struct Reservation {
        ReservationId id{};
        size_t ticketIndex{};
        std::chrono::steady_clock::time_point expiresAt{};
    };

    static std::vector<MoneyCents> expandCoins(const CoinInventory& coins);

    void cleanupLoop();

    std::chrono::seconds reservationTimeout_{};
    std::vector<TicketKind> kinds_;
    std::vector<Ticket> tickets_;
    std::map<ReservationId, Reservation> reservations_;
    CoinInventory cash_{};
    uint64_t nextReceiptNumber_{1};
    ReservationId nextReservationId_{1};

    mutable std::mutex mutex_;
    std::condition_variable stopCv_;
    bool stop_{false};
    std::thread cleanupThread_;

    std::map<uint64_t, SaleReceipt> receipts_;
};

}
