#pragma once

#include <map>
#include <memory>
#include <string>

#include "WebsocketApiListener.h"
#include "../types/RequestTypes.h"
#include "hyperliquid/config/Config.h"

namespace hyperliquid
{
    // Websocket client: subscribe()/unsubscribe() manage channel subscriptions (typed updates
    // arrive raw via WebsocketApiListener::onMessage - see WebsocketMessageParser::crack() to get
    // them typed); every other method sends a "post" request over the same connection (the
    // websocket equivalent of a RestApi call) and delivers its typed result via the matching
    // WebsocketApiListener::onPostResponse overload, correlated back to the call by the
    // correlationId you pass in. start()/stop() own a dedicated IO thread - all listener
    // callbacks fire on that thread, not the caller's.
    class WebsocketApi
    {
    public:
        explicit WebsocketApi(const ApiConfig& config, WebsocketApiListener& listener);
        ~WebsocketApi();

        WebsocketApi(const WebsocketApi&) = delete;
        WebsocketApi& operator=(const WebsocketApi&) = delete;

        // Subscription requests
        void subscribe(SubscriptionType type, const std::map<std::string, std::string>& filters = {});
        void unsubscribe(SubscriptionType type, const std::map<std::string, std::string>& filters = {});

        // Post requests over websocket

        void spotMeta(std::optional<uint64_t> correlationId = std::nullopt);
        void meta(const std::optional<std::string>& dex = std::nullopt,
                  std::optional<uint64_t> correlationId = std::nullopt);
        void outcomeMeta(std::optional<uint64_t> correlationId = std::nullopt);
        void perpDexs(std::optional<uint64_t> correlationId = std::nullopt);

        void perpAnnotation(const std::string& coin, std::optional<uint64_t> correlationId = std::nullopt);
        void perpCategories(std::optional<uint64_t> correlationId = std::nullopt);
        void perpConciseAnnotations(std::optional<uint64_t> correlationId = std::nullopt);
        void allPerpMetas(std::optional<uint64_t> correlationId = std::nullopt);
        void perpsAtOpenInterestCap(const std::optional<std::string>& dex = std::nullopt,
                                    std::optional<uint64_t> correlationId = std::nullopt);
        void predictedFundings(std::optional<uint64_t> correlationId = std::nullopt);

        void metaAndAssetCtxs(const std::optional<std::string>& dex = std::nullopt,
                              std::optional<uint64_t> correlationId = std::nullopt);
        void spotMetaAndAssetCtxs(std::optional<uint64_t> correlationId = std::nullopt);
        void spotClearinghouseState(const std::string& user,
                                    const std::optional<std::string>& dex = std::nullopt,
                                    std::optional<uint64_t> correlationId = std::nullopt);
        void frontendOpenOrders(const std::string& user,
                                const std::optional<std::string>& dex = std::nullopt,
                                std::optional<uint64_t> correlationId = std::nullopt);
        void historicalOrders(const std::string& user, std::optional<uint64_t> correlationId = std::nullopt);
        void userTwapSliceFills(const std::string& user, std::optional<uint64_t> correlationId = std::nullopt);
        void userTwapSliceFillsByTime(const std::string& user,
                                      uint64_t startTime,
                                      const std::optional<uint64_t>& endTime = std::nullopt,
                                      const std::optional<bool>& aggregateByTime = std::nullopt,
                                      std::optional<uint64_t> correlationId = std::nullopt);
        void twapHistory(const std::string& user, std::optional<uint64_t> correlationId = std::nullopt);
        void activeAssetData(const std::string& user, const std::string& coin,
                             std::optional<uint64_t> correlationId = std::nullopt);
        void subAccounts(const std::string& user, std::optional<uint64_t> correlationId = std::nullopt);
        void userFees(const std::string& user, std::optional<uint64_t> correlationId = std::nullopt);
        void maxBuilderFee(const std::string& user, const std::string& builder,
                           std::optional<uint64_t> correlationId = std::nullopt);
        void approvedBuilders(const std::string& user, std::optional<uint64_t> correlationId = std::nullopt);

