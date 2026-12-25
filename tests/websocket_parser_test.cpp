#include <gtest/gtest.h>

#include "hyperliquid/websocket/WebsocketMessageParser.h"
#include "hyperliquid/websocket/WebsocketMessageHandler.h"

using namespace hyperliquid;

namespace
{
    struct CapturingHandler : WebsocketMessageHandler
    {
        std::vector<UserFunding> userFundingUpdates;
        std::vector<LedgerUpdate> ledgerUpdates;
        std::optional<WebData3Update> webData3;
        std::optional<ClearinghouseStateUpdate> clearinghouseState;
        std::optional<OpenOrdersUpdate> openOrders;
        std::optional<TwapStatesUpdate> twapStates;
        std::optional<L2BookSnapshot> l2Book;
        std::optional<L2BookSnapshot> l2Snapshot;
        std::vector<L2BookDiff> l2Diffs;
        std::vector<std::vector<std::string>> l2DiffLevels;  // copies: the diff's views die with the callback
        std::optional<OutcomeMetaUpdate> outcomeMetaUpdate;

        void onUserFundingUpdate(const UserFunding& funding) override
        {
            userFundingUpdates.push_back(funding);
        }

        void onLedgerUpdate(const LedgerUpdate& update) override
        {
            ledgerUpdates.push_back(update);
        }

        void onWebData3(const WebData3Update& update) override
        {
            webData3 = update;
        }

        void onL2Snapshot(const L2BookSnapshot& snapshot) override
        {
            l2Snapshot = snapshot;
        }

        void onL2Diff(const L2BookDiff& diff) override
        {
            l2Diffs.push_back(diff);
            std::vector<std::string> levels;
            for (uint8_t i = 0; i < diff.numBidLevels; i++) levels.push_back("B" + std::string(diff.bidLevels[i].px) + "@" + std::string(diff.bidLevels[i].sz));
            for (uint8_t i = 0; i < diff.numAskLevels; i++) levels.push_back("A" + std::string(diff.askLevels[i].px) + "@" + std::string(diff.askLevels[i].sz));
            l2DiffLevels.push_back(levels);
        }

        void onClearinghouseState(const ClearinghouseStateUpdate& update) override
        {
            clearinghouseState = update;
        }

        void onOpenOrdersSnapshot(const OpenOrdersUpdate& update) override
        {
            openOrders = update;
        }

        void onTwapStates(const TwapStatesUpdate& update) override
        {
            twapStates = update;
        }

        void onL2Book(const L2BookSnapshot& snapshot) override
        {
            l2Book = snapshot;
        }

        void onOutcomeMetaUpdate(const OutcomeMetaUpdate& update) override
        {
            outcomeMetaUpdate = update;
        }
    };
}

TEST(WebsocketParser, UserFundings)
{
    static const std::string kMsg = R"({
        "channel": "userFundings",
        "data": {
            "isSnapshot": true,
            "user": "0x0000000000000000000000000000000000000a",
            "fundings": [
                {"time": 1700000000000, "coin": "ETH", "usdc": "-1.23", "szi": "0.5", "fundingRate": "0.0000125"},
                {"time": 1700000003600, "coin": "BTC", "usdc": "2.5", "szi": "-0.1", "fundingRate": "0.00002"}
            ]
        }
    })";

    WebsocketMessageParser parser;
    CapturingHandler handler;
    parser.crack(kMsg, handler);

    ASSERT_EQ(handler.userFundingUpdates.size(), 2u);

    const auto& first = handler.userFundingUpdates[0];
    EXPECT_TRUE(first.isSnapshot);
    EXPECT_EQ(first.time, 1700000000000u);
    EXPECT_EQ(first.coin, "ETH");
    EXPECT_DOUBLE_EQ(first.usdc, -1.23);
    EXPECT_DOUBLE_EQ(first.szi, 0.5);
    EXPECT_DOUBLE_EQ(first.fundingRate, 0.0000125);

    const auto& second = handler.userFundingUpdates[1];
    EXPECT_TRUE(second.isSnapshot);
    EXPECT_EQ(second.coin, "BTC");
    EXPECT_DOUBLE_EQ(second.usdc, 2.5);
}

