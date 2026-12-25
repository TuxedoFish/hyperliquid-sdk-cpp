#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "../types/ResponseTypes.h"

namespace hyperliquid {

// One coin's book from the `l2` stream: applySnapshot() with the snapshot sent on subscribe
// (onL2Snapshot), then applyDiff() with each diff (onL2Diff). See L2BookDiff for the diff rules.
// Hyperliquid sends no sequence numbers, so a lost message can't be seen directly: a removal index
// outside the book makes applyDiff() return Inconsistent, and matches() checks the book against an
// l2Book snapshot stamped with the same time. Either way, resubscribe for a fresh snapshot.
class L2BookBuilder {
public:
    struct Level
    {
        std::string px;
        std::string sz;
        double price;
    };

    enum class Result { Applied, AlreadyInSnapshot, NoSnapshot, Inconsistent };

    void applySnapshot(const L2BookSnapshot& snapshot);
    Result applyDiff(const L2BookDiff& diff);
    bool matches(const L2BookSnapshot& snapshot) const;  // same levels, prices and sizes
    void reset();

    bool valid() const { return valid_; }
    uint64_t time() const { return time_; }               // time of the last snapshot or diff applied
    const std::vector<Level>& bids() const { return bids_; }  // best first
    const std::vector<Level>& asks() const { return asks_; }  // best first

private:
    std::vector<Level> bids_;
    std::vector<Level> asks_;
    uint64_t snapshotTime_ = 0;
    uint64_t time_ = 0;
    bool valid_ = false;
};

}
