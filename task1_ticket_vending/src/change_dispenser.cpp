#include "ticket_vending/change_dispenser.hpp"

#include <algorithm>
#include <limits>
#include <vector>

namespace ticket_vending {

namespace {

// We turn the bounded-coin problem into 0/1 knapsack by binary-decomposing
// each stack (count C -> groups of 1, 2, 4, ..., remainder). Any count from
// 0..C can then be represented as a subset of these groups.
struct Item {
    MoneyCents valueSumCents{};
    int coinsCount{};
    MoneyCents denomValue{};
};

std::vector<Item> binaryDecomposeInventory(const CoinInventory& cash) {
    std::vector<Item> items;
    for (const auto& [denomValue, count] : cash) {
        if (count <= 0) {
            continue;
        }
        int remaining = count;
        int chunk = 1;
        while (remaining > 0) {
            const int useCount = std::min(chunk, remaining);
            items.push_back(Item{
                denomValue * static_cast<MoneyCents>(useCount),
                useCount,
                denomValue,
            });
            remaining -= useCount;
            if (chunk <= std::numeric_limits<int>::max() / 2) {
                chunk *= 2;
            } else {
                chunk = std::numeric_limits<int>::max();
            }
        }
    }
    return items;
}

}

ChangeResult ChangeDispenser::tryDispenseChange(MoneyCents changeAmountCents, CoinInventory& cash) {
    if (changeAmountCents < 0) {
        return ChangeResult{false, {}};
    }
    if (changeAmountCents == 0) {
        return ChangeResult{true, {}};
    }
    if (changeAmountCents > static_cast<MoneyCents>(std::numeric_limits<int>::max())) {
        return ChangeResult{false, {}};
    }

    const std::vector<Item> items = binaryDecomposeInventory(cash);
    const int targetCents = static_cast<int>(changeAmountCents);
    constexpr int kInf = std::numeric_limits<int>::max() / 2;

    // dp[a] = minimum coin count to make exactly `a` cents using a subset of items.
    std::vector<int> dp(static_cast<size_t>(targetCents) + 1u, kInf);
    std::vector<int> prevAmount(dp.size(), -1);
    std::vector<int> prevItem(dp.size(), -1);
    dp[0] = 0;

    for (int itemIndex = 0; itemIndex < static_cast<int>(items.size()); ++itemIndex) {
        const auto& item = items[static_cast<size_t>(itemIndex)];
        if (item.valueSumCents <= 0 || item.valueSumCents > changeAmountCents) {
            continue;
        }
        const int weight = static_cast<int>(item.valueSumCents);

        for (int amount = targetCents; amount >= weight; --amount) {
            if (dp[static_cast<size_t>(amount - weight)] >= kInf) {
                continue;
            }
            const int candidate = dp[static_cast<size_t>(amount - weight)] + item.coinsCount;
            if (candidate < dp[static_cast<size_t>(amount)]) {
                dp[static_cast<size_t>(amount)] = candidate;
                prevAmount[static_cast<size_t>(amount)] = amount - weight;
                prevItem[static_cast<size_t>(amount)] = itemIndex;
            }
        }
    }

    if (dp[static_cast<size_t>(targetCents)] >= kInf) {
        return ChangeResult{false, {}};
    }

    CoinInventory coinsToRemove;
    int amount = targetCents;
    while (amount > 0) {
        const int itemIndex = prevItem[static_cast<size_t>(amount)];
        const int prev = prevAmount[static_cast<size_t>(amount)];
        if (itemIndex < 0 || prev < 0) {
            return ChangeResult{false, {}};
        }
        const auto& item = items[static_cast<size_t>(itemIndex)];
        coinsToRemove[item.denomValue] += item.coinsCount;
        amount = prev;
    }

    for (const auto& [denomValue, useCount] : coinsToRemove) {
        auto it = cash.find(denomValue);
        if (it == cash.end() || it->second < useCount) {
            return ChangeResult{false, {}};
        }
        it->second -= useCount;
        if (it->second == 0) {
            cash.erase(it);
        }
    }

    ChangeResult result;
    result.possible = true;
    for (const auto& [denomValue, useCount] : coinsToRemove) {
        for (int i = 0; i < useCount; ++i) {
            result.coins.push_back(denomValue);
        }
    }
    return result;
}

}