TEST(WebsocketParser, UserNonFundingLedgerUpdatesDeposit)
{
    static const std::string kMsg = R"({
        "channel": "userNonFundingLedgerUpdates",
        "data": {
            "isSnapshot": false,
            "user": "0x0000000000000000000000000000000000000a",
            "nonFundingLedgerUpdates": [
                {
                    "time": 1700000000000,
                    "hash": "0xabc123",
                    "delta": {"type": "deposit", "usdc": "100.5"}
                }
            ]
        }
    })";

    WebsocketMessageParser parser;
    CapturingHandler handler;
    parser.crack(kMsg, handler);

    ASSERT_EQ(handler.ledgerUpdates.size(), 1u);
    const auto& update = handler.ledgerUpdates[0];
    EXPECT_FALSE(update.isSnapshot);
    EXPECT_EQ(update.time, 1700000000000u);
    EXPECT_EQ(update.hash, "0xabc123");
    EXPECT_EQ(update.type, LedgerUpdateType::Deposit);
    EXPECT_DOUBLE_EQ(update.usdc, 100.5);
}

TEST(WebsocketParser, UserNonFundingLedgerUpdatesWithdraw)
{
    static const std::string kMsg = R"({
        "channel": "userNonFundingLedgerUpdates",
        "data": {
            "user": "0x0000000000000000000000000000000000000a",
            "nonFundingLedgerUpdates": [
                {
                    "time": 1700000001000,
                    "hash": "0xdef456",
                    "delta": {"type": "withdraw", "usdc": "50", "nonce": 42, "fee": "1.0"}
                }
            ]
        }
    })";

    WebsocketMessageParser parser;
    CapturingHandler handler;
    parser.crack(kMsg, handler);

    ASSERT_EQ(handler.ledgerUpdates.size(), 1u);
    const auto& update = handler.ledgerUpdates[0];
    EXPECT_EQ(update.type, LedgerUpdateType::Withdraw);
    EXPECT_DOUBLE_EQ(update.usdc, 50.0);
    EXPECT_EQ(update.nonce, 42u);
    EXPECT_DOUBLE_EQ(update.fee, 1.0);
}

TEST(WebsocketParser, UserNonFundingLedgerUpdatesLiquidation)
{
    static const std::string kMsg = R"({
        "channel": "userNonFundingLedgerUpdates",
        "data": {
            "user": "0x0000000000000000000000000000000000000a",
            "nonFundingLedgerUpdates": [
                {
                    "time": 1700000002000,
                    "hash": "0xliq789",
                    "delta": {
                        "type": "liquidation",
                        "accountValue": 123.45,
                        "leverageType": "Cross",
                        "liquidatedPositions": [
                            {"coin": "ETH", "szi": "-1.5"},
                            {"coin": "BTC", "szi": "0.02"}
                        ]
                    }
                }
            ]
        }
    })";

    WebsocketMessageParser parser;
    CapturingHandler handler;
    parser.crack(kMsg, handler);

    ASSERT_EQ(handler.ledgerUpdates.size(), 1u);
    const auto& update = handler.ledgerUpdates[0];
    EXPECT_EQ(update.type, LedgerUpdateType::Liquidation);
    EXPECT_DOUBLE_EQ(update.accountValue, 123.45);
    EXPECT_EQ(update.leverageType, LeverageType::Cross);
    ASSERT_EQ(update.liquidatedPositions.size(), 2u);
    EXPECT_EQ(update.liquidatedPositions[0].coin, "ETH");
    EXPECT_DOUBLE_EQ(update.liquidatedPositions[0].szi, -1.5);
    EXPECT_EQ(update.liquidatedPositions[1].coin, "BTC");
}

