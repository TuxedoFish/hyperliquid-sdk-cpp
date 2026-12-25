#include "hyperliquid/rest/RestApi.h"
#include "hyperliquid/rest/RestApiListener.h"
#include "hyperliquid/rest/RestApiMessageParser.h"
#include "HttpSession.h"
#include "../messages/InfoRequestBuilder.h"
#include "../messages/ExchangeRequestBuilder.h"
#include "SymbolMap.h"
#include "signing/Signing.h"

#include <chrono>
#include <future>
#include <memory>
#include <set>
#include <thread>

#include <boost/asio/executor_work_guard.hpp>

#include <nlohmann/json.hpp>

#include "../config/Logger.h"
#include "hyperliquid/config/Config.h"

namespace hyperliquid {

namespace beast = boost::beast;
namespace net = boost::asio;
namespace ssl = boost::asio::ssl;

static RestApiListener defaultListener;

struct RestApi::Impl {
    net::io_context ioc;
    net::executor_work_guard<net::io_context::executor_type> work;
    ssl::context sslCtx;
    std::thread thread;
    std::string host;
    std::string port;
    RestApiListener& listener;
    ApiConfig config;
    ExchangeRequestBuilder exchangeRequestBuilder;

    Impl(const ApiConfig& config, RestApiListener& listener)
        : work(net::make_work_guard(ioc))
        , sslCtx(ssl::context::tlsv12_client)
        , host(toInfoEndpoint(config.env).host)
        , port(toInfoEndpoint(config.env).port)
        , listener(listener)
        , config(config)
    {
        sslCtx.set_default_verify_paths();
        sslCtx.set_verify_mode(ssl::verify_peer);
        thread = std::thread([this]() { ioc.run(); });
    }

    ~Impl()
    {
        work.reset();
        ioc.stop();
        if (thread.joinable()) thread.join();
    }

    // approveAgent and the other EIP-712 user-signed actions (usdClassTransfer/sendAsset/usdSend/
    // spotSend/withdraw3/approveBuilderFee/userSetAbstraction/cDeposit/cWithdraw/tokenDelegate; see
    // isUserSignedAction) are routed to Signing::prepareApproveAgentBody /
    // Signing::prepareUserSignedActionBody instead of the generic vaultAddress/expiresAfter path
    // used by the other (L1) exchange endpoints - see Signing::prepareBodyForType, shared with
    // WebsocketApi so both transports dispatch identically.
    nlohmann::ordered_json prepareBodyForType(RestEndpointType type, nlohmann::ordered_json body,
                                              const std::optional<std::string>& vaultAddress,
                                              const std::optional<uint64_t>& expiresAfter)
    {
        return Signing::prepareBodyForType(config, type, std::move(body), vaultAddress, expiresAfter);
    }

    void signAndSend(RestEndpointType type, nlohmann::ordered_json body,
                     const std::optional<std::string>& vaultAddress = std::nullopt,
                     const std::optional<uint64_t>& expiresAfter = std::nullopt)
    {
        auto prepared = prepareBodyForType(type, std::move(body), vaultAddress, expiresAfter);
        std::string serialized = prepared.dump();

        auto session = std::make_shared<HttpSession>(
            ioc, sslCtx, host, port, toPath(type),
            [this, type](const std::string& responseBody, unsigned int statusCode, beast::error_code ec) {
                if (ec) {
                    getLogger()->error("RestApi: error for {}: {}", toString(type), ec.message());
                    listener.onError(type, ec.message());
                    return;
                }
                if (statusCode == 429) {
                    getLogger()->warn("RestApi: rate limited (HTTP 429) for {}", toString(type));
                    listener.onRateLimitExceeded(type, responseBody);
                    return;
                }
                listener.onMessage(responseBody, type);
            });

        session->run(serialized);
    }