        void l2Book(const std::string& coin,
                   const std::optional<int>& nSigFigs = std::nullopt,
                   const std::optional<int>& mantissa = std::nullopt,
                   std::optional<uint64_t> correlationId = std::nullopt);
        void candleSnapshot(const std::string& coin,
                            const std::string& interval,
                            uint64_t startTime,
                            uint64_t endTime,
                            std::optional<uint64_t> correlationId = std::nullopt);
        void allMids(const std::optional<std::string>& dex = std::nullopt,
                    std::optional<uint64_t> correlationId = std::nullopt);
        void openOrders(const std::string& user,
                        const std::optional<std::string>& dex = std::nullopt,
                        std::optional<uint64_t> correlationId = std::nullopt);
        void orderStatus(const std::string& user, const OrderId& oid,
                         std::optional<uint64_t> correlationId = std::nullopt);
        void userFills(const std::string& user,
                       const std::optional<bool>& aggregateByTime = std::nullopt,
                       const std::optional<std::string>& dex = std::nullopt,
                       std::optional<uint64_t> correlationId = std::nullopt);
        void userFillsByTime(const std::string& user,
                             uint64_t startTime,
                             const std::optional<uint64_t>& endTime = std::nullopt,
                             const std::optional<bool>& aggregateByTime = std::nullopt,
                             const std::optional<std::string>& dex = std::nullopt,
                             std::optional<uint64_t> correlationId = std::nullopt);
        void clearinghouseState(const std::string& user,
                                const std::optional<std::string>& dex = std::nullopt,
                                std::optional<uint64_t> correlationId = std::nullopt);

        void recentTrades(const std::string& coin, std::optional<uint64_t> correlationId = std::nullopt);

        void userFunding(const std::string& user,
                         uint64_t startTime,
                         const std::optional<uint64_t>& endTime = std::nullopt,
                         std::optional<uint64_t> correlationId = std::nullopt);
        void userNonFundingLedgerUpdates(const std::string& user,
                                         uint64_t startTime,
                                         const std::optional<uint64_t>& endTime = std::nullopt,
                                         std::optional<uint64_t> correlationId = std::nullopt);
        void fundingHistory(const std::string& coin,
                            uint64_t startTime,
                            const std::optional<uint64_t>& endTime = std::nullopt,
                            std::optional<uint64_t> correlationId = std::nullopt);

        void vaultDetails(const std::string& vaultAddress,
                          const std::optional<std::string>& user = std::nullopt,
                          std::optional<uint64_t> correlationId = std::nullopt);
        void userVaultEquities(const std::string& user, std::optional<uint64_t> correlationId = std::nullopt);
        void portfolio(const std::string& user, std::optional<uint64_t> correlationId = std::nullopt);
        void referral(const std::string& user, std::optional<uint64_t> correlationId = std::nullopt);
        void userRole(const std::string& user, std::optional<uint64_t> correlationId = std::nullopt);

        void userRateLimit(const std::string& user, std::optional<uint64_t> correlationId = std::nullopt);

        void perpDexLimits(const std::string& dex, std::optional<uint64_t> correlationId = std::nullopt);
        void perpDexStatus(const std::string& dex, std::optional<uint64_t> correlationId = std::nullopt);
        void perpDeployAuctionStatus(std::optional<uint64_t> correlationId = std::nullopt);

        void settledOutcome(int outcome, std::optional<uint64_t> correlationId = std::nullopt);

        void borrowLendUserState(const std::string& user, std::optional<uint64_t> correlationId = std::nullopt);
        void borrowLendReserveState(int token, std::optional<uint64_t> correlationId = std::nullopt);
        void allBorrowLendReserveStates(std::optional<uint64_t> correlationId = std::nullopt);
        void userBorrowLendInterest(const std::string& user,
                                    uint64_t startTime,
                                    const std::optional<uint64_t>& endTime = std::nullopt,
                                    std::optional<uint64_t> correlationId = std::nullopt);
        void liquidatable(std::optional<uint64_t> correlationId = std::nullopt);