TEST(WebsocketParser, UserNonFundingLedgerUpdatesSpotTransfer)
{
    static const std::string kMsg = R"({
        "channel": "userNonFundingLedgerUpdates",
        "data": {
            "user": "0x0000000000000000000000000000000000000a",
            "nonFundingLedgerUpdates": [
                {
                    "time": 1700000003000,
                    "hash": "0xspot001",
                    "delta": {
                        "type": "spotTransfer",
                        "token": "PURR",
                        "amount": "10.0",
                        "usdcValue": "5.25",
                        "user": "0xaaaa",
                        "destination": "0xbbbb",
                        "fee": "0.01"
                    }
                }
            ]
        }
    })";

    WebsocketMessageParser parser;
    CapturingHandler handler;
    parser.crack(kMsg, handler);

    ASSERT_EQ(handler.ledgerUpdates.size(), 1u);
    const auto& update = handler.ledgerUpdates[0];
    EXPECT_EQ(update.type, LedgerUpdateType::SpotTransfer);
    EXPECT_EQ(update.token, "PURR");
    EXPECT_DOUBLE_EQ(update.amount, 10.0);
    EXPECT_DOUBLE_EQ(update.usdcValue, 5.25);
    EXPECT_EQ(update.user, "0xaaaa");
    EXPECT_EQ(update.destination, "0xbbbb");
    EXPECT_DOUBLE_EQ(update.fee, 0.01);
}

TEST(WebsocketParser, UserNonFundingLedgerUpdatesSend)
{
    static const std::string kMsg = R"({
        "channel": "userNonFundingLedgerUpdates",
        "data": {
            "user": "0x0000000000000000000000000000000000000a",
            "nonFundingLedgerUpdates": [
                {
                    "time": 1700000004000,
                    "hash": "0xsend001",
                    "delta": {
                        "type": "send",
                        "user": "0xaaaa",
                        "destination": "0xbbbb",
                        "sourceDex": "spot",
                        "destinationDex": "spot",
                        "token": "USDC",
                        "amount": "88.0",
                        "usdcValue": "88.0",
                        "fee": "1.0",
                        "nativeTokenFee": "0.0",
                        "nonce": 1778486945010,
                        "feeToken": "USDC"
                    }
                }
            ]
        }
    })";

    WebsocketMessageParser parser;
    CapturingHandler handler;
    parser.crack(kMsg, handler);

    ASSERT_EQ(handler.ledgerUpdates.size(), 1u);
    const auto& update = handler.ledgerUpdates[0];
    EXPECT_EQ(update.type, LedgerUpdateType::Send);
    EXPECT_EQ(update.user, "0xaaaa");
    EXPECT_EQ(update.destination, "0xbbbb");
    EXPECT_EQ(update.sourceDex, "spot");
    EXPECT_EQ(update.destinationDex, "spot");
    EXPECT_EQ(update.token, "USDC");
    EXPECT_DOUBLE_EQ(update.amount, 88.0);
    EXPECT_DOUBLE_EQ(update.usdcValue, 88.0);
    EXPECT_DOUBLE_EQ(update.fee, 1.0);
    EXPECT_DOUBLE_EQ(update.nativeTokenFee, 0.0);
    EXPECT_EQ(update.nonce, 1778486945010u);
    EXPECT_EQ(update.feeToken, "USDC");
}