    std::string signAndSendSync(RestEndpointType type, nlohmann::ordered_json body,
                                const std::optional<std::string>& vaultAddress = std::nullopt,
                                const std::optional<uint64_t>& expiresAfter = std::nullopt)
    {
        auto prepared = prepareBodyForType(type, std::move(body), vaultAddress, expiresAfter);
        std::string serialized = prepared.dump();
        getLogger()->debug("{}", serialized);

        auto promise = std::make_shared<std::promise<std::string>>();
        auto future = promise->get_future();

        auto session = std::make_shared<HttpSession>(
            ioc, sslCtx, host, port, toPath(type),
            [promise](const std::string& responseBody, unsigned int statusCode, beast::error_code ec) {
                if (ec) {
                    promise->set_exception(std::make_exception_ptr(
                        RestApiTransportError("RestApi: " + ec.message())));
                    return;
                }
                if (statusCode == 429) {
                    promise->set_exception(std::make_exception_ptr(
                        RestApiRateLimitError("RestApi: HTTP 429 rate limited: " + responseBody)));
                    return;
                }
                promise->set_value(responseBody);
            });

        session->run(serialized);
        return future.get();
    }
};

RestApi::RestApi(const ApiConfig& config)
    : impl_(std::make_unique<Impl>(config, defaultListener))
{
    if (!config.skipBuildingSymbolMap) {
        impl_->exchangeRequestBuilder.initializeMapping(config, this);
    }
}

RestApi::RestApi(const ApiConfig& config, RestApiListener& listener)
    : impl_(std::make_unique<Impl>(config, listener))
{
    if (!config.skipBuildingSymbolMap) {
        impl_->exchangeRequestBuilder.initializeMapping(config, this);
    }
}

RestApi::~RestApi() = default;

SpotMetaResponse RestApi::spotMeta()
{
    return RestApiMessageParser().parseSpotMeta(
        impl_->signAndSendSync(RestEndpointType::SpotMeta, InfoRequestBuilder::spotMeta()));
}

MetaResponse RestApi::meta(const std::optional<std::string>& dex)
{
    return RestApiMessageParser().parseMeta(
        impl_->signAndSendSync(RestEndpointType::Meta, InfoRequestBuilder::meta(dex)));
}

OutcomeMetaResponse RestApi::outcomeMeta()
{
    return RestApiMessageParser().parseOutcomeMeta(
        impl_->signAndSendSync(RestEndpointType::OutcomeMeta, InfoRequestBuilder::outcomeMeta()));
}

SettledOutcomeResponse RestApi::settledOutcome(int outcome)
{
    return RestApiMessageParser().parseSettledOutcome(
        impl_->signAndSendSync(RestEndpointType::SettledOutcome, InfoRequestBuilder::settledOutcome(outcome)));
}

PerpDexsResponse RestApi::perpDexs()
{
    return RestApiMessageParser().parsePerpDexs(
        impl_->signAndSendSync(RestEndpointType::PerpDexs, InfoRequestBuilder::perpDexs()));
}

PerpsAtOpenInterestCapResponse RestApi::perpsAtOpenInterestCap(const std::optional<std::string>& dex)
{
    return RestApiMessageParser().parsePerpsAtOpenInterestCap(
        impl_->signAndSendSync(RestEndpointType::PerpsAtOpenInterestCap, InfoRequestBuilder::perpsAtOpenInterestCap(dex)));
}

PredictedFundingsResponse RestApi::predictedFundings()
{
    return RestApiMessageParser().parsePredictedFundings(
        impl_->signAndSendSync(RestEndpointType::PredictedFundings, InfoRequestBuilder::predictedFundings()));
}

PerpAnnotationResponse RestApi::perpAnnotation(const std::string& coin)
{
    return RestApiMessageParser().parsePerpAnnotation(
        impl_->signAndSendSync(RestEndpointType::PerpAnnotation, InfoRequestBuilder::perpAnnotation(coin)));
}

PerpCategoriesResponse RestApi::perpCategories()
{
    return RestApiMessageParser().parsePerpCategories(
        impl_->signAndSendSync(RestEndpointType::PerpCategories, InfoRequestBuilder::perpCategories()));
}

PerpConciseAnnotationsResponse RestApi::perpConciseAnnotations()
{
    return RestApiMessageParser().parsePerpConciseAnnotations(
        impl_->signAndSendSync(RestEndpointType::PerpConciseAnnotations, InfoRequestBuilder::perpConciseAnnotations()));
}

AllPerpMetasResponse RestApi::allPerpMetas()
{
    return RestApiMessageParser().parseAllPerpMetas(
        impl_->signAndSendSync(RestEndpointType::AllPerpMetas, InfoRequestBuilder::allPerpMetas()));
}

PerpDexLimitsResponse RestApi::perpDexLimits(const std::string& dex)
{
    return RestApiMessageParser().parsePerpDexLimits(
        impl_->signAndSendSync(RestEndpointType::PerpDexLimits, InfoRequestBuilder::perpDexLimits(dex)));
}

PerpDexStatusResponse RestApi::perpDexStatus(const std::string& dex)
{
    return RestApiMessageParser().parsePerpDexStatus(
        impl_->signAndSendSync(RestEndpointType::PerpDexStatus, InfoRequestBuilder::perpDexStatus(dex)));
}

PerpDeployAuctionStatusResponse RestApi::perpDeployAuctionStatus()
{
    return RestApiMessageParser().parsePerpDeployAuctionStatus(
        impl_->signAndSendSync(RestEndpointType::PerpDeployAuctionStatus, InfoRequestBuilder::perpDeployAuctionStatus()));
}

UserFundingLedgerUpdateResponse RestApi::userFunding(const std::string& user,
                                                      uint64_t startTime,
                                                      const std::optional<uint64_t>& endTime)
{
    return RestApiMessageParser().parseUserFunding(
        impl_->signAndSendSync(RestEndpointType::UserFunding, InfoRequestBuilder::userFunding(user, startTime, endTime)));
}

UserFundingLedgerUpdateResponse RestApi::userNonFundingLedgerUpdates(const std::string& user,
                                                                      uint64_t startTime,
                                                                      const std::optional<uint64_t>& endTime)
{
    return RestApiMessageParser().parseUserNonFundingLedgerUpdates(
        impl_->signAndSendSync(RestEndpointType::UserNonFundingLedgerUpdates,
                               InfoRequestBuilder::userNonFundingLedgerUpdates(user, startTime, endTime)));
}

FundingHistoryResponse RestApi::fundingHistory(const std::string& coin,
                                               uint64_t startTime,
                                               const std::optional<uint64_t>& endTime)
{
    return RestApiMessageParser().parseFundingHistory(
        impl_->signAndSendSync(RestEndpointType::FundingHistory, InfoRequestBuilder::fundingHistory(coin, startTime, endTime)));
}

L2BookResponse RestApi::l2Book(const std::string& coin,
                               const std::optional<int>& nSigFigs,
                               const std::optional<int>& mantissa)
{
    return RestApiMessageParser().parseL2Book(
        impl_->signAndSendSync(RestEndpointType::L2Book, InfoRequestBuilder::l2Book(coin, nSigFigs, mantissa)));
}

CandleSnapshotResponse RestApi::candleSnapshot(const std::string& coin,
                                               const std::string& interval,
                                               uint64_t startTime,
                                               uint64_t endTime)
{
    return RestApiMessageParser().parseCandleSnapshot(
        impl_->signAndSendSync(RestEndpointType::CandleSnapshot,
                               InfoRequestBuilder::candleSnapshot(coin, interval, startTime, endTime)));
}

RecentTradesResponse RestApi::recentTrades(const std::string& coin)
{
    return RestApiMessageParser().parseRecentTrades(
        impl_->signAndSendSync(RestEndpointType::RecentTrades, InfoRequestBuilder::recentTrades(coin)));
}

AllMidsResponse RestApi::allMids(const std::optional<std::string>& dex)
{
    return RestApiMessageParser().parseAllMids(
        impl_->signAndSendSync(RestEndpointType::AllMids, InfoRequestBuilder::allMids(dex)));
}

OpenOrdersResponse RestApi::openOrders(const std::string& user, const std::optional<std::string>& dex)
{
    return RestApiMessageParser().parseOpenOrders(
        impl_->signAndSendSync(RestEndpointType::OpenOrders, InfoRequestBuilder::openOrders(user, dex)));
}

OrderStatusResponse RestApi::orderStatus(const std::string& user, const OrderId& oid)
{
    return RestApiMessageParser().parseOrderStatus(
        impl_->signAndSendSync(RestEndpointType::OrderStatus, InfoRequestBuilder::orderStatus(user, oid)));
}

UserFillsResponse RestApi::userFills(const std::string& user,
                                     const std::optional<bool>& aggregateByTime,
                                     const std::optional<std::string>& dex)
{
    return RestApiMessageParser().parseUserFills(
        impl_->signAndSendSync(RestEndpointType::UserFills,
                               InfoRequestBuilder::userFills(user, aggregateByTime, dex)));
}

UserFillsResponse RestApi::userFillsByTime(const std::string& user,
                                           uint64_t startTime,
                                           const std::optional<uint64_t>& endTime,
                                           const std::optional<bool>& aggregateByTime,
                                           const std::optional<std::string>& dex)
{
    return RestApiMessageParser().parseUserFillsByTime(
        impl_->signAndSendSync(RestEndpointType::UserFillsByTime,
                               InfoRequestBuilder::userFillsByTime(user, startTime, endTime, aggregateByTime, dex)));
}

ClearinghouseState RestApi::clearinghouseState(const std::string& user, const std::optional<std::string>& dex)
{
    return RestApiMessageParser().parseClearinghouseState(
        impl_->signAndSendSync(RestEndpointType::ClearinghouseState,
                               InfoRequestBuilder::clearinghouseState(user, dex)));
}

UserRateLimitResponse RestApi::userRateLimit(const std::string& user)
{
    return RestApiMessageParser().parseUserRateLimit(
        impl_->signAndSendSync(RestEndpointType::UserRateLimit, InfoRequestBuilder::userRateLimit(user)));
}

MetaAndAssetCtxsResponse RestApi::metaAndAssetCtxs(const std::optional<std::string>& dex)
{
    return RestApiMessageParser().parseMetaAndAssetCtxs(
        impl_->signAndSendSync(RestEndpointType::MetaAndAssetCtxs, InfoRequestBuilder::metaAndAssetCtxs(dex)));
}

SpotMetaAndAssetCtxsResponse RestApi::spotMetaAndAssetCtxs()
{
    return RestApiMessageParser().parseSpotMetaAndAssetCtxs(
        impl_->signAndSendSync(RestEndpointType::SpotMetaAndAssetCtxs, InfoRequestBuilder::spotMetaAndAssetCtxs()));
}

SpotClearinghouseStateResponse RestApi::spotClearinghouseState(const std::string& user,
                                                                const std::optional<std::string>& dex)
{
    return RestApiMessageParser().parseSpotClearinghouseState(
        impl_->signAndSendSync(RestEndpointType::SpotClearinghouseState,
                               InfoRequestBuilder::spotClearinghouseState(user, dex)));
}

SpotDeployStateResponse RestApi::spotDeployState(const std::string& user)
{
    return RestApiMessageParser().parseSpotDeployState(
        impl_->signAndSendSync(RestEndpointType::SpotDeployState, InfoRequestBuilder::spotDeployState(user)));
}

SpotPairDeployAuctionStatusResponse RestApi::spotPairDeployAuctionStatus()
{
    return RestApiMessageParser().parseSpotPairDeployAuctionStatus(
        impl_->signAndSendSync(RestEndpointType::SpotPairDeployAuctionStatus,
                               InfoRequestBuilder::spotPairDeployAuctionStatus()));
}

FrontendOpenOrdersResponse RestApi::frontendOpenOrders(const std::string& user, const std::optional<std::string>& dex)
{
    return RestApiMessageParser().parseFrontendOpenOrders(
        impl_->signAndSendSync(RestEndpointType::FrontendOpenOrders,
                               InfoRequestBuilder::frontendOpenOrders(user, dex)));
}

HistoricalOrdersResponse RestApi::historicalOrders(const std::string& user)
{
    return RestApiMessageParser().parseHistoricalOrders(
        impl_->signAndSendSync(RestEndpointType::HistoricalOrders, InfoRequestBuilder::historicalOrders(user)));
}

UserTwapSliceFillsResponse RestApi::userTwapSliceFills(const std::string& user)
{
    return RestApiMessageParser().parseUserTwapSliceFills(
        impl_->signAndSendSync(RestEndpointType::UserTwapSliceFills, InfoRequestBuilder::userTwapSliceFills(user)));
}

UserTwapSliceFillsResponse RestApi::userTwapSliceFillsByTime(const std::string& user,
                                                              uint64_t startTime,
                                                              const std::optional<uint64_t>& endTime,
                                                              const std::optional<bool>& aggregateByTime)
{
    return RestApiMessageParser().parseUserTwapSliceFillsByTime(
        impl_->signAndSendSync(RestEndpointType::UserTwapSliceFillsByTime,
                               InfoRequestBuilder::userTwapSliceFillsByTime(user, startTime, endTime, aggregateByTime)));
}

TwapHistoryResponse RestApi::twapHistory(const std::string& user)
{
    return RestApiMessageParser().parseTwapHistory(
        impl_->signAndSendSync(RestEndpointType::TwapHistory, InfoRequestBuilder::twapHistory(user)));
}

ActiveAssetData RestApi::activeAssetData(const std::string& user, const std::string& coin)
{
    return RestApiMessageParser().parseActiveAssetData(
        impl_->signAndSendSync(RestEndpointType::ActiveAssetData, InfoRequestBuilder::activeAssetData(user, coin)));
}

SubAccountsResponse RestApi::subAccounts(const std::string& user)
{
    return RestApiMessageParser().parseSubAccounts(
        impl_->signAndSendSync(RestEndpointType::SubAccounts, InfoRequestBuilder::subAccounts(user)));
}

UserFeesResponse RestApi::userFees(const std::string& user)
{
    return RestApiMessageParser().parseUserFees(
        impl_->signAndSendSync(RestEndpointType::UserFees, InfoRequestBuilder::userFees(user)));
}

MaxBuilderFeeResponse RestApi::maxBuilderFee(const std::string& user, const std::string& builder)
{
    return RestApiMessageParser().parseMaxBuilderFee(
        impl_->signAndSendSync(RestEndpointType::MaxBuilderFee, InfoRequestBuilder::maxBuilderFee(user, builder)));
}

ApprovedBuildersResponse RestApi::approvedBuilders(const std::string& user)
{
    return RestApiMessageParser().parseApprovedBuilders(
        impl_->signAndSendSync(RestEndpointType::ApprovedBuilders, InfoRequestBuilder::approvedBuilders(user)));
}

VaultDetailsResponse RestApi::vaultDetails(const std::string& vaultAddress, const std::optional<std::string>& user)
{
    return RestApiMessageParser().parseVaultDetails(
        impl_->signAndSendSync(RestEndpointType::VaultDetails,
                               InfoRequestBuilder::vaultDetails(vaultAddress, user)));
}

UserVaultEquitiesResponse RestApi::userVaultEquities(const std::string& user)
{
    return RestApiMessageParser().parseUserVaultEquities(
        impl_->signAndSendSync(RestEndpointType::UserVaultEquities, InfoRequestBuilder::userVaultEquities(user)));
}

PortfolioResponse RestApi::portfolio(const std::string& user)
{
    return RestApiMessageParser().parsePortfolio(
        impl_->signAndSendSync(RestEndpointType::Portfolio, InfoRequestBuilder::portfolio(user)));
}

ReferralResponse RestApi::referral(const std::string& user)
{
    return RestApiMessageParser().parseReferral(
        impl_->signAndSendSync(RestEndpointType::Referral, InfoRequestBuilder::referral(user)));
}

UserRoleResponse RestApi::userRole(const std::string& user)
{
    return RestApiMessageParser().parseUserRole(
        impl_->signAndSendSync(RestEndpointType::UserRole, InfoRequestBuilder::userRole(user)));
}

BorrowLendUserStateResponse RestApi::borrowLendUserState(const std::string& user)
{
    return RestApiMessageParser().parseBorrowLendUserState(
        impl_->signAndSendSync(RestEndpointType::BorrowLendUserState,
                               InfoRequestBuilder::borrowLendUserState(user)));
}

BorrowLendReserveState RestApi::borrowLendReserveState(int token)
{
    return RestApiMessageParser().parseBorrowLendReserveState(
        impl_->signAndSendSync(RestEndpointType::BorrowLendReserveState,
                               InfoRequestBuilder::borrowLendReserveState(token)));
}

AllBorrowLendReserveStatesResponse RestApi::allBorrowLendReserveStates()
{
    return RestApiMessageParser().parseAllBorrowLendReserveStates(
        impl_->signAndSendSync(RestEndpointType::AllBorrowLendReserveStates,
                               InfoRequestBuilder::allBorrowLendReserveStates()));
}

UserBorrowLendInterestResponse RestApi::userBorrowLendInterest(const std::string& user,
                                                                uint64_t startTime,
                                                                const std::optional<uint64_t>& endTime)
{
    return RestApiMessageParser().parseUserBorrowLendInterest(
        impl_->signAndSendSync(RestEndpointType::UserBorrowLendInterest,
                               InfoRequestBuilder::userBorrowLendInterest(user, startTime, endTime)));
}

LiquidatableResponse RestApi::liquidatable()
{
    return RestApiMessageParser().parseLiquidatable(
        impl_->signAndSendSync(RestEndpointType::Liquidatable, InfoRequestBuilder::liquidatable()));
}

UserDexAbstractionResponse RestApi::userDexAbstractionState(const std::string& user)
{
    return RestApiMessageParser().parseUserDexAbstractionState(
        impl_->signAndSendSync(RestEndpointType::UserDexAbstractionState,
                               InfoRequestBuilder::userDexAbstractionState(user)));
}

UserAbstractionResponse RestApi::userAbstraction(const std::string& user)
{
    return RestApiMessageParser().parseUserAbstraction(
        impl_->signAndSendSync(RestEndpointType::UserAbstraction, InfoRequestBuilder::userAbstraction(user)));
}

ExchangeStatusResponse RestApi::exchangeStatus()
{
    return RestApiMessageParser().parseExchangeStatus(
        impl_->signAndSendSync(RestEndpointType::ExchangeStatus, InfoRequestBuilder::exchangeStatus()));
}

PlaceOrderResponse RestApi::placeOrder(const std::vector<OrderRequest>& orders,
                                Grouping grouping,
                                const std::optional<Builder>& builder,
                                const std::optional<std::string>& vaultAddress)
{
    return RestApiMessageParser().parsePlaceOrder(
        impl_->signAndSendSync(RestEndpointType::PlaceOrder,
                                  impl_->exchangeRequestBuilder.placeOrder(orders, grouping, builder),
                                  vaultAddress));
}

CancelOrderResponse RestApi::cancelOrder(const std::vector<CancelRequest>& cancels,
                                 const std::optional<std::string>& vaultAddress, bool fast)
{
    return RestApiMessageParser().parseCancelOrder(
        impl_->signAndSendSync(RestEndpointType::CancelOrder,
                                   impl_->exchangeRequestBuilder.cancelOrder(cancels, fast),
                                   vaultAddress));
}

CancelOrderResponse RestApi::cancelOrderByCloid(const std::vector<CancelByCloidRequest>& cancels,
                                        const std::optional<std::string>& vaultAddress, bool fast)
{
    return RestApiMessageParser().parseCancelOrder(
        impl_->signAndSendSync(RestEndpointType::CancelOrderByCloid,
                                   impl_->exchangeRequestBuilder.cancelOrderByCloid(cancels, fast),
                                   vaultAddress));
}

SimpleResponse RestApi::scheduleCancel(const std::optional<uint64_t>& time,
                               const std::optional<std::string>& vaultAddress)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::ScheduleCancel,
                                   impl_->exchangeRequestBuilder.scheduleCancel(time),
                                   vaultAddress));
}

