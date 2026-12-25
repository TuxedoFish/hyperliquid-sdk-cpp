#include <gtest/gtest.h>

#include "hyperliquid/websocket/L2BookBuilder.h"
#include "hyperliquid/websocket/WebsocketMessageParser.h"
#include "hyperliquid/websocket/WebsocketMessageHandler.h"

using namespace hyperliquid;

namespace
{
    // Real mainnet capture (xyz:CRCL, 2026-12-25): the `l2` snapshot, eight compressed diffs, and an
    // l2Book snapshot stamped with the same time as the last diff, received just before it.
    const std::vector<std::string> kCapture = {
    R"HL({"channel":"l2","data":{"s":{"coin":"xyz:CRCL","time":1798203669618,"levels":[[{"px":"48.496","sz":"11.682","n":1},{"px":"48.495","sz":"26.481","n":2},{"px":"48.494","sz":"31.062","n":2},{"px":"48.491","sz":"82.485","n":1},{"px":"48.49","sz":"41.246","n":1},{"px":"48.488","sz":"2.052","n":1},{"px":"48.487","sz":"1.633","n":1},{"px":"48.485","sz":"1.633","n":1},{"px":"48.484","sz":"45.016","n":2},{"px":"48.482","sz":"125.995","n":3},{"px":"48.48","sz":"48.058","n":1},{"px":"48.479","sz":"4.725","n":2},{"px":"48.477","sz":"123.759","n":1},{"px":"48.476","sz":"45.982","n":1},{"px":"48.475","sz":"69.128","n":1},{"px":"48.474","sz":"1.633","n":1},{"px":"48.473","sz":"82.364","n":1},{"px":"48.472","sz":"8.134","n":1},{"px":"48.469","sz":"1.633","n":1},{"px":"48.467","sz":"10.761","n":1}],[{"px":"48.503","sz":"41.235","n":1},{"px":"48.504","sz":"4.086","n":2},{"px":"48.505","sz":"19.721","n":1},{"px":"48.506","sz":"41.232","n":1},{"px":"48.508","sz":"130.074","n":4},{"px":"48.509","sz":"49.695","n":2},{"px":"48.51","sz":"21.792","n":1},{"px":"48.512","sz":"82.364","n":1},{"px":"48.515","sz":"62.404","n":2},{"px":"48.516","sz":"82.364","n":1},{"px":"48.518","sz":"5.762","n":2},{"px":"48.519","sz":"30.915","n":1},{"px":"48.52","sz":"0.705","n":1},{"px":"48.523","sz":"123.659","n":1},{"px":"48.524","sz":"208.301","n":1},{"px":"48.526","sz":"1.557","n":1},{"px":"48.527","sz":"43.274","n":1},{"px":"48.534","sz":"92.718","n":1},{"px":"48.535","sz":"5.666","n":1},{"px":"48.538","sz":"247.275","n":1}]]}}})HL",
    R"HL({"channel":"l2","data":{"c":"VY69DoJAEITfZerNZndvj/tpaa1syVW2FkYtVMK7CwkEKCff5JsZcUPF5/ur/bW/gPBG1VSySeiSqEfCHXUYRjzmnmf2YiC8lqBs7phoZ7mszFg6OyNdkbNawNRod0bZoIbMUU7SKNtgEE5dPlqj5tWqVtgtzd5GeC6PjZRkXtFAWlqb/g=="}})HL",
    R"HL({"channel":"l2","data":{"c":"ZVO5TkQxDPyX1JYVXzm23ZaKdvUqWgoEFMDq/TuJFK9iKKOJx3Mk9/SSLunr++dyfb4+JUif6UK1N85Saq6UIb2my+12T2/jnjbUpgnSxzwQslE6YcN4xzhitDCijFprAGt3EItIhOqCdO77M/bQgpniuirbWImMrrIy9nFvd1B8G7FgbT0MlrI4BUc+EbIFMSOrRcyds1YsUaYz0gglhylzxpaRJDow8W2TcZx2C8YLLB2baToP2Orrjs44daBbfd1pibCVWG13pdOEauyoP1Kbg9Fh92qVsdWQjC2hZmgSmrVMC6PcUKIWy+6BbBQY1ln2J0FYpO2JWnYLjQdlsG65+b6eceSwBWrklCrILTRh5B4IzaIFelD+U8JuoDNWjQZYlpIZtAxd53FAep+fkBRIoIABA0EevTIodCACMqACVIEaUD+O8xc="}})HL",
    R"HL({"channel":"l2","data":{"c":"XZO7biMxDEX/RTVBiC9RdJt2q20DV9tuESQp8kD+PZxAcobubJwh7yUv9dn+tUt7e/+4PPx9+NOgvbYLeUzuMpxYCdr/dnl8/GxP+Z1O1GEN2kv+IUbxaF9wYrxZnzhdCjRdUDC01pkspITsXssWIhxqhehc6KiaVJkvRpI2e3WiY8FEdxMoLfTTszqRrcdCqD6LoNwEc4RZx5PfyZm4lvHSY3V0q5C3oHSMu23yTU+RSEtT3hHpRJNRGMUSpC7oXAXJFhQn9HkHF+uoo/bsc6ERyJxernA6mC0oloLFS+xlzzyJHOh8SrF3RnllVS62S0bNTErV3ooO1Go/tsljmVwDiu2Re2DUnlvsOIgM+aRmffsnRY9i0vr2H4pK5f6s756Sz4TrMu22TMEeZQTLmPfTC6yPwX5z9Rw9L/xslLfR0XFKmd1YVnhkijaO9K7Qno9HTwHkQAPIgASIgQioQ8AEhwEGCgIMBD0Tp/zlyY7PHGher1/f"}})HL",
    R"HL({"channel":"l2","data":{"c":"dZO9UsQwDITfxbVGE/1YttNeS0V7k4qWggEK4ObeHV2wQ5SD0vNppdXavqSnNKePz6/59Hh6SJDe00ylVZ7EChU1SM9pPp8v6cXrtKJaTpDe/MCKU+V0hV+WW2eCjQ9IO6qMWVqUUWdEitkHhJ6dZUMxDTqtnZFlJKYIS4c/nvctxTqiyXcoQSbcGRdDKxYgbz0FJY6j0VPdidtcYJfZkBFhNYe7yMqYR2gSrRTtVlZZHFfyYPeyLZXbtIOsdRkbo3AO2206zqgHL3Wzed+0/u+ljlT+WKGOeUrIGlevw+fK4iUMxGqe5oGNl9QIrcWebXhZe8ZcvLQ/6gmNZR/LWE4Fufm7XRZIr7cvQQ2oAhUgv2sGBT9PQATEQAKkQBnI4FbhdW1Zrt8="}})HL",
    R"HL({"channel":"l2","data":{"c":"XZK9TgQxDITfxXVkxX9xsu21VLSnrWgpEFAAp313clKsO29pfRl7xvEN3mCDn9+/7fJ6eYEC37CRj85VmrOYFHiH7Xq9wcd8px21GRT4mgUxig84yoPZWKwzmpxYW0xwiGZZtFRCdsuMloyooiolqD0gC/bcVIKpD2RqSSi8hKyObpwgL0ZzYoVjL8/pI8Uc6KcYbSxhRavZqC/CDVt24jHNsJ626bJUqiiW07kuRoo6oz7/gsc0upv07CS2QtjEU+weSJE4m+yRbB5AtbytQFODo50YLZetYp+2jn0v8Hm/JxqFuPDcrRUvs7B9P/4B"}})HL",
    R"HL({"channel":"l2","data":{"c":"XZGxTgQxDET/xbVlJU4cO9teS0V7SkVLgYACOO2/4xV4lWwZvYxnPH7AC2zw9f2z3Z5vT4DwCVvWbpxKUzbpCK+w3e8PePN/1ahKA4QPfxiTlA47Tqz8s6okva2Mg1HmFVUJZJSqwj5wMtQQ5kp6GaqnYabLUD2HMlmXJYtqGLpM3HDawQIR57qoLFTH5ld2yoSKp5pakRRJ2GupabGTFMLOpG2pU3JsdwhLy3Ma8QB/dxBS9aBjILwfp+qYvb+EGRkFbYz9Fw=="}})HL",
    R"HL({"channel":"l2","data":{"c":"ZVS7ctwwDPwX1hiM8CABXOs2VVqPqrQpMkmKxJ77d0M2eRbkTtJyF4sFqNf2o93av/8vt6fvT98atL/tRhbOmwwTCYL2s92en1/brzynjjp6g/YnXwKNqN3hE1oI4dBeEI1JUkL2yhKfGAuSWeHJkmRMPwVimTRFSomzD+YJCVI+nyEaE3L0EUWQluAI5DxXaJO1Zf+jsLblXjYMv2CrmHSkqiixEuHNUbYSiYTNeqRo7ueCEsumBo7OBfMlKkbp5gIup0d/V+Jy2pFGaUKcp5fINLu0+w7nbVhESjub6dmOZsAfq+KKPYobXR2GolxiM5oViRXpskm27PDA3KrzkGwlw9gve5TGPpxoSkZOuvD6rGeCfNVc/bEa9quXR9zIXCaoPiUJh9SVfuQ5NvQ6W/XVAeVdsCPs0+3KlGYP9MVm6pywWjBWYoS91yE8dom64hi1hdDZg6FQDnbfof0+/gUUQA5kQAOoAymQADEEOBh0UBBgoNwTgZFfaTvQ40ye7O8se1eIfb+/AQ=="}})HL",
    R"HL({"channel":"l2Book","data":{"coin":"xyz:CRCL","time":1798203673948,"levels":[[{"px":"48.438","sz":"20.489","n":1},{"px":"48.421","sz":"41.304","n":1},{"px":"48.42","sz":"4.159","n":1},{"px":"48.414","sz":"123.917","n":2},{"px":"48.412","sz":"8.914","n":1},{"px":"48.41","sz":"0.466","n":1},{"px":"48.409","sz":"123.915","n":1},{"px":"48.403","sz":"11.887","n":1},{"px":"48.394","sz":"247.941","n":1},{"px":"48.393","sz":"14.862","n":1},{"px":"48.389","sz":"104.07","n":1},{"px":"48.388","sz":"30.999","n":1},{"px":"48.386","sz":"4.126","n":1},{"px":"48.363","sz":"17.991","n":1},{"px":"48.36","sz":"1264.572","n":2},{"px":"48.359","sz":"102.373","n":2},{"px":"48.349","sz":"103.681","n":1},{"px":"48.341","sz":"8.134","n":1},{"px":"48.34","sz":"69.321","n":1},{"px":"48.326","sz":"159.334","n":2}],[{"px":"48.453","sz":"4.471","n":1},{"px":"48.457","sz":"4.471","n":1},{"px":"48.46","sz":"4.471","n":1},{"px":"48.461","sz":"4.47","n":1},{"px":"48.462","sz":"46.428","n":1},{"px":"48.463","sz":"46.427","n":1},{"px":"48.464","sz":"55.366","n":3},{"px":"48.465","sz":"54.186","n":2},{"px":"48.466","sz":"678.922","n":14},{"px":"48.467","sz":"45.735","n":2},{"px":"48.468","sz":"8.94","n":2},{"px":"48.469","sz":"53.125","n":2},{"px":"48.47","sz":"172.266","n":5},{"px":"48.471","sz":"35.441","n":4},{"px":"48.474","sz":"228.932","n":2},{"px":"48.475","sz":"1.637","n":1},{"px":"48.479","sz":"30.941","n":1},{"px":"48.48","sz":"191.569","n":2},{"px":"48.485","sz":"1.637","n":1},{"px":"48.487","sz":"123.745","n":1}]]}})HL",
    R"HL({"channel":"l2","data":{"c":"ZVS7UsQwDPwX1xqN9bAsX0tLRcukoqVggILH3L+jTOJcdJTOeqVdrZzf8lIu5ev75/Lw9PBYoHyWC/XhXMW6DHUor+Xy/Pxb3uKeOqp4gfIRB66oPsoVbhjTjimhVM3YhJBaZpHuELHgoJ5oxDvoAeWKdezQxmuJV2WChO6ppozZkLXjUDoTZRxERTdOmB8dq2LNRX3ORSqOkRyK2y5GkdhSSTvahZSRpUxWcBRbz1piiFsOVBmlS6qqN6GC5rlsGN6YjiRppHHaEBsonFmhe8MiPpS4eV3gtBZt+lDUnpja+uH+HpoO/5OMTqSzN7W5EWqo7Bk7VKxYCkhtpt4aiqUU1NrerSlSpHVe6ri6GbceO8gpBbXDW8MueQVtbkTQ0pjVZjxNkDizZkHqjBy9z1JisJsUaagRY8KmPeboJ1lmb7s/QpM8lj61rHt7V9MnaxC2EH3uF29q00LxaruGiWWB8r7+LGgAKZAAMRDBAIcOBg0EGAhqLI7GyVdwvaJADciAOlB8HMty/QM="}})HL"
    };