TEST(WebsocketParser, WebData3)
{
    static const std::string kMsg = R"({
        "channel": "webData3",
        "data": {
            "userState": {
                "agentAddress": "0xagent",
                "agentValidUntil": 1700099999000,
                "serverTime": 1700000000000,
                "cumLedger": "1000.5",
                "isVault": false,
                "user": "0x0000000000000000000000000000000000000a",
                "optOutOfSpotDusting": true,
                "dexAbstractionEnabled": false
            },
            "perpDexStates": [
                {
                    "totalVaultEquity": "5000.0",
                    "perpsAtOpenInterestCap": ["BTC", "ETH"],
                    "leadingVaults": [
                        {"address": "0xvault1", "name": "Alpha Vault"}
                    ]
                }
            ]
        }
    })";

    WebsocketMessageParser parser;
    CapturingHandler handler;
    parser.crack(kMsg, handler);

    ASSERT_TRUE(handler.webData3.has_value());
    const auto& update = *handler.webData3;
    ASSERT_TRUE(update.userState.agentAddress.has_value());
    EXPECT_EQ(*update.userState.agentAddress, "0xagent");
    ASSERT_TRUE(update.userState.agentValidUntil.has_value());
    EXPECT_EQ(*update.userState.agentValidUntil, 1700099999000u);
    EXPECT_EQ(update.userState.serverTime, 1700000000000u);
    EXPECT_DOUBLE_EQ(update.userState.cumLedger, 1000.5);
    EXPECT_FALSE(update.userState.isVault);
    EXPECT_TRUE(update.userState.optOutOfSpotDusting);
    EXPECT_FALSE(update.userState.dexAbstractionEnabled);

    ASSERT_EQ(update.perpDexStates.size(), 1u);
    EXPECT_DOUBLE_EQ(update.perpDexStates[0].totalVaultEquity, 5000.0);
    ASSERT_EQ(update.perpDexStates[0].perpsAtOpenInterestCap.size(), 2u);
    EXPECT_EQ(update.perpDexStates[0].perpsAtOpenInterestCap[0], "BTC");
    ASSERT_EQ(update.perpDexStates[0].leadingVaults.size(), 1u);
    EXPECT_EQ(update.perpDexStates[0].leadingVaults[0].address, "0xvault1");
    EXPECT_EQ(update.perpDexStates[0].leadingVaults[0].name, "Alpha Vault");

    // Escape hatch: full raw JSON of the data object retained too.
    EXPECT_NE(update.raw.find("agentAddress"), std::string::npos);
}

TEST(WebsocketParser, ClearinghouseState)
{
    static const std::string kMsg = R"({
        "channel": "clearinghouseState",
        "data": {
            "dex": "",
            "user": "0x0000000000000000000000000000000000000a",
            "clearinghouseState": {
                "assetPositions": [
                    {
                        "type": "oneWay",
                        "position": {
                            "coin": "ETH",
                            "szi": "1.5",
                            "entryPx": "2000.0",
                            "positionValue": "3000.0",
                            "unrealizedPnl": "50.0",
                            "returnOnEquity": "0.05",
                            "liquidationPx": "1500.0",
                            "marginUsed": "300.0",
                            "maxLeverage": 20,
                            "leverage": {"type": "cross", "value": 10}
                        }
                    }
                ],
                "marginSummary": {
                    "accountValue": "10000.0",
                    "totalNtlPos": "3000.0",
                    "totalRawUsd": "7000.0",
                    "totalMarginUsed": "300.0"
                },
                "crossMarginSummary": {
                    "accountValue": "10000.0",
                    "totalNtlPos": "3000.0",
                    "totalRawUsd": "7000.0",
                    "totalMarginUsed": "300.0"
                },
                "crossMaintenanceMarginUsed": "150.0",
                "withdrawable": "9700.0"
            }
        }
    })";

    WebsocketMessageParser parser;
    CapturingHandler handler;
    parser.crack(kMsg, handler);

    ASSERT_TRUE(handler.clearinghouseState.has_value());
    const auto& update = *handler.clearinghouseState;
    EXPECT_EQ(update.dex, "");
    EXPECT_EQ(update.user, "0x0000000000000000000000000000000000000a");

    ASSERT_EQ(update.state.assetPositions.size(), 1u);
    const auto& pos = update.state.assetPositions[0];
    EXPECT_EQ(pos.coin, "ETH");
    EXPECT_DOUBLE_EQ(pos.szi, 1.5);
    EXPECT_DOUBLE_EQ(pos.entryPx, 2000.0);
    EXPECT_DOUBLE_EQ(pos.positionValue, 3000.0);
    EXPECT_DOUBLE_EQ(pos.unrealizedPnl, 50.0);
    EXPECT_TRUE(pos.hasLiquidationPx);
    EXPECT_DOUBLE_EQ(pos.liquidationPx, 1500.0);
    EXPECT_DOUBLE_EQ(pos.marginUsed, 300.0);
    EXPECT_EQ(pos.maxLeverage, 20);
    EXPECT_EQ(pos.leverageType, LeverageType::Cross);

    EXPECT_DOUBLE_EQ(update.state.marginSummary.accountValue, 10000.0);
    EXPECT_DOUBLE_EQ(update.state.crossMarginSummary.totalMarginUsed, 300.0);
    EXPECT_DOUBLE_EQ(update.state.crossMaintenanceMarginUsed, 150.0);
    EXPECT_DOUBLE_EQ(update.state.withdrawable, 9700.0);
}

