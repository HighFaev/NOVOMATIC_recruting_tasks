#pragma once

/**
 * @file
 * @brief Gives back exact change from the coins in the drawer.
 *
 * Works with any coin set: no assumption that the coins are "canonical" (like
 * 1-2-5-10-20-50). We solve it as a small subset-sum problem, so we never
 * refuse change when an exact combination exists.
 */

#include <cstdint>
#include <map>
#include <vector>

namespace ticket_vending {

using MoneyCents = int64_t;
using CoinInventory = std::map<MoneyCents, int>;

/**
 * @brief Result of trying to make change.
 */
struct ChangeResult {
    bool possible{};                 ///< True when we managed to make exact change.
    std::vector<MoneyCents> coins{}; ///< Picked coins (only filled when possible == true).
};

/**
 * @brief Pure helper wrapper around tryDispenseChange().
 */
class ChangeDispenser {
public:
    /**
     * @brief Try to pick coins that sum up to a given amount.
     *
     * On success the picked coins are removed from @p cash. On failure
     * @p cash is left untouched so the caller can just hand the money back.
     *
     * @param changeAmountCents How much change we need to give back.
     * @param cash              Available coins; modified on success.
     * @return What we picked, or a negative answer.
     */
    static ChangeResult tryDispenseChange(MoneyCents changeAmountCents, CoinInventory& cash);
};

}
