#include "ticket_vending/ticket_vending.hpp"

#include "ticket_vending/change_dispenser.hpp"

#include <algorithm>
#include <thread>

namespace ticket_vending {

TicketServer::TicketServer(std::vector<TicketPoolItem> ticketPool,
                           CoinInventory initialCash,
                           std::chrono::seconds reservationTimeout)
    : reservationTimeout_(reservationTimeout),
      cash_(std::move(initialCash)) {
    uint64_t ticketIndex = 1;
    for (std::size_t k = 0; k < ticketPool.size(); ++k) {
        auto& item = ticketPool[k];
        TicketKind kind;
        kind.name = std::move(item.name);
        kind.priceCents = item.priceCents;
        kinds_.push_back(std::move(kind));

        for (int i = 0; i < item.count; ++i) {
            Ticket t;
            t.index = ticketIndex++;
            t.kindIndex = static_cast<int>(k);
            t.status = TicketStatus::Available;
            tickets_.push_back(t);
        }
    }

    cleanupThread_ = std::thread([this]() { cleanupLoop(); });
}

TicketServer::~TicketServer() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    stopCv_.notify_all();
    if (cleanupThread_.joinable()) {
        cleanupThread_.join();
    }
}

std::vector<MoneyCents> TicketServer::expandCoins(const CoinInventory& coins) {
    std::vector<MoneyCents> result;
    for (const auto& [coinValue, count] : coins) {
        for (int i = 0; i < count; ++i) {
            result.push_back(coinValue);
        }
    }
    return result;
}

void TicketServer::cleanupLoop() {
    std::unique_lock lock(mutex_);
    while (!stop_) {
        // Wake up either when the closest reservation expires, or when a stop
        // is requested. If there are no reservations at all, just sleep for a
        // bounded time so we still react to stop_ promptly.
        auto wakeAt = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        for (const auto& [_, r] : reservations_) {
            if (r.expiresAt < wakeAt) {
                wakeAt = r.expiresAt;
            }
        }

        stopCv_.wait_until(lock, wakeAt, [&] { return stop_; });
        if (stop_) {
            break;
        }

        const auto now = std::chrono::steady_clock::now();
        for (auto it = reservations_.begin(); it != reservations_.end();) {
            if (it->second.expiresAt <= now) {
                const size_t ticketIdx = it->second.ticketIndex;
                tickets_[ticketIdx].status = TicketStatus::Available;
                tickets_[ticketIdx].reservationId.reset();
                it = reservations_.erase(it);
            } else {
                ++it;
            }
        }
    }
}

std::optional<ReservationId> TicketServer::reserveTicket(int kindNumber) {
    const auto now = std::chrono::steady_clock::now();
    std::lock_guard lock(mutex_);

    if (kindNumber < 1 || static_cast<std::size_t>(kindNumber) > kinds_.size()) {
        return std::nullopt;
    }
    const int kindIdx = kindNumber - 1;

    for (size_t i = 0; i < tickets_.size(); ++i) {
        if (tickets_[i].status != TicketStatus::Available) continue;
        if (tickets_[i].kindIndex != kindIdx) continue;

        const ReservationId reservationId = nextReservationId_++;
        tickets_[i].status = TicketStatus::Reserved;
        tickets_[i].reservationId = reservationId;

        Reservation reservation;
        reservation.id = reservationId;
        reservation.ticketIndex = i;
        reservation.expiresAt = now + reservationTimeout_;
        reservations_[reservationId] = reservation;

        return reservationId;
    }

    return std::nullopt;
}

std::vector<CatalogEntry> TicketServer::catalog() const {
    std::lock_guard lock(mutex_);
    std::vector<CatalogEntry> entries;
    entries.reserve(kinds_.size());
    for (std::size_t k = 0; k < kinds_.size(); ++k) {
        CatalogEntry e;
        e.kindNumber = static_cast<int>(k) + 1;
        e.name = kinds_[k].name;
        e.priceCents = kinds_[k].priceCents;
        e.available = 0;
        for (const auto& t : tickets_) {
            if (t.kindIndex == static_cast<int>(k) && t.status == TicketStatus::Available) {
                ++e.available;
            }
        }
        entries.push_back(std::move(e));
    }
    return entries;
}