ModifyOrderResponse RestApi::modifyOrder(const ModifyRequest& modify,
                                 const std::optional<std::string>& vaultAddress)
{
    return RestApiMessageParser().parseModifyOrder(
        impl_->signAndSendSync(RestEndpointType::ModifyOrder,
                                   impl_->exchangeRequestBuilder.modifyOrder(modify),
                                   vaultAddress));
}

ModifyOrderResponse RestApi::batchModifyOrder(const std::vector<ModifyRequest>& modifies,
                                      const std::optional<std::string>& vaultAddress)
{
    return RestApiMessageParser().parseModifyOrder(
        impl_->signAndSendSync(RestEndpointType::BatchModifyOrder,
                                   impl_->exchangeRequestBuilder.batchModifyOrder(modifies),
                                   vaultAddress));
}

SimpleResponse RestApi::updateLeverage(const UpdateLeverageRequest& request,
                               const std::optional<std::string>& vaultAddress)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::UpdateLeverage,
                                   impl_->exchangeRequestBuilder.updateLeverage(request),
                                   vaultAddress));
}

SimpleResponse RestApi::updateIsolatedMargin(const UpdateIsolatedMarginRequest& request,
                               const std::optional<std::string>& vaultAddress)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::UpdateIsolatedMargin,
                                   impl_->exchangeRequestBuilder.updateIsolatedMargin(request),
                                   vaultAddress));
}