    // Feeds the `l2` stream into a builder and loads each l2Book into a second builder, so the two
    // can be compared once the diff stream reaches the l2Book's time.
    struct Replay : WebsocketMessageHandler
    {
        L2BookBuilder book;
        L2BookBuilder full;
        std::vector<L2BookBuilder::Result> results;
        int comparisons = 0;
        int mismatches = 0;

        void onL2Snapshot(const L2BookSnapshot& snapshot) override { book.applySnapshot(snapshot); }
        void onL2Book(const L2BookSnapshot& snapshot) override { full.applySnapshot(snapshot); check(); }
        void onL2Diff(const L2BookDiff& diff) override
        {
            results.push_back(book.applyDiff(diff));
            check();
        }

        static bool same(const std::vector<L2BookBuilder::Level>& a, const std::vector<L2BookBuilder::Level>& b)
        {
            if (a.size() != b.size()) return false;
            for (size_t i = 0; i < a.size(); i++)
                if (a[i].price != b[i].price || std::stod(a[i].sz) != std::stod(b[i].sz)) return false;
            return true;
        }

        void check()
        {
            if (!full.valid() || !book.valid() || full.time() != book.time()) return;
            comparisons++;
            if (!same(book.bids(), full.bids()) || !same(book.asks(), full.asks())) mismatches++;
        }
    };