TEST(WebsocketParser, OpenOrders)
{
    static const std::string kMsg = R"({
        "channel": "openOrders",
        "data": {
            "dex": "",
            "user": "0x0000000000000000000000000000000000000a",
            "orders": [
                {
                    "coin": "BTC",
                    "side": "B",
                    "limitPx": "29792.0",
                    "sz": "0.001",
                    "oid": 91490942,
                    "timestamp": 1681247412012,
                    "origSz": "0.001"
                },
                {
                    "coin": "ETH",
                    "side": "A",
                    "limitPx": "2000.0",
                    "sz": "0.5",
                    "oid": 91490943,
                    "timestamp": 1681247412100,
                    "origSz": "1.0",
                    "cloid": "0xdeadbeef"
                }
            ]
        }
    })";

    WebsocketMessageParser parser;
    CapturingHandler handler;
    parser.crack(kMsg, handler);

    ASSERT_TRUE(handler.openOrders.has_value());
    const auto& update = *handler.openOrders;
    EXPECT_EQ(update.user, "0x0000000000000000000000000000000000000a");
    ASSERT_EQ(update.orders.size(), 2u);

    EXPECT_EQ(update.orders[0].coin, "BTC");
    EXPECT_EQ(update.orders[0].side, 'B');
    EXPECT_DOUBLE_EQ(update.orders[0].limitPx, 29792.0);
    EXPECT_EQ(update.orders[0].oid, 91490942u);
    EXPECT_TRUE(update.orders[0].cloid.empty());

    EXPECT_EQ(update.orders[1].coin, "ETH");
    EXPECT_EQ(update.orders[1].side, 'A');
    EXPECT_EQ(update.orders[1].cloid, "0xdeadbeef");
}

TEST(WebsocketParser, TwapStates)
{
    static const std::string kMsg = R"({
        "channel": "twapStates",
        "data": {
            "dex": "",
            "user": "0x0000000000000000000000000000000000000a",
            "states": [[42, {
                "coin": "ETH",
                "user": "0x0000000000000000000000000000000000000a",
                "side": "B",
                "sz": "1.25",
                "executedSz": "0.5",
                "executedNtl": "1250.75",
                "minutes": 30,
                "reduceOnly": false,
                "randomize": true,
                "timestamp": 1700000000000
            }]]
        }
    })";

    WebsocketMessageParser parser;
    CapturingHandler handler;
    parser.crack(kMsg, handler);

    ASSERT_TRUE(handler.twapStates.has_value());
    EXPECT_EQ(handler.twapStates->dex, "");
    EXPECT_EQ(handler.twapStates->user, "0x0000000000000000000000000000000000000a");
    ASSERT_EQ(handler.twapStates->states.size(), 1u);

    const auto& state = handler.twapStates->states[0];
    EXPECT_EQ(state.id, 42u);
    EXPECT_EQ(state.coin, "ETH");
    EXPECT_EQ(state.user, "0x0000000000000000000000000000000000000a");
    EXPECT_EQ(state.side, 'B');
    EXPECT_DOUBLE_EQ(state.sz, 1.25);
    EXPECT_DOUBLE_EQ(state.executedSz, 0.5);
    EXPECT_DOUBLE_EQ(state.executedNtl, 1250.75);
    EXPECT_EQ(state.minutes, 30);
    EXPECT_FALSE(state.reduceOnly);
    EXPECT_TRUE(state.randomize);
    EXPECT_EQ(state.timestamp, 1700000000000u);
}