SimpleResponse RestApi::approveAgent(const ApproveAgentRequest& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::ApproveAgent,
                                   impl_->exchangeRequestBuilder.approveAgent(request)));
}

SimpleResponse RestApi::agentSetAbstraction(UserAbstractionMode abstraction,
                               const std::optional<std::string>& vaultAddress)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::AgentSetAbstraction,
                                   impl_->exchangeRequestBuilder.agentSetAbstraction(abstraction),
                                   vaultAddress));
}

TwapOrderResponse RestApi::twapOrder(const TwapOrderRequest& request,
                               const std::optional<std::string>& vaultAddress)
{
    return RestApiMessageParser().parseTwapOrder(
        impl_->signAndSendSync(RestEndpointType::TwapOrder,
                                   impl_->exchangeRequestBuilder.twapOrder(request),
                                   vaultAddress));
}

TwapCancelResponse RestApi::twapCancel(const TwapCancelRequest& request,
                               const std::optional<std::string>& vaultAddress)
{
    return RestApiMessageParser().parseTwapCancel(
        impl_->signAndSendSync(RestEndpointType::TwapCancel,
                                   impl_->exchangeRequestBuilder.twapCancel(request),
                                   vaultAddress));
}

SimpleResponse RestApi::vaultTransfer(const VaultTransferRequest& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::VaultTransfer,
                                   impl_->exchangeRequestBuilder.vaultTransfer(request)));
}

SimpleResponse RestApi::hip3LiquidatorTransfer(const Hip3LiquidatorTransferRequest& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::Hip3LiquidatorTransfer,
                                   impl_->exchangeRequestBuilder.hip3LiquidatorTransfer(request)));
}

CreateSubAccountResponse RestApi::createSubAccount(const CreateSubAccountRequest& request)
{
    return RestApiMessageParser().parseCreateSubAccount(
        impl_->signAndSendSync(RestEndpointType::CreateSubAccount,
                                   impl_->exchangeRequestBuilder.createSubAccount(request)));
}

SimpleResponse RestApi::subAccountTransfer(const SubAccountTransferRequest& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::SubAccountTransfer,
                                   impl_->exchangeRequestBuilder.subAccountTransfer(request)));
}

CreateVaultResponse RestApi::createVault(const CreateVaultRequest& request)
{
    return RestApiMessageParser().parseCreateVault(
        impl_->signAndSendSync(RestEndpointType::CreateVault,
                                   impl_->exchangeRequestBuilder.createVault(request)));
}

SimpleResponse RestApi::borrowLend(const BorrowLendRequest& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::BorrowLend,
                                   impl_->exchangeRequestBuilder.borrowLend(request)));
}

SimpleResponse RestApi::spotDeployRegisterToken2(const SpotDeployRegisterToken2Request& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::SpotDeployRegisterToken2,
                                   impl_->exchangeRequestBuilder.spotDeployRegisterToken2(request)));
}

SimpleResponse RestApi::spotDeployUserGenesis(const SpotDeployUserGenesisRequest& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::SpotDeployUserGenesis,
                                   impl_->exchangeRequestBuilder.spotDeployUserGenesis(request)));
}

SimpleResponse RestApi::spotDeployGenesis(const SpotDeployGenesisRequest& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::SpotDeployGenesis,
                                   impl_->exchangeRequestBuilder.spotDeployGenesis(request)));
}

SimpleResponse RestApi::spotDeployRegisterSpot(const SpotDeployRegisterSpotRequest& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::SpotDeployRegisterSpot,
                                   impl_->exchangeRequestBuilder.spotDeployRegisterSpot(request)));
}