    L2BookSnapshot snapshot(uint64_t time, std::vector<std::pair<std::string_view, std::string_view>> bids,
                            std::vector<std::pair<std::string_view, std::string_view>> asks)
    {
        L2BookSnapshot s{};
        s.coin = "X";
        s.time = time;
        for (auto& [px, sz] : bids) s.bids[s.numBids++] = {Side::Bid, px, sz, 1};
        for (auto& [px, sz] : asks) s.asks[s.numAsks++] = {Side::Ask, px, sz, 1};
        return s;
    }

    L2BookDiff diff(uint64_t time, std::vector<std::pair<std::string_view, std::string_view>> bids,
                    std::vector<uint8_t> bidRemovals,
                    std::vector<std::pair<std::string_view, std::string_view>> asks = {},
                    std::vector<uint8_t> askRemovals = {})
    {
        L2BookDiff d{};
        d.coin = "X";
        d.time = time;
        for (auto& [px, sz] : bids) d.bidLevels[d.numBidLevels++] = {px, sz};
        for (auto& [px, sz] : asks) d.askLevels[d.numAskLevels++] = {px, sz};
        for (auto i : bidRemovals) d.bidRemovals[d.numBidRemovals++] = i;
        for (auto i : askRemovals) d.askRemovals[d.numAskRemovals++] = i;
        return d;
    }