TEST(WebsocketParser, L2BookCompact)
{
    static const std::string kMsg =
        R"({"channel":"l2Book","data":{"coin":"BTC","time":1700000000000,"levels":[[)"
        R"({"px":"29800.0","sz":"1.5","n":2},{"px":"29799.0","sz":"0.5","n":1}],[)"
        R"({"px":"29801.0","sz":"2.0","n":3}]]}})";

    WebsocketMessageParser parser;
    CapturingHandler handler;
    parser.crack(kMsg, handler);

    ASSERT_TRUE(handler.l2Book.has_value());
    const auto& snapshot = *handler.l2Book;
    EXPECT_EQ(snapshot.coin, "BTC");
    EXPECT_EQ(snapshot.time, 1700000000000u);
    ASSERT_EQ(snapshot.numBids, 2);
    EXPECT_EQ(snapshot.bids[0].px, "29800.0");
    EXPECT_EQ(snapshot.bids[0].sz, "1.5");
    EXPECT_EQ(snapshot.bids[0].n, 2);
    ASSERT_EQ(snapshot.numAsks, 1);
    EXPECT_EQ(snapshot.asks[0].px, "29801.0");
}

TEST(WebsocketParser, L2BookWithWhitespace)
{
    // The dangling-reference bug (fixed: the inner per-side array must be bound to a named
    // variable before the range-for, same as the outer per-book array already was).
    static const std::string kMsg = R"({
        "channel": "l2Book",
        "data": {
            "coin": "BTC",
            "time": 1700000000000,
            "levels": [
                [{"px": "29800.0", "sz": "1.5", "n": 2}, {"px": "29799.0", "sz": "0.5", "n": 1}],
                [{"px": "29801.0", "sz": "2.0", "n": 3}]
            ]
        }
    })";

    WebsocketMessageParser parser;
    CapturingHandler handler;
    parser.crack(kMsg, handler);

    ASSERT_TRUE(handler.l2Book.has_value());
    const auto& snapshot = *handler.l2Book;
    EXPECT_EQ(snapshot.coin, "BTC");
    ASSERT_EQ(snapshot.numBids, 2);
    EXPECT_EQ(snapshot.bids[0].px, "29800.0");
    EXPECT_EQ(snapshot.bids[1].px, "29799.0");
    ASSERT_EQ(snapshot.numAsks, 1);
    EXPECT_EQ(snapshot.asks[0].px, "29801.0");
    EXPECT_EQ(snapshot.asks[0].sz, "2.0");
    EXPECT_EQ(snapshot.asks[0].n, 3);
}

TEST(WebsocketParser, OutcomeMetaUpdatesOutcomeCreated)
{
    // "data" is an array of update entries, not a bare object - confirmed against a live
    // testnet feed (a real captured message was `{"channel":"outcomeMetaUpdates",
    // "data":[{"outcomeSettled":17424}]}`).
    static const std::string kMsg = R"({
        "channel": "outcomeMetaUpdates",
        "data": [{
            "outcomeCreated": {
                "outcome": 7,
                "name": "Will it rain tomorrow?",
                "description": "raw description",
                "sideSpecs": [
                    {"name": "Yes", "token": 100},
                    {"name": "No", "token": 101}
                ],
                "quoteToken": "USDC",
                "deployer": "0x000000000000000000000000000000000000aa"
            }
        }]
    })";

    WebsocketMessageParser parser;
    CapturingHandler handler;
    parser.crack(kMsg, handler);

    ASSERT_TRUE(handler.outcomeMetaUpdate.has_value());
    const auto& update = *handler.outcomeMetaUpdate;
    EXPECT_EQ(update.type, OutcomeMetaUpdateType::OutcomeCreated);
    EXPECT_EQ(update.outcome.outcome, 7);
    EXPECT_EQ(update.outcome.name, "Will it rain tomorrow?");
    ASSERT_EQ(update.outcome.sideSpecs.size(), 2u);
    EXPECT_EQ(update.outcome.sideSpecs[0].name, "Yes");
    ASSERT_TRUE(update.outcome.deployer.has_value());
    EXPECT_EQ(*update.outcome.deployer, "0x000000000000000000000000000000000000aa");
}