SimpleResponse RestApi::spotDeployRegisterHyperliquidity(const SpotDeployRegisterHyperliquidityRequest& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::SpotDeployRegisterHyperliquidity,
                                   impl_->exchangeRequestBuilder.spotDeployRegisterHyperliquidity(request)));
}

SimpleResponse RestApi::perpDeployRegisterAsset2(const PerpDeployRegisterAsset2Request& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::PerpDeployRegisterAsset2,
                                   impl_->exchangeRequestBuilder.perpDeployRegisterAsset2(request)));
}

SimpleResponse RestApi::usdClassTransfer(const UsdClassTransferRequest& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::UsdClassTransfer,
                                   impl_->exchangeRequestBuilder.usdClassTransfer(request)));
}

SimpleResponse RestApi::sendAsset(const SendAssetRequest& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::SendAsset,
                                   impl_->exchangeRequestBuilder.sendAsset(request)));
}

SimpleResponse RestApi::usdSend(const UsdSendRequest& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::UsdSend,
                                   impl_->exchangeRequestBuilder.usdSend(request)));
}

SimpleResponse RestApi::spotSend(const SpotSendRequest& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::SpotSend,
                                   impl_->exchangeRequestBuilder.spotSend(request)));
}

SimpleResponse RestApi::withdraw3(const Withdraw3Request& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::Withdraw3,
                                   impl_->exchangeRequestBuilder.withdraw3(request)));
}

SimpleResponse RestApi::approveBuilderFee(const ApproveBuilderFeeRequest& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::ApproveBuilderFee,
                                   impl_->exchangeRequestBuilder.approveBuilderFee(request)));
}

SimpleResponse RestApi::userSetAbstraction(const UserSetAbstractionRequest& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::UserSetAbstraction,
                                   impl_->exchangeRequestBuilder.userSetAbstraction(request)));
}

SimpleResponse RestApi::setReferrer(const SetReferrerRequest& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::SetReferrer,
                                   impl_->exchangeRequestBuilder.setReferrer(request)));
}

SimpleResponse RestApi::cDeposit(uint64_t wei)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::CDeposit, impl_->exchangeRequestBuilder.cDeposit(wei)));
}

SimpleResponse RestApi::cWithdraw(uint64_t wei)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::CWithdraw, impl_->exchangeRequestBuilder.cWithdraw(wei)));
}

SimpleResponse RestApi::tokenDelegate(const TokenDelegateRequest& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::TokenDelegate, impl_->exchangeRequestBuilder.tokenDelegate(request)));
}

DelegationsResponse RestApi::delegations(const std::string& user)
{
    return RestApiMessageParser().parseDelegations(
        impl_->signAndSendSync(RestEndpointType::Delegations, InfoRequestBuilder::delegations(user)));
}

DelegatorSummaryResponse RestApi::delegatorSummary(const std::string& user)
{
    return RestApiMessageParser().parseDelegatorSummary(
        impl_->signAndSendSync(RestEndpointType::DelegatorSummary, InfoRequestBuilder::delegatorSummary(user)));
}

DelegatorHistoryResponse RestApi::delegatorHistory(const std::string& user)
{
    return RestApiMessageParser().parseDelegatorHistory(
        impl_->signAndSendSync(RestEndpointType::DelegatorHistory, InfoRequestBuilder::delegatorHistory(user)));
}

DelegatorRewardsResponse RestApi::delegatorRewards(const std::string& user)
{
    return RestApiMessageParser().parseDelegatorRewards(
        impl_->signAndSendSync(RestEndpointType::DelegatorRewards, InfoRequestBuilder::delegatorRewards(user)));
}

SimpleResponse RestApi::sendToEvmWithData(const SendToEvmWithDataRequest& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::SendToEvmWithData,
                                   impl_->exchangeRequestBuilder.sendToEvmWithData(request)));
}

SimpleResponse RestApi::userDexAbstraction(const UserDexAbstractionRequest& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::UserDexAbstraction,
                                   impl_->exchangeRequestBuilder.userDexAbstraction(request)));
}

SimpleResponse RestApi::userPortfolioMargin(const UserPortfolioMarginRequest& request)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::UserPortfolioMargin,
                                   impl_->exchangeRequestBuilder.userPortfolioMargin(request)));
}

SimpleResponse RestApi::agentSendAsset(const AgentSendAssetRequest& request,
                               const std::optional<std::string>& vaultAddress)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::AgentSendAsset,
                                   impl_->exchangeRequestBuilder.agentSendAsset(request),
                                   vaultAddress));
}

SimpleResponse RestApi::reserveRequestWeight(const ReserveRequestWeightRequest& request,
                               const std::optional<std::string>& vaultAddress)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::ReserveRequestWeight,
                                   impl_->exchangeRequestBuilder.reserveRequestWeight(request),
                                   vaultAddress));
}

SimpleResponse RestApi::noop(const std::optional<std::string>& vaultAddress)
{
    return RestApiMessageParser().parseSimpleResponse(
        impl_->signAndSendSync(RestEndpointType::Noop,
                                   impl_->exchangeRequestBuilder.noop(),
                                   vaultAddress));
}


void RestApi::spotMetaAsync()
{
    impl_->signAndSend(RestEndpointType::SpotMeta, InfoRequestBuilder::spotMeta());
}

void RestApi::metaAsync(const std::optional<std::string>& dex)
{
    impl_->signAndSend(RestEndpointType::Meta, InfoRequestBuilder::meta(dex));
}

void RestApi::outcomeMetaAsync()
{
    impl_->signAndSend(RestEndpointType::OutcomeMeta, InfoRequestBuilder::outcomeMeta());
}

void RestApi::settledOutcomeAsync(int outcome)
{
    impl_->signAndSend(RestEndpointType::SettledOutcome, InfoRequestBuilder::settledOutcome(outcome));
}

void RestApi::perpDexsAsync()
{
    impl_->signAndSend(RestEndpointType::PerpDexs, InfoRequestBuilder::perpDexs());
}

void RestApi::perpsAtOpenInterestCapAsync(const std::optional<std::string>& dex)
{
    impl_->signAndSend(RestEndpointType::PerpsAtOpenInterestCap, InfoRequestBuilder::perpsAtOpenInterestCap(dex));
}

void RestApi::predictedFundingsAsync()
{
    impl_->signAndSend(RestEndpointType::PredictedFundings, InfoRequestBuilder::predictedFundings());
}

void RestApi::perpAnnotationAsync(const std::string& coin)
{
    impl_->signAndSend(RestEndpointType::PerpAnnotation, InfoRequestBuilder::perpAnnotation(coin));
}

void RestApi::perpCategoriesAsync()
{
    impl_->signAndSend(RestEndpointType::PerpCategories, InfoRequestBuilder::perpCategories());
}

void RestApi::perpConciseAnnotationsAsync()
{
    impl_->signAndSend(RestEndpointType::PerpConciseAnnotations, InfoRequestBuilder::perpConciseAnnotations());
}

void RestApi::allPerpMetasAsync()
{
    impl_->signAndSend(RestEndpointType::AllPerpMetas, InfoRequestBuilder::allPerpMetas());
}

void RestApi::perpDexLimitsAsync(const std::string& dex)
{
    impl_->signAndSend(RestEndpointType::PerpDexLimits, InfoRequestBuilder::perpDexLimits(dex));
}

