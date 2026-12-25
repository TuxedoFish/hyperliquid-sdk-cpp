#include "hyperliquid/websocket/L2BookBuilder.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <functional>
#include <limits>

namespace hyperliquid {

namespace {

double toDouble(std::string_view sv)
{
    double val = std::numeric_limits<double>::quiet_NaN();
    std::from_chars(sv.data(), sv.data() + sv.size(), val);
    return val;
}

void loadSide(std::vector<L2BookBuilder::Level>& side, const std::array<PriceLevel, L2_BOOK_MAX_LEVELS>& levels,
              uint8_t count)
{
    side.clear();
    for (uint8_t i = 0; i < count; i++)
    {
        side.push_back({std::string(levels[i].px), std::string(levels[i].sz), toDouble(levels[i].px)});
    }
}

// Removals first (indices into the book before this diff), then each level replaces the one at its
// price or is inserted in price order. False if a removal index isn't in the book.
bool applySide(std::vector<L2BookBuilder::Level>& side, bool isBid,
               const std::array<uint8_t, L2_BOOK_MAX_LEVELS>& removals, uint8_t numRemovals,
               const std::array<L2DiffLevel, L2_BOOK_MAX_LEVELS>& levels, uint8_t numLevels)
{
    std::array<uint8_t, L2_BOOK_MAX_LEVELS> order{};
    std::copy_n(removals.begin(), numRemovals, order.begin());
    std::sort(order.begin(), order.begin() + numRemovals, std::greater<>());
    for (uint8_t i = 0; i < numRemovals; i++)
    {
        if (order[i] >= side.size() || (i > 0 && order[i] == order[i - 1])) return false;
        side.erase(side.begin() + order[i]);
    }

    for (uint8_t i = 0; i < numLevels; i++)
    {
        double price = toDouble(levels[i].px);
        auto it = std::find_if(side.begin(), side.end(), [&](const L2BookBuilder::Level& l)
        {
            return isBid ? l.price <= price : l.price >= price;
        });
        if (it != side.end() && it->price == price)
        {
            it->sz = std::string(levels[i].sz);
        }
        else
        {
            side.insert(it, {std::string(levels[i].px), std::string(levels[i].sz), price});
        }
    }
    return true;
}

bool sameSide(const std::vector<L2BookBuilder::Level>& side, const std::array<PriceLevel, L2_BOOK_MAX_LEVELS>& levels,
              uint8_t count)
{
    if (side.size() != count) return false;
    for (uint8_t i = 0; i < count; i++)
    {
        if (side[i].price != toDouble(levels[i].px) || toDouble(side[i].sz) != toDouble(levels[i].sz)) return false;
    }
    return true;
}

}

void L2BookBuilder::applySnapshot(const L2BookSnapshot& snapshot)
{
    loadSide(bids_, snapshot.bids, snapshot.numBids);
    loadSide(asks_, snapshot.asks, snapshot.numAsks);
    snapshotTime_ = time_ = snapshot.time;
    valid_ = true;
}

L2BookBuilder::Result L2BookBuilder::applyDiff(const L2BookDiff& diff)
{
    if (!valid_) return Result::NoSnapshot;
    if (diff.time <= snapshotTime_) return Result::AlreadyInSnapshot;
    if (diff.truncated
        || !applySide(bids_, true, diff.bidRemovals, diff.numBidRemovals, diff.bidLevels, diff.numBidLevels)
        || !applySide(asks_, false, diff.askRemovals, diff.numAskRemovals, diff.askLevels, diff.numAskLevels))
    {
        valid_ = false;
        return Result::Inconsistent;
    }
    time_ = diff.time;
    return Result::Applied;
}

bool L2BookBuilder::matches(const L2BookSnapshot& snapshot) const
{
    return valid_ && sameSide(bids_, snapshot.bids, snapshot.numBids) && sameSide(asks_, snapshot.asks, snapshot.numAsks);
}

void L2BookBuilder::reset()
{
    bids_.clear();
    asks_.clear();
    snapshotTime_ = time_ = 0;
    valid_ = false;
}

}