        void spotDeployState(const std::string& user, std::optional<uint64_t> correlationId = std::nullopt);
        void spotPairDeployAuctionStatus(std::optional<uint64_t> correlationId = std::nullopt);

        void userDexAbstractionState(const std::string& user, std::optional<uint64_t> correlationId = std::nullopt);
        void userAbstraction(const std::string& user, std::optional<uint64_t> correlationId = std::nullopt);
        void exchangeStatus(std::optional<uint64_t> correlationId = std::nullopt);

        void delegations(const std::string& user, std::optional<uint64_t> correlationId = std::nullopt);
        void delegatorSummary(const std::string& user, std::optional<uint64_t> correlationId = std::nullopt);
        void delegatorHistory(const std::string& user, std::optional<uint64_t> correlationId = std::nullopt);
        void delegatorRewards(const std::string& user, std::optional<uint64_t> correlationId = std::nullopt);

        void placeOrder(const std::vector<OrderRequest>& orders,
                               Grouping grouping,
                               const std::optional<Builder>& builder = std::nullopt,
                               std::optional<uint64_t> correlationId = std::nullopt,
                               const std::optional<std::string>& vaultAddress = std::nullopt);
        // fast = true sends Hyperliquid's "fast" flag (mempool priority; Standard abstraction only;
        // can't cancel trigger orders).
        void cancelOrder(const std::vector<CancelRequest>& cancels,
                         std::optional<uint64_t> correlationId = std::nullopt,
                         const std::optional<std::string>& vaultAddress = std::nullopt,
                         bool fast = false);
        void cancelOrderByCloid(const std::vector<CancelByCloidRequest>& cancels,
                                std::optional<uint64_t> correlationId = std::nullopt,
                                const std::optional<std::string>& vaultAddress = std::nullopt,
                                bool fast = false);
        // Schedules an exchange-side cancel-all ("dead man's switch"). Passing no time (or std::nullopt)
        // disarms any previously scheduled cancel; a future unix-ms timestamp arms it.
        void scheduleCancel(const std::optional<uint64_t>& time = std::nullopt,
                            std::optional<uint64_t> correlationId = std::nullopt,
                            const std::optional<std::string>& vaultAddress = std::nullopt);
        void modifyOrder(const ModifyRequest& modify,
                         std::optional<uint64_t> correlationId = std::nullopt,
                         const std::optional<std::string>& vaultAddress = std::nullopt);
        void batchModifyOrder(const std::vector<ModifyRequest>& modifies,
                              std::optional<uint64_t> correlationId = std::nullopt,
                              const std::optional<std::string>& vaultAddress = std::nullopt);

        void updateLeverage(const UpdateLeverageRequest& request,
                            std::optional<uint64_t> correlationId = std::nullopt,
                            const std::optional<std::string>& vaultAddress = std::nullopt);
        void updateIsolatedMargin(const UpdateIsolatedMarginRequest& request,
                                  std::optional<uint64_t> correlationId = std::nullopt,
                                  const std::optional<std::string>& vaultAddress = std::nullopt);

        void approveAgent(const ApproveAgentRequest& request,
                          std::optional<uint64_t> correlationId = std::nullopt);

        void agentSetAbstraction(UserAbstractionMode abstraction,
                                 std::optional<uint64_t> correlationId = std::nullopt,
                                 const std::optional<std::string>& vaultAddress = std::nullopt);

        void twapOrder(const TwapOrderRequest& request,
                       std::optional<uint64_t> correlationId = std::nullopt,
                       const std::optional<std::string>& vaultAddress = std::nullopt);
        void twapCancel(const TwapCancelRequest& request,
                        std::optional<uint64_t> correlationId = std::nullopt,
                        const std::optional<std::string>& vaultAddress = std::nullopt);

        void vaultTransfer(const VaultTransferRequest& request,
                           std::optional<uint64_t> correlationId = std::nullopt);

        void hip3LiquidatorTransfer(const Hip3LiquidatorTransferRequest& request,
                                    std::optional<uint64_t> correlationId = std::nullopt);

        void createSubAccount(const CreateSubAccountRequest& request,
                              std::optional<uint64_t> correlationId = std::nullopt);