PurchaseResult TicketServer::finalizePurchase(ReservationId reservationId,
                                              std::string customerName,
                                              CoinInventory insertedCoins) {
    const std::vector<MoneyCents> insertedCoinsFlat = expandCoins(insertedCoins);

    std::lock_guard lock(mutex_);

    auto it = reservations_.find(reservationId);
    if (it == reservations_.end()) {
        // No active reservation: refund whatever the customer handed us.
        PurchaseResult rejected;
        rejected.success = false;
        rejected.returnedCoins = insertedCoinsFlat;
        return rejected;
    }

    const Reservation reservation = it->second;
    const size_t ticketIdx = reservation.ticketIndex;
    const int kindIdx = tickets_[ticketIdx].kindIndex;
    const auto now = std::chrono::steady_clock::now();

    auto rollbackAndRefund = [&]() {
        tickets_[ticketIdx].status = TicketStatus::Available;
        tickets_[ticketIdx].reservationId.reset();
        reservations_.erase(it);

        PurchaseResult rejected;
        rejected.success = false;
        rejected.returnedCoins = insertedCoinsFlat;
        return rejected;
    };

    if (reservation.expiresAt <= now) {
        return rollbackAndRefund();
    }

    const MoneyCents ticketPriceCents = kinds_[kindIdx].priceCents;

    MoneyCents insertedTotal = 0;
    for (const auto& [coinValue, count] : insertedCoins) {
        if (count > 0) {
            insertedTotal += coinValue * static_cast<MoneyCents>(count);
        }
    }

    if (insertedTotal < ticketPriceCents) {
        return rollbackAndRefund();
    }

    const MoneyCents changeAmountCents = insertedTotal - ticketPriceCents;

    // Compute change against a copy of the cash drawer so that a failure
    // leaves the real drawer untouched. Inserted coins are part of the pool
    // of coins available to make change with.
    CoinInventory trialCash = cash_;
    for (const auto& [coinValue, count] : insertedCoins) {
        if (count > 0) {
            trialCash[coinValue] += count;
        }
    }

    ChangeResult changeRes = ChangeDispenser::tryDispenseChange(changeAmountCents, trialCash);
    if (!changeRes.possible) {
        return rollbackAndRefund();
    }

    cash_ = std::move(trialCash);

    tickets_[ticketIdx].status = TicketStatus::Sold;
    tickets_[ticketIdx].reservationId.reset();

    const uint64_t receiptNumber = nextReceiptNumber_++;
    SaleReceipt receipt;
    receipt.receiptNumber = receiptNumber;
    receipt.customerName = std::move(customerName);
    receipt.ticketName = kinds_[kindIdx].name;
    receipt.priceCents = ticketPriceCents;

    receipts_[receiptNumber] = receipt;
    reservations_.erase(it);

    PurchaseResult ok;
    ok.success = true;
    ok.changeCoins = std::move(changeRes.coins);
    ok.ticketReceiptNumber = receiptNumber;
    return ok;
}

bool TicketServer::cancelReservation(ReservationId reservationId) {
    std::lock_guard lock(mutex_);

    auto it = reservations_.find(reservationId);
    if (it == reservations_.end()) {
        return false;
    }

    const size_t ticketIdx = it->second.ticketIndex;
    tickets_[ticketIdx].status = TicketStatus::Available;
    tickets_[ticketIdx].reservationId.reset();
    reservations_.erase(it);
    return true;
}

int TicketServer::availableTickets(int kindNumber) const {
    std::lock_guard lock(mutex_);
    if (kindNumber < 1 || static_cast<std::size_t>(kindNumber) > kinds_.size()) {
        return 0;
    }
    const int kindIdx = kindNumber - 1;
    int count = 0;
    for (const auto& ticket : tickets_) {
        if (ticket.status == TicketStatus::Available && ticket.kindIndex == kindIdx) {
            ++count;
        }
    }
    return count;
}

std::optional<SaleReceipt> TicketServer::getReceipt(uint64_t receiptNumber) const {
    std::lock_guard lock(mutex_);

    auto it = receipts_.find(receiptNumber);
    if (it == receipts_.end()) {
        return std::nullopt;
    }
    return it->second;
}

CoinInventory TicketServer::cashSnapshot() const {
    std::lock_guard lock(mutex_);
    return cash_;
}

}