void RestApi::perpDexStatusAsync(const std::string& dex)
{
    impl_->signAndSend(RestEndpointType::PerpDexStatus, InfoRequestBuilder::perpDexStatus(dex));
}

void RestApi::perpDeployAuctionStatusAsync()
{
    impl_->signAndSend(RestEndpointType::PerpDeployAuctionStatus, InfoRequestBuilder::perpDeployAuctionStatus());
}

void RestApi::userFundingAsync(const std::string& user,
                               uint64_t startTime,
                               const std::optional<uint64_t>& endTime)
{
    impl_->signAndSend(RestEndpointType::UserFunding, InfoRequestBuilder::userFunding(user, startTime, endTime));
}

void RestApi::userNonFundingLedgerUpdatesAsync(const std::string& user,
                                               uint64_t startTime,
                                               const std::optional<uint64_t>& endTime)
{
    impl_->signAndSend(RestEndpointType::UserNonFundingLedgerUpdates,
                       InfoRequestBuilder::userNonFundingLedgerUpdates(user, startTime, endTime));
}

void RestApi::fundingHistoryAsync(const std::string& coin,
                                  uint64_t startTime,
                                  const std::optional<uint64_t>& endTime)
{
    impl_->signAndSend(RestEndpointType::FundingHistory, InfoRequestBuilder::fundingHistory(coin, startTime, endTime));
}

void RestApi::l2BookAsync(const std::string& coin,
                          const std::optional<int>& nSigFigs,
                          const std::optional<int>& mantissa)
{
    impl_->signAndSend(RestEndpointType::L2Book, InfoRequestBuilder::l2Book(coin, nSigFigs, mantissa));
}

void RestApi::candleSnapshotAsync(const std::string& coin,
                                  const std::string& interval,
                                  uint64_t startTime,
                                  uint64_t endTime)
{
    impl_->signAndSend(RestEndpointType::CandleSnapshot,
                       InfoRequestBuilder::candleSnapshot(coin, interval, startTime, endTime));
}

void RestApi::recentTradesAsync(const std::string& coin)
{
    impl_->signAndSend(RestEndpointType::RecentTrades, InfoRequestBuilder::recentTrades(coin));
}

void RestApi::allMidsAsync(const std::optional<std::string>& dex)
{
    impl_->signAndSend(RestEndpointType::AllMids, InfoRequestBuilder::allMids(dex));
}

void RestApi::openOrdersAsync(const std::string& user, const std::optional<std::string>& dex)
{
    impl_->signAndSend(RestEndpointType::OpenOrders, InfoRequestBuilder::openOrders(user, dex));
}

void RestApi::orderStatusAsync(const std::string& user, const OrderId& oid)
{
    impl_->signAndSend(RestEndpointType::OrderStatus, InfoRequestBuilder::orderStatus(user, oid));
}

void RestApi::userFillsAsync(const std::string& user,
                             const std::optional<bool>& aggregateByTime,
                             const std::optional<std::string>& dex)
{
    impl_->signAndSend(RestEndpointType::UserFills, InfoRequestBuilder::userFills(user, aggregateByTime, dex));
}

void RestApi::userFillsByTimeAsync(const std::string& user,
                                   uint64_t startTime,
                                   const std::optional<uint64_t>& endTime,
                                   const std::optional<bool>& aggregateByTime,
                                   const std::optional<std::string>& dex)
{
    impl_->signAndSend(RestEndpointType::UserFillsByTime,
                       InfoRequestBuilder::userFillsByTime(user, startTime, endTime, aggregateByTime, dex));
}

void RestApi::clearinghouseStateAsync(const std::string& user, const std::optional<std::string>& dex)
{
    impl_->signAndSend(RestEndpointType::ClearinghouseState, InfoRequestBuilder::clearinghouseState(user, dex));
}

void RestApi::userRateLimitAsync(const std::string& user)
{
    impl_->signAndSend(RestEndpointType::UserRateLimit, InfoRequestBuilder::userRateLimit(user));
}

void RestApi::metaAndAssetCtxsAsync(const std::optional<std::string>& dex)
{
    impl_->signAndSend(RestEndpointType::MetaAndAssetCtxs, InfoRequestBuilder::metaAndAssetCtxs(dex));
}

void RestApi::spotMetaAndAssetCtxsAsync()
{
    impl_->signAndSend(RestEndpointType::SpotMetaAndAssetCtxs, InfoRequestBuilder::spotMetaAndAssetCtxs());
}

void RestApi::spotClearinghouseStateAsync(const std::string& user, const std::optional<std::string>& dex)
{
    impl_->signAndSend(RestEndpointType::SpotClearinghouseState, InfoRequestBuilder::spotClearinghouseState(user, dex));
}

void RestApi::spotDeployStateAsync(const std::string& user)
{
    impl_->signAndSend(RestEndpointType::SpotDeployState, InfoRequestBuilder::spotDeployState(user));
}

void RestApi::spotPairDeployAuctionStatusAsync()
{
    impl_->signAndSend(RestEndpointType::SpotPairDeployAuctionStatus, InfoRequestBuilder::spotPairDeployAuctionStatus());
}

void RestApi::frontendOpenOrdersAsync(const std::string& user, const std::optional<std::string>& dex)
{
    impl_->signAndSend(RestEndpointType::FrontendOpenOrders, InfoRequestBuilder::frontendOpenOrders(user, dex));
}

void RestApi::historicalOrdersAsync(const std::string& user)
{
    impl_->signAndSend(RestEndpointType::HistoricalOrders, InfoRequestBuilder::historicalOrders(user));
}

void RestApi::userTwapSliceFillsAsync(const std::string& user)
{
    impl_->signAndSend(RestEndpointType::UserTwapSliceFills, InfoRequestBuilder::userTwapSliceFills(user));
}

void RestApi::userTwapSliceFillsByTimeAsync(const std::string& user,
                                            uint64_t startTime,
                                            const std::optional<uint64_t>& endTime,
                                            const std::optional<bool>& aggregateByTime)
{
    impl_->signAndSend(RestEndpointType::UserTwapSliceFillsByTime,
                       InfoRequestBuilder::userTwapSliceFillsByTime(user, startTime, endTime, aggregateByTime));
}

void RestApi::twapHistoryAsync(const std::string& user)
{
    impl_->signAndSend(RestEndpointType::TwapHistory, InfoRequestBuilder::twapHistory(user));
}

void RestApi::activeAssetDataAsync(const std::string& user, const std::string& coin)
{
    impl_->signAndSend(RestEndpointType::ActiveAssetData, InfoRequestBuilder::activeAssetData(user, coin));
}

void RestApi::subAccountsAsync(const std::string& user)
{
    impl_->signAndSend(RestEndpointType::SubAccounts, InfoRequestBuilder::subAccounts(user));
}

void RestApi::userFeesAsync(const std::string& user)
{
    impl_->signAndSend(RestEndpointType::UserFees, InfoRequestBuilder::userFees(user));
}

void RestApi::maxBuilderFeeAsync(const std::string& user, const std::string& builder)
{
    impl_->signAndSend(RestEndpointType::MaxBuilderFee, InfoRequestBuilder::maxBuilderFee(user, builder));
}

void RestApi::approvedBuildersAsync(const std::string& user)
{
    impl_->signAndSend(RestEndpointType::ApprovedBuilders, InfoRequestBuilder::approvedBuilders(user));
}