    std::vector<std::string> prices(const std::vector<L2BookBuilder::Level>& side)
    {
        std::vector<std::string> out;
        for (const auto& l : side) out.push_back(l.px);
        return out;
    }
}

TEST(L2BookBuilder, RealCaptureRebuildsTheFullBook)
{
    WebsocketMessageParser parser;
    Replay replay;
    for (const auto& line : kCapture) parser.crack(line, replay);

    ASSERT_EQ(replay.results.size(), 8u);
    for (auto r : replay.results) EXPECT_EQ(r, L2BookBuilder::Result::Applied);
    EXPECT_EQ(replay.book.bids().size(), 20u);
    EXPECT_EQ(replay.book.asks().size(), 20u);
    EXPECT_EQ(replay.comparisons, 1);
    EXPECT_EQ(replay.mismatches, 0);
    EXPECT_TRUE(replay.book.bids()[0].price < replay.book.asks()[0].price);
}

TEST(L2BookBuilder, RemovesByOldIndexThenUpsertsInPriceOrder)
{
    L2BookBuilder book;
    book.applySnapshot(snapshot(100, {{"10.3", "1"}, {"10.2", "2"}, {"10.1", "3"}}, {{"10.5", "4"}, {"10.6", "5"}}));

    // drop 10.3 (index 0), resize 10.1, add 10.25 and 10.0; ask: drop 10.6, add 10.4 at the top
    auto r = book.applyDiff(diff(101, {{"10.1", "7"}, {"10.25", "8"}, {"10.0", "9"}}, {0}, {{"10.4", "6"}}, {1}));
    EXPECT_EQ(r, L2BookBuilder::Result::Applied);
    EXPECT_EQ(prices(book.bids()), (std::vector<std::string>{"10.25", "10.2", "10.1", "10.0"}));
    EXPECT_EQ(book.bids()[2].sz, "7");
    EXPECT_EQ(prices(book.asks()), (std::vector<std::string>{"10.4", "10.5"}));
    EXPECT_EQ(book.time(), 101u);
}