TEST(WebsocketParser, OutcomeMetaUpdatesOutcomeSettled)
{
    // Real payload captured live from the testnet outcomeMetaUpdates feed.
    static const std::string kMsg = R"({
        "channel": "outcomeMetaUpdates",
        "data": [{"outcomeSettled": 17424}]
    })";

    WebsocketMessageParser parser;
    CapturingHandler handler;
    parser.crack(kMsg, handler);

    ASSERT_TRUE(handler.outcomeMetaUpdate.has_value());
    const auto& update = *handler.outcomeMetaUpdate;
    EXPECT_EQ(update.type, OutcomeMetaUpdateType::OutcomeSettled);
    EXPECT_EQ(update.settledOutcome, 17424);
}

TEST(WebsocketParser, OutcomeMetaUpdatesQuestionUpdated)
{
    static const std::string kMsg = R"({
        "channel": "outcomeMetaUpdates",
        "data": [{
            "questionUpdated": {
                "question": 3,
                "name": "Election outcome",
                "description": "who wins",
                "fallbackOutcome": 1,
                "namedOutcomes": [1, 2, 3],
                "settledNamedOutcomes": [1]
            }
        }]
    })";

    WebsocketMessageParser parser;
    CapturingHandler handler;
    parser.crack(kMsg, handler);

    ASSERT_TRUE(handler.outcomeMetaUpdate.has_value());
    const auto& update = *handler.outcomeMetaUpdate;
    EXPECT_EQ(update.type, OutcomeMetaUpdateType::QuestionUpdated);
    EXPECT_EQ(update.question.question, 3);
    EXPECT_EQ(update.question.name, "Election outcome");
    EXPECT_EQ(update.question.fallbackOutcome, 1);
    ASSERT_EQ(update.question.namedOutcomes.size(), 3u);
    ASSERT_EQ(update.question.settledNamedOutcomes.size(), 1u);
    EXPECT_EQ(update.question.settledNamedOutcomes[0], 1);
}

TEST(WebsocketParser, OutcomeMetaUpdatesQuestionSettled)
{
    static const std::string kMsg = R"({
        "channel": "outcomeMetaUpdates",
        "data": [{"questionSettled": 3}]
    })";

    WebsocketMessageParser parser;
    CapturingHandler handler;
    parser.crack(kMsg, handler);

    ASSERT_TRUE(handler.outcomeMetaUpdate.has_value());
    const auto& update = *handler.outcomeMetaUpdate;
    EXPECT_EQ(update.type, OutcomeMetaUpdateType::QuestionSettled);
    EXPECT_EQ(update.settledQuestion, 3);
}

TEST(WebsocketParser, OutcomeMetaUpdatesMultipleEntriesInOneMessage)
{
    // The array can carry more than one update per message - each entry should be dispatched
    // to the listener independently.
    static const std::string kMsg = R"({
        "channel": "outcomeMetaUpdates",
        "data": [{"outcomeSettled": 17424}, {"questionSettled": 823}]
    })";

    WebsocketMessageParser parser;
    std::vector<OutcomeMetaUpdate> received;
    struct CollectingHandler : WebsocketMessageHandler
    {
        std::vector<OutcomeMetaUpdate>& out;
        explicit CollectingHandler(std::vector<OutcomeMetaUpdate>& out) : out(out) {}
        void onOutcomeMetaUpdate(const OutcomeMetaUpdate& update) override { out.push_back(update); }
    } handler(received);
    parser.crack(kMsg, handler);

    ASSERT_EQ(received.size(), 2u);
    EXPECT_EQ(received[0].type, OutcomeMetaUpdateType::OutcomeSettled);
    EXPECT_EQ(received[0].settledOutcome, 17424);
    EXPECT_EQ(received[1].type, OutcomeMetaUpdateType::QuestionSettled);
    EXPECT_EQ(received[1].settledQuestion, 823);
}