void RestApi::vaultDetailsAsync(const std::string& vaultAddress, const std::optional<std::string>& user)
{
    impl_->signAndSend(RestEndpointType::VaultDetails, InfoRequestBuilder::vaultDetails(vaultAddress, user));
}

void RestApi::userVaultEquitiesAsync(const std::string& user)
{
    impl_->signAndSend(RestEndpointType::UserVaultEquities, InfoRequestBuilder::userVaultEquities(user));
}

void RestApi::portfolioAsync(const std::string& user)
{
    impl_->signAndSend(RestEndpointType::Portfolio, InfoRequestBuilder::portfolio(user));
}

void RestApi::referralAsync(const std::string& user)
{
    impl_->signAndSend(RestEndpointType::Referral, InfoRequestBuilder::referral(user));
}

void RestApi::userRoleAsync(const std::string& user)
{
    impl_->signAndSend(RestEndpointType::UserRole, InfoRequestBuilder::userRole(user));
}

void RestApi::borrowLendUserStateAsync(const std::string& user)
{
    impl_->signAndSend(RestEndpointType::BorrowLendUserState, InfoRequestBuilder::borrowLendUserState(user));
}

void RestApi::borrowLendReserveStateAsync(int token)
{
    impl_->signAndSend(RestEndpointType::BorrowLendReserveState, InfoRequestBuilder::borrowLendReserveState(token));
}

void RestApi::allBorrowLendReserveStatesAsync()
{
    impl_->signAndSend(RestEndpointType::AllBorrowLendReserveStates, InfoRequestBuilder::allBorrowLendReserveStates());
}

void RestApi::userBorrowLendInterestAsync(const std::string& user,
                                          uint64_t startTime,
                                          const std::optional<uint64_t>& endTime)
{
    impl_->signAndSend(RestEndpointType::UserBorrowLendInterest,
                       InfoRequestBuilder::userBorrowLendInterest(user, startTime, endTime));
}

void RestApi::liquidatableAsync()
{
    impl_->signAndSend(RestEndpointType::Liquidatable, InfoRequestBuilder::liquidatable());
}

void RestApi::userDexAbstractionStateAsync(const std::string& user)
{
    impl_->signAndSend(RestEndpointType::UserDexAbstractionState, InfoRequestBuilder::userDexAbstractionState(user));
}

void RestApi::userAbstractionAsync(const std::string& user)
{
    impl_->signAndSend(RestEndpointType::UserAbstraction, InfoRequestBuilder::userAbstraction(user));
}

void RestApi::exchangeStatusAsync()
{
    impl_->signAndSend(RestEndpointType::ExchangeStatus, InfoRequestBuilder::exchangeStatus());
}

void RestApi::placeOrderAsync(const std::vector<OrderRequest>& orders,
                               Grouping grouping,
                               const std::optional<Builder>& builder,
                               const std::optional<std::string>& vaultAddress)
{
    impl_->signAndSend(RestEndpointType::PlaceOrder,
                       impl_->exchangeRequestBuilder.placeOrder(orders, grouping, builder),
                       vaultAddress);
}

void RestApi::cancelOrderAsync(const std::vector<CancelRequest>& cancels,
                                const std::optional<std::string>& vaultAddress, bool fast)
{
    impl_->signAndSend(RestEndpointType::CancelOrder,
                       impl_->exchangeRequestBuilder.cancelOrder(cancels, fast),
                       vaultAddress);
}

void RestApi::cancelOrderByCloidAsync(const std::vector<CancelByCloidRequest>& cancels,
                                       const std::optional<std::string>& vaultAddress, bool fast)
{
    impl_->signAndSend(RestEndpointType::CancelOrderByCloid,
                       impl_->exchangeRequestBuilder.cancelOrderByCloid(cancels, fast),
                       vaultAddress);
}

void RestApi::scheduleCancelAsync(const std::optional<uint64_t>& time,
                                   const std::optional<std::string>& vaultAddress)
{
    impl_->signAndSend(RestEndpointType::ScheduleCancel,
                       impl_->exchangeRequestBuilder.scheduleCancel(time),
                       vaultAddress);
}

void RestApi::modifyOrderAsync(const ModifyRequest& modify,
                                const std::optional<std::string>& vaultAddress)
{
    impl_->signAndSend(RestEndpointType::ModifyOrder,
                       impl_->exchangeRequestBuilder.modifyOrder(modify),
                       vaultAddress);
}

void RestApi::batchModifyOrderAsync(const std::vector<ModifyRequest>& modifies,
                                     const std::optional<std::string>& vaultAddress)
{
    impl_->signAndSend(RestEndpointType::BatchModifyOrder,
                       impl_->exchangeRequestBuilder.batchModifyOrder(modifies),
                       vaultAddress);
}

void RestApi::updateLeverageAsync(const UpdateLeverageRequest& request,
                                   const std::optional<std::string>& vaultAddress)
{
    impl_->signAndSend(RestEndpointType::UpdateLeverage,
                       impl_->exchangeRequestBuilder.updateLeverage(request),
                       vaultAddress);
}

void RestApi::updateIsolatedMarginAsync(const UpdateIsolatedMarginRequest& request,
                                         const std::optional<std::string>& vaultAddress)
{
    impl_->signAndSend(RestEndpointType::UpdateIsolatedMargin,
                       impl_->exchangeRequestBuilder.updateIsolatedMargin(request),
                       vaultAddress);
}

void RestApi::approveAgentAsync(const ApproveAgentRequest& request)
{
    impl_->signAndSend(RestEndpointType::ApproveAgent,
                       impl_->exchangeRequestBuilder.approveAgent(request));
}

void RestApi::agentSetAbstractionAsync(UserAbstractionMode abstraction,
                                        const std::optional<std::string>& vaultAddress)
{
    impl_->signAndSend(RestEndpointType::AgentSetAbstraction,
                       impl_->exchangeRequestBuilder.agentSetAbstraction(abstraction),
                       vaultAddress);
}

void RestApi::twapOrderAsync(const TwapOrderRequest& request,
                              const std::optional<std::string>& vaultAddress)
{
    impl_->signAndSend(RestEndpointType::TwapOrder,
                       impl_->exchangeRequestBuilder.twapOrder(request),
                       vaultAddress);
}

void RestApi::twapCancelAsync(const TwapCancelRequest& request,
                               const std::optional<std::string>& vaultAddress)
{
    impl_->signAndSend(RestEndpointType::TwapCancel,
                       impl_->exchangeRequestBuilder.twapCancel(request),
                       vaultAddress);
}

void RestApi::vaultTransferAsync(const VaultTransferRequest& request)
{
    impl_->signAndSend(RestEndpointType::VaultTransfer,
                       impl_->exchangeRequestBuilder.vaultTransfer(request));
}

void RestApi::hip3LiquidatorTransferAsync(const Hip3LiquidatorTransferRequest& request)
{
    impl_->signAndSend(RestEndpointType::Hip3LiquidatorTransfer,
                       impl_->exchangeRequestBuilder.hip3LiquidatorTransfer(request));
}

void RestApi::createSubAccountAsync(const CreateSubAccountRequest& request)
{
    impl_->signAndSend(RestEndpointType::CreateSubAccount,
                       impl_->exchangeRequestBuilder.createSubAccount(request));
}