        void subAccountTransfer(const SubAccountTransferRequest& request,
                                std::optional<uint64_t> correlationId = std::nullopt);

        void createVault(const CreateVaultRequest& request,
                         std::optional<uint64_t> correlationId = std::nullopt);

        void usdClassTransfer(const UsdClassTransferRequest& request,
                              std::optional<uint64_t> correlationId = std::nullopt);
        void sendAsset(const SendAssetRequest& request,
                       std::optional<uint64_t> correlationId = std::nullopt);
        void usdSend(const UsdSendRequest& request,
                    std::optional<uint64_t> correlationId = std::nullopt);
        void spotSend(const SpotSendRequest& request,
                     std::optional<uint64_t> correlationId = std::nullopt);
        void withdraw3(const Withdraw3Request& request,
                       std::optional<uint64_t> correlationId = std::nullopt);

        void approveBuilderFee(const ApproveBuilderFeeRequest& request,
                               std::optional<uint64_t> correlationId = std::nullopt);

        void userSetAbstraction(const UserSetAbstractionRequest& request,
                                std::optional<uint64_t> correlationId = std::nullopt);

        void setReferrer(const SetReferrerRequest& request,
                         std::optional<uint64_t> correlationId = std::nullopt);

        void cDeposit(uint64_t wei,
                     std::optional<uint64_t> correlationId = std::nullopt);
        void cWithdraw(uint64_t wei,
                      std::optional<uint64_t> correlationId = std::nullopt);
        void tokenDelegate(const TokenDelegateRequest& request,
                           std::optional<uint64_t> correlationId = std::nullopt);
        void borrowLend(const BorrowLendRequest& request,
                        std::optional<uint64_t> correlationId = std::nullopt);

        void spotDeployRegisterToken2(const SpotDeployRegisterToken2Request& request,
                                      std::optional<uint64_t> correlationId = std::nullopt);
        void spotDeployUserGenesis(const SpotDeployUserGenesisRequest& request,
                                   std::optional<uint64_t> correlationId = std::nullopt);
        void spotDeployGenesis(const SpotDeployGenesisRequest& request,
                               std::optional<uint64_t> correlationId = std::nullopt);
        void spotDeployRegisterSpot(const SpotDeployRegisterSpotRequest& request,
                                    std::optional<uint64_t> correlationId = std::nullopt);
        void spotDeployRegisterHyperliquidity(const SpotDeployRegisterHyperliquidityRequest& request,
                                              std::optional<uint64_t> correlationId = std::nullopt);
        void perpDeployRegisterAsset2(const PerpDeployRegisterAsset2Request& request,
                                      std::optional<uint64_t> correlationId = std::nullopt);

        void sendToEvmWithData(const SendToEvmWithDataRequest& request,
                               std::optional<uint64_t> correlationId = std::nullopt);
        // agentSendAsset/reserveRequestWeight/noop retain a vaultAddress parameter (matching
        // RestApi) even though Hyperliquid's real /exchange API and the official TS SDK's request
        // schemas don't define a vaultAddress field for these actions - see the tracking issue
        // referenced from the vaultAddress standardization PR for a possible follow-up to remove it.
        void agentSendAsset(const AgentSendAssetRequest& request,
                            std::optional<uint64_t> correlationId = std::nullopt,
                            const std::optional<std::string>& vaultAddress = std::nullopt);
        void reserveRequestWeight(const ReserveRequestWeightRequest& request,
                                  std::optional<uint64_t> correlationId = std::nullopt,
                                  const std::optional<std::string>& vaultAddress = std::nullopt);
        void noop(std::optional<uint64_t> correlationId = std::nullopt,
                 const std::optional<std::string>& vaultAddress = std::nullopt);

        void userDexAbstraction(const UserDexAbstractionRequest& request,
                                std::optional<uint64_t> correlationId = std::nullopt);
        void userPortfolioMargin(const UserPortfolioMarginRequest& request,
                                 std::optional<uint64_t> correlationId = std::nullopt);

        void start();
        void stop();

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}
