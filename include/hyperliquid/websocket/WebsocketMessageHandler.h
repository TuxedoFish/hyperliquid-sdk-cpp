#pragma once

#include "../types/ResponseTypes.h"

namespace hyperliquid {

// Typed callback interface for WebsocketMessageParser::crack(): one onX per subscription channel
// payload shape. WebsocketApi delivers every raw subscription message to WebsocketApiListener::
// onMessage as a string - implement this interface and pass it (and that raw message) to crack()
// yourself from onMessage to get parsed, typed callbacks instead of raw JSON.
class WebsocketMessageHandler {
public:
    virtual ~WebsocketMessageHandler() = default;

    virtual void onSubscriptionResponse(const SubscriptionResponse&) {}
    virtual void onL2Book(const L2BookSnapshot&) {}
    // `l2` diff stream: the snapshot sent on subscribe, then diffs (see L2BookDiff, L2BookBuilder).
    virtual void onL2Snapshot(const L2BookSnapshot&) {}
    virtual void onL2Diff(const L2BookDiff&) {}
    virtual void onBbo(const BboUpdate&) {}
    virtual void onTrade(const Trade&) {}
    virtual void onCandle(const Candle&) {}
    virtual void onAllMidsEntry(const AllMidsEntry&) {}
    virtual void onPerpAssetCtx(const PerpAssetCtx&) {}
    virtual void onSpotAssetCtx(const SpotAssetCtx&) {}
    virtual void onOrderUpdate(const OrderUpdate&) {}
    virtual void onUserFill(const Fill&) {}
    virtual void onUserFunding(const UserFunding&) {}
    virtual void onLiquidation(const Liquidation&) {}
    virtual void onNonUserCancel(const NonUserCancel&) {}

    virtual void onUserFundingUpdate(const UserFunding&) {}
    virtual void onLedgerUpdate(const LedgerUpdate&) {}
    virtual void onWebData3(const WebData3Update&) {}
    virtual void onClearinghouseState(const ClearinghouseStateUpdate&) {}
    virtual void onOpenOrdersSnapshot(const OpenOrdersUpdate&) {}

    virtual void onTwapStates(const TwapStatesUpdate&) {}
    virtual void onNotification(const Notification&) {}
    virtual void onUserTwapSliceFill(const TwapSliceFill&) {}
    virtual void onUserTwapHistory(const TwapHistoryEntry&) {}
    virtual void onActiveAssetData(const ActiveAssetData&) {}
    virtual void onSpotState(const SpotStateUpdate&) {}
    virtual void onAllDexsClearinghouseState(const AllDexsClearinghouseStateUpdate&) {}
    virtual void onAllDexsAssetCtxs(const AllDexsAssetCtxsUpdate&) {}
    virtual void onFastAssetCtx(const FastAssetCtx&) {}
    virtual void onOutcomeMetaUpdate(const OutcomeMetaUpdate&) {}
};

}
