#include <gtest/gtest.h>

#include "ticket_vending/ticket_vending.hpp"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

using namespace ticket_vending;

namespace {

std::vector<TicketPoolItem> singleKindPool(const std::string& name, MoneyCents price, int count) {
    return {TicketPoolItem{name, price, count}};
}

}

TEST(TicketVending, CatalogReportsKindsInInsertionOrder) {
    CoinInventory cash;
    std::vector<TicketPoolItem> pool{
        TicketPoolItem{"Single ride", 350, 4},
        TicketPoolItem{"Reduced", 170, 2},
    };
    TicketServer server(pool, cash, std::chrono::seconds(5));

    const auto cat = server.catalog();
    ASSERT_EQ(cat.size(), 2u);
    EXPECT_EQ(cat[0].kindNumber, 1);
    EXPECT_EQ(cat[0].name, "Single ride");
    EXPECT_EQ(cat[0].priceCents, 350);
    EXPECT_EQ(cat[0].available, 4);
    EXPECT_EQ(cat[1].kindNumber, 2);
    EXPECT_EQ(cat[1].name, "Reduced");
    EXPECT_EQ(cat[1].available, 2);
}

TEST(TicketVending, SuccessfulPurchaseUsesMinimalCoins) {
    CoinInventory cash;
    cash[200] = 1;
    cash[100] = 5;
    cash[50] = 2;

    TicketServer server(singleKindPool("Single ride", 350, 1), cash, std::chrono::seconds(2));

    auto reservationId = server.reserveTicket(1);
    ASSERT_TRUE(reservationId.has_value());

    CoinInventory inserted;
    inserted[500] = 1;

    auto result = server.finalizePurchase(*reservationId, "Jan Kowalski", inserted);
    EXPECT_TRUE(result.success);
    ASSERT_TRUE(result.ticketReceiptNumber.has_value());

    std::sort(result.changeCoins.begin(), result.changeCoins.end());
    ASSERT_EQ(result.changeCoins.size(), static_cast<size_t>(2));
    EXPECT_EQ(result.changeCoins[0], 50);
    EXPECT_EQ(result.changeCoins[1], 100);

    EXPECT_EQ(server.availableTickets(1), 0);

    const auto receipt = server.getReceipt(*result.ticketReceiptNumber);
    ASSERT_TRUE(receipt.has_value());
    EXPECT_EQ(receipt->ticketName, "Single ride");
    EXPECT_EQ(receipt->priceCents, 350);

    const auto afterCash = server.cashSnapshot();
    EXPECT_EQ(afterCash.at(200), 1);
    EXPECT_EQ(afterCash.at(100), 4);
    EXPECT_EQ(afterCash.at(50), 1);
    EXPECT_EQ(afterCash.at(500), 1);
}

TEST(TicketVending, CancelReleasesReservationImmediately) {
    CoinInventory cash{{200, 1}, {100, 5}, {50, 2}};
    TicketServer server(singleKindPool("Single", 350, 1), cash, std::chrono::seconds(5));

    auto reservationId = server.reserveTicket(1);
    ASSERT_TRUE(reservationId.has_value());

    EXPECT_TRUE(server.cancelReservation(*reservationId));
    EXPECT_EQ(server.availableTickets(1), 1);

    auto reservationId2 = server.reserveTicket(1);
    EXPECT_TRUE(reservationId2.has_value());
}

TEST(TicketVending, TimeoutReleasesReservation) {
    CoinInventory cash{{200, 1}, {100, 5}, {50, 2}};
    TicketServer server(singleKindPool("Single", 350, 1), cash, std::chrono::seconds(1));

    auto reservationId = server.reserveTicket(1);
    ASSERT_TRUE(reservationId.has_value());

    std::this_thread::sleep_for(std::chrono::milliseconds(1200));

    EXPECT_EQ(server.availableTickets(1), 1);
    auto reservationId2 = server.reserveTicket(1);
    EXPECT_TRUE(reservationId2.has_value());
}

TEST(TicketVending, InsufficientChangeRejectsAndRefunds) {
    CoinInventory cash{{200, 10}};
    TicketServer server(singleKindPool("Day pass", 280, 1), cash, std::chrono::seconds(2));

    auto reservationId = server.reserveTicket(1);
    ASSERT_TRUE(reservationId.has_value());

    CoinInventory inserted;
    inserted[500] = 1;

    auto result = server.finalizePurchase(*reservationId, "Anna", inserted);
    EXPECT_FALSE(result.success);
    EXPECT_FALSE(result.ticketReceiptNumber.has_value());
    ASSERT_EQ(result.returnedCoins.size(), static_cast<size_t>(1));
    EXPECT_EQ(result.returnedCoins[0], 500);

    EXPECT_EQ(server.availableTickets(1), 1);

    const auto afterCash = server.cashSnapshot();
    EXPECT_EQ(afterCash.at(200), 10);
    EXPECT_TRUE(afterCash.find(500) == afterCash.end());
}

TEST(TicketVending, ConcurrentReserveOnlyOneSucceeds) {
    CoinInventory cash{{200, 1}, {100, 5}, {50, 2}};
    TicketServer server(singleKindPool("Single", 350, 1), cash, std::chrono::seconds(2));

    std::optional<ReservationId> r1;
    std::optional<ReservationId> r2;

    std::mutex m;
    std::condition_variable cv;
    int readyCount = 0;
    bool start = false;

    auto worker = [&](std::optional<ReservationId>& out) {
        {
            std::unique_lock lk(m);
            ++readyCount;
            if (readyCount == 2) start = true;
            cv.notify_all();
            cv.wait(lk, [&]() { return start; });
        }
        out = server.reserveTicket(1);
    };

    std::thread t1(worker, std::ref(r1));
    std::thread t2(worker, std::ref(r2));
    t1.join();
    t2.join();

    ASSERT_TRUE(r1.has_value() || r2.has_value());
    EXPECT_FALSE(r1.has_value() && r2.has_value());

    const auto chosenId = r1.has_value() ? r1 : r2;
    CoinInventory inserted;
    inserted[500] = 1;

    auto result = server.finalizePurchase(*chosenId, "User", inserted);
    EXPECT_TRUE(result.success);
    EXPECT_EQ(server.availableTickets(1), 0);
}

TEST(TicketVending, ReserveUnknownKindFails) {
    CoinInventory cash{{200, 5}};
    TicketServer server(singleKindPool("Single", 350, 1), cash, std::chrono::seconds(2));
    EXPECT_FALSE(server.reserveTicket(0).has_value());
    EXPECT_FALSE(server.reserveTicket(99).has_value());
}