// --- l2 diff stream ---

TEST(WebsocketParser, L2SubscriptionTypeRoundTrips)
{
    EXPECT_EQ(toString(SubscriptionType::L2), "l2");
    EXPECT_EQ(stringToSubscriptionType("l2"), SubscriptionType::L2);
}

TEST(WebsocketParser, L2SnapshotGoesToOnL2SnapshotNotOnL2Book)
{
    const std::string message = R"({"channel":"l2","data":{"s":{"coin":"xyz:CRCL","time":1798202601127,"levels":[[{"px":"48.685","sz":"41.08","n":1},{"px":"48.684","sz":"123.243","n":2}],[{"px":"48.69","sz":"25.997","n":2}]]}}})";
    WebsocketMessageParser parser;
    CapturingHandler handler;
    parser.crack(message, handler);

    ASSERT_TRUE(handler.l2Snapshot.has_value());
    EXPECT_FALSE(handler.l2Book.has_value());
    EXPECT_EQ(handler.l2Snapshot->coin, "xyz:CRCL");
    EXPECT_EQ(handler.l2Snapshot->time, 1798202601127u);
    EXPECT_EQ(handler.l2Snapshot->numBids, 2);
    EXPECT_EQ(handler.l2Snapshot->numAsks, 1);
}

// Real mainnet diff, uncompressed ("u") form.
TEST(WebsocketParser, L2DiffUncompressed)
{
    const std::string message = R"({"channel":"l2","data":{"u":{"c":"xyz:CRCL","t":1798202919680,"l":[[{"p":"48.597","s":"41.155"}],[{"p":"48.638","s":"246.7"}]],"r":[[],[1]]}}})";
    WebsocketMessageParser parser;
    CapturingHandler handler;
    parser.crack(message, handler);

    ASSERT_EQ(handler.l2Diffs.size(), 1u);
    const auto& d = handler.l2Diffs[0];
    EXPECT_EQ(d.coin, "xyz:CRCL");
    EXPECT_EQ(d.time, 1798202919680u);
    EXPECT_EQ(d.numBidRemovals, 0);
    ASSERT_EQ(d.numAskRemovals, 1);
    EXPECT_EQ(d.askRemovals[0], 1);
    EXPECT_FALSE(d.truncated);
    EXPECT_EQ(handler.l2DiffLevels[0], (std::vector<std::string>{"B48.597@41.155", "A48.638@246.7"}));
}

// Real mainnet diff, compressed ("c" = base64 of raw DEFLATE) form - the same shape once inflated.
TEST(WebsocketParser, L2DiffCompressed)
{
    WebsocketMessageParser parser;
    CapturingHandler handler;
    parser.crack(R"HL({"channel":"l2","data":{"c":"VY69DoJAEITfZerNZndvj/tpaa1syVW2FkYtVMK7CwkEKCff5JsZcUPF5/ur/bW/gPBG1VSySeiSqEfCHXUYRjzmnmf2YiC8lqBs7phoZ7mszFg6OyNdkbNawNRod0bZoIbMUU7SKNtgEE5dPlqj5tWqVtgtzd5GeC6PjZRkXtFAWlqb/g=="}})HL", handler);

    ASSERT_EQ(handler.l2Diffs.size(), 1u);
    const auto& d = handler.l2Diffs[0];
    EXPECT_EQ(d.coin, "xyz:CRCL");
    EXPECT_EQ(d.time, 1798203670145u);
    EXPECT_EQ(d.numBidLevels, 3);
    EXPECT_EQ(d.numAskLevels, 3);
    ASSERT_EQ(d.numBidRemovals, 3);
    EXPECT_EQ(d.bidRemovals[0], 2);
    EXPECT_EQ(d.numAskRemovals, 2);
    EXPECT_FALSE(d.truncated);
}