TEST(L2BookBuilder, DiffAtOrBeforeSnapshotTimeIsAlreadyInIt)
{
    L2BookBuilder book;
    book.applySnapshot(snapshot(100, {{"10.2", "1"}, {"10.1", "2"}}, {}));
    EXPECT_EQ(book.applyDiff(diff(100, {}, {0})), L2BookBuilder::Result::AlreadyInSnapshot);
    EXPECT_EQ(book.bids().size(), 2u);
}

TEST(L2BookBuilder, RemovalOutsideTheBookInvalidatesIt)
{
    L2BookBuilder book;
    EXPECT_EQ(book.applyDiff(diff(99, {}, {})), L2BookBuilder::Result::NoSnapshot);
    book.applySnapshot(snapshot(100, {{"10.2", "1"}}, {}));
    EXPECT_EQ(book.applyDiff(diff(101, {}, {1})), L2BookBuilder::Result::Inconsistent);
    EXPECT_FALSE(book.valid());
    EXPECT_EQ(book.applyDiff(diff(102, {}, {})), L2BookBuilder::Result::NoSnapshot);
    book.applySnapshot(snapshot(103, {{"10.2", "1"}}, {}));
    EXPECT_TRUE(book.valid());
}

TEST(L2BookBuilder, MatchesComparesLevelsByValue)
{
    L2BookBuilder book;
    book.applySnapshot(snapshot(100, {{"10.2", "1.50"}}, {{"10.3", "2"}}));
    EXPECT_TRUE(book.matches(snapshot(100, {{"10.20", "1.5"}}, {{"10.3", "2"}})));
    EXPECT_FALSE(book.matches(snapshot(100, {{"10.2", "1.5"}}, {{"10.3", "2.1"}})));
    EXPECT_FALSE(book.matches(snapshot(100, {{"10.2", "1.5"}}, {})));
}