void RestApi::subAccountTransferAsync(const SubAccountTransferRequest& request)
{
    impl_->signAndSend(RestEndpointType::SubAccountTransfer,
                       impl_->exchangeRequestBuilder.subAccountTransfer(request));
}

void RestApi::createVaultAsync(const CreateVaultRequest& request)
{
    impl_->signAndSend(RestEndpointType::CreateVault,
                       impl_->exchangeRequestBuilder.createVault(request));
}

void RestApi::borrowLendAsync(const BorrowLendRequest& request)
{
    impl_->signAndSend(RestEndpointType::BorrowLend,
                       impl_->exchangeRequestBuilder.borrowLend(request));
}

void RestApi::spotDeployRegisterToken2Async(const SpotDeployRegisterToken2Request& request)
{
    impl_->signAndSend(RestEndpointType::SpotDeployRegisterToken2,
                       impl_->exchangeRequestBuilder.spotDeployRegisterToken2(request));
}

void RestApi::spotDeployUserGenesisAsync(const SpotDeployUserGenesisRequest& request)
{
    impl_->signAndSend(RestEndpointType::SpotDeployUserGenesis,
                       impl_->exchangeRequestBuilder.spotDeployUserGenesis(request));
}

void RestApi::spotDeployGenesisAsync(const SpotDeployGenesisRequest& request)
{
    impl_->signAndSend(RestEndpointType::SpotDeployGenesis,
                       impl_->exchangeRequestBuilder.spotDeployGenesis(request));
}

void RestApi::spotDeployRegisterSpotAsync(const SpotDeployRegisterSpotRequest& request)
{
    impl_->signAndSend(RestEndpointType::SpotDeployRegisterSpot,
                       impl_->exchangeRequestBuilder.spotDeployRegisterSpot(request));
}

void RestApi::spotDeployRegisterHyperliquidityAsync(const SpotDeployRegisterHyperliquidityRequest& request)
{
    impl_->signAndSend(RestEndpointType::SpotDeployRegisterHyperliquidity,
                       impl_->exchangeRequestBuilder.spotDeployRegisterHyperliquidity(request));
}

void RestApi::perpDeployRegisterAsset2Async(const PerpDeployRegisterAsset2Request& request)
{
    impl_->signAndSend(RestEndpointType::PerpDeployRegisterAsset2,
                       impl_->exchangeRequestBuilder.perpDeployRegisterAsset2(request));
}

void RestApi::usdClassTransferAsync(const UsdClassTransferRequest& request)
{
    impl_->signAndSend(RestEndpointType::UsdClassTransfer,
                       impl_->exchangeRequestBuilder.usdClassTransfer(request));
}

void RestApi::sendAssetAsync(const SendAssetRequest& request)
{
    impl_->signAndSend(RestEndpointType::SendAsset,
                       impl_->exchangeRequestBuilder.sendAsset(request));
}

void RestApi::usdSendAsync(const UsdSendRequest& request)
{
    impl_->signAndSend(RestEndpointType::UsdSend,
                       impl_->exchangeRequestBuilder.usdSend(request));
}

void RestApi::spotSendAsync(const SpotSendRequest& request)
{
    impl_->signAndSend(RestEndpointType::SpotSend,
                       impl_->exchangeRequestBuilder.spotSend(request));
}

void RestApi::withdraw3Async(const Withdraw3Request& request)
{
    impl_->signAndSend(RestEndpointType::Withdraw3,
                       impl_->exchangeRequestBuilder.withdraw3(request));
}

void RestApi::approveBuilderFeeAsync(const ApproveBuilderFeeRequest& request)
{
    impl_->signAndSend(RestEndpointType::ApproveBuilderFee,
                       impl_->exchangeRequestBuilder.approveBuilderFee(request));
}

void RestApi::userSetAbstractionAsync(const UserSetAbstractionRequest& request)
{
    impl_->signAndSend(RestEndpointType::UserSetAbstraction,
                       impl_->exchangeRequestBuilder.userSetAbstraction(request));
}

void RestApi::setReferrerAsync(const SetReferrerRequest& request)
{
    impl_->signAndSend(RestEndpointType::SetReferrer,
                       impl_->exchangeRequestBuilder.setReferrer(request));
}

void RestApi::cDepositAsync(uint64_t wei)
{
    impl_->signAndSend(RestEndpointType::CDeposit, impl_->exchangeRequestBuilder.cDeposit(wei));
}

void RestApi::cWithdrawAsync(uint64_t wei)
{
    impl_->signAndSend(RestEndpointType::CWithdraw, impl_->exchangeRequestBuilder.cWithdraw(wei));
}

void RestApi::tokenDelegateAsync(const TokenDelegateRequest& request)
{
    impl_->signAndSend(RestEndpointType::TokenDelegate, impl_->exchangeRequestBuilder.tokenDelegate(request));
}

void RestApi::delegationsAsync(const std::string& user)
{
    impl_->signAndSend(RestEndpointType::Delegations, InfoRequestBuilder::delegations(user));
}

void RestApi::delegatorSummaryAsync(const std::string& user)
{
    impl_->signAndSend(RestEndpointType::DelegatorSummary, InfoRequestBuilder::delegatorSummary(user));
}

void RestApi::delegatorHistoryAsync(const std::string& user)
{
    impl_->signAndSend(RestEndpointType::DelegatorHistory, InfoRequestBuilder::delegatorHistory(user));
}

void RestApi::delegatorRewardsAsync(const std::string& user)
{
    impl_->signAndSend(RestEndpointType::DelegatorRewards, InfoRequestBuilder::delegatorRewards(user));
}

void RestApi::sendToEvmWithDataAsync(const SendToEvmWithDataRequest& request)
{
    impl_->signAndSend(RestEndpointType::SendToEvmWithData,
                       impl_->exchangeRequestBuilder.sendToEvmWithData(request));
}

void RestApi::userDexAbstractionAsync(const UserDexAbstractionRequest& request)
{
    impl_->signAndSend(RestEndpointType::UserDexAbstraction,
                       impl_->exchangeRequestBuilder.userDexAbstraction(request));
}

void RestApi::userPortfolioMarginAsync(const UserPortfolioMarginRequest& request)
{
    impl_->signAndSend(RestEndpointType::UserPortfolioMargin,
                       impl_->exchangeRequestBuilder.userPortfolioMargin(request));
}

void RestApi::agentSendAssetAsync(const AgentSendAssetRequest& request,
                                   const std::optional<std::string>& vaultAddress)
{
    impl_->signAndSend(RestEndpointType::AgentSendAsset,
                       impl_->exchangeRequestBuilder.agentSendAsset(request),
                       vaultAddress);
}

void RestApi::reserveRequestWeightAsync(const ReserveRequestWeightRequest& request,
                                         const std::optional<std::string>& vaultAddress)
{
    impl_->signAndSend(RestEndpointType::ReserveRequestWeight,
                       impl_->exchangeRequestBuilder.reserveRequestWeight(request),
                       vaultAddress);
}

void RestApi::noopAsync(const std::optional<std::string>& vaultAddress)
{
    impl_->signAndSend(RestEndpointType::Noop,
                       impl_->exchangeRequestBuilder.noop(),
                       vaultAddress);
}

}
