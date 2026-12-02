#include "MockHost.h"
#include "Platform.h"
#include <SteamAPIBridge.h>
#include <steam/steam_api.h>
#include <cassert>
#include <cstring>
#include <vector>

namespace
{
constexpr uint32_t Client = 0, Server = 1;
constexpr int64_t  UserData = INT64_C(0x123456789);
using StatFn                = int(S_CALLTYPE*)(int);
using ForwardedFn           = const MockHostForwardedData*(S_CALLTYPE*)();
using SendResultFn          = void(S_CALLTYPE*)(int);
struct Fixture
{
    StatFn       stat;
    ForwardedFn  forwarded;
    SendResultFn sendResult;
};
struct Events
{
    SteamBridgeSNSEvent last{};
    unsigned            count{};
};
void STEAMBRIDGE_CALL Record(void* user, const SteamBridgeSNSEvent* event)
{
    auto& events = *static_cast<Events*>(user);
    events.last  = *event;
    ++events.count;
}
void CheckAddress(const SteamBridgeSNSAddress& expected, const SteamBridgeSNSAddress& actual)
{
    assert(0 == std::memcmp(expected.ipv6, actual.ipv6, sizeof(expected.ipv6)));
    assert(expected.port == actual.port);
}
void CheckConfig(const Fixture& f, uint32_t listen, uint32_t connection)
{
    for (int key : {SB_SNS_CONFIG_SEND_BUFFER_SIZE, SB_SNS_CONFIG_RECV_BUFFER_SIZE,
                    SB_SNS_CONFIG_RECV_BUFFER_MESSAGES, SB_SNS_CONFIG_RECV_MAX_MESSAGE_SIZE,
                    SB_SNS_CONFIG_SEND_RATE_MIN, SB_SNS_CONFIG_SEND_RATE_MAX, SB_SNS_CONFIG_TIMEOUT_INITIAL,
                    SB_SNS_CONFIG_TIMEOUT_CONNECTED, SB_SNS_CONFIG_NAGLE_TIME})
    {
        for (uint32_t scope : {SB_SNS_SCOPE_CONNECTION, SB_SNS_SCOPE_LISTEN_SOCKET})
        {
            uint32_t handle = scope == SB_SNS_SCOPE_CONNECTION ? connection : listen;
            assert(SB_OK == SteamBridge_SNSSetConfigValue(Server, scope, handle, key, 4096));
            assert(key == f.forwarded()->snsKey && int(scope) == f.forwarded()->snsScope && 4096 == f.forwarded()->snsValue);
        }
    }
    for (auto key : {k_ESteamNetworkingConfig_IP_AllowWithoutAuth, k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged, k_ESteamNetworkingConfig_FakePacketLoss_Send})
        assert(SB_INVALID_ARGUMENT == SteamBridge_SNSSetConfigValue(Server, SB_SNS_SCOPE_CONNECTION, connection, key, 1));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSSetConfigValue(Server, k_ESteamNetworkingConfig_Global, connection, SB_SNS_CONFIG_SEND_RATE_MIN, 1));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSSetConfigValue(Server, SB_SNS_SCOPE_LISTEN_SOCKET, connection, SB_SNS_CONFIG_SEND_RATE_MIN, 1));
}
void Send(uint32_t role, uint32_t connection, const std::vector<char>& data, int flags, int64_t expected)
{
    int32_t result{};
    int64_t number{};
    assert(SB_OK == SteamBridge_SNSSendMessageToConnection(role, connection, data.data(), uint32_t(data.size()), flags, &result, &number));
    assert(k_EResultOK == result && expected == number);
}
void Exchange(const Fixture& f, uint32_t out, uint32_t in, uint32_t group, uint64_t& clientLease, uint64_t& serverLease)
{
    std::vector<char> data(128 * 1024, 's');
    data.back() = '!';
    for (auto error : {k_EResultLimitExceeded, k_EResultInvalidState})
    {
        f.sendResult(error);
        int32_t result{};
        int64_t number{};
        assert(SB_FAILED == SteamBridge_SNSSendMessageToConnection(Client, out, data.data(), 1, 0, &result, &number));
        assert(error == result);
    }
    f.sendResult(k_EResultOK);
    int reliable   = k_nSteamNetworkingSend_ReliableNoNagle;
    int unreliable = k_nSteamNetworkingSend_UnreliableNoDelay;
    Send(Client, out, data, reliable, 1);
    assert(reliable == f.forwarded()->snsFlags);
    Send(Client, out, data, unreliable, 2);
    assert(unreliable == f.forwarded()->snsFlags);
    Send(Server, in, data, unreliable, 1);
    Send(Server, in, data, reliable, 2);
    SteamBridgeSNSMessage batch[2]{};
    int32_t               count{};
    for (auto role : {Server, Client})
    {
        auto status = role == Server ? SteamBridge_SNSReceiveMessagesOnPollGroup(role, group, batch, 2, &count) :
                                       SteamBridge_SNSReceiveMessagesOnConnection(role, out, batch, 2, &count);
        assert(SB_OK == status && 2 == count);
        for (int i = 0; i < count; ++i)
        {
            const auto& msg        = batch[i];
            bool        isReliable = (role == Server) == (i == 0);
            assert((isReliable ? k_nSteamNetworkingSend_Reliable : 0) == msg.flags);
            assert((role == Server ? in : out) == msg.connection && UserData == msg.userData);
            assert(i + 1 == msg.messageNumber && data.size() == msg.bytes);
            assert(0 == std::memcmp(data.data(), msg.data, msg.bytes));
        }
        assert(SB_INVALID_ARGUMENT == SteamBridge_SNSReleaseMessages(1 - role, &batch[0].lease, 1));
        assert(SB_OK == SteamBridge_SNSReleaseMessages(role, &batch[0].lease, 1));
        assert(SB_OK == SteamBridge_SNSReleaseMessages(role, &batch[0].lease, 1));
        (role == Server ? serverLease : clientLease) = batch[1].lease;
    }
    assert(2 == f.stat(MOCK_SNS_MESSAGES));
}
void Run(const Fixture& f, const char* runtime, SteamBridgeSNSAddress ip, bool closeListener)
{
    uint32_t listen{}, out{}, group{}, extra{};
    assert(SB_UNAVAILABLE == SteamBridge_SNSCreatePollGroup(Client, &extra));
    assert(SB_OK == SteamBridge_HostInit(runtime, 1));
    assert(SB_UNAVAILABLE == SteamBridge_SNSCreatePollGroup(Server, &extra));
    assert(SB_OK == SteamBridge_ServerInit(0, 27015, 27016, SB_SERVER_MODE_SECURE, "1"));
    Events client{}, server{};
    assert(SB_OK == SteamBridge_SNSSetCallback(Client, Record, &client));
    assert(SB_OK == SteamBridge_SNSSetCallback(Server, Record, &server));
    assert(SB_OK == SteamBridge_SNSCreateListenSocketIP(Server, &ip, &listen));
    SteamBridgeSNSAddress local{};
    assert(SB_OK == SteamBridge_SNSGetListenSocketAddress(Server, listen, &local));
    CheckAddress(ip, local);
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSConnectByIPAddress(Server, &ip, &extra));
    assert(SB_OK == SteamBridge_SNSConnectByIPAddress(Client, &ip, &out));
    SteamBridge_HostRunCallbacks();
    assert(1 == client.count && 0 == server.count && Client == client.last.gameServer && out == client.last.connection);
    SteamBridge_ServerRunCallbacks();
    assert(1 == server.count && Server == server.last.gameServer && listen == server.last.info.listen);
    assert(k_ESteamNetworkingConnectionState_None == server.last.oldState && k_ESteamNetworkingConnectionState_Connecting == server.last.info.state);
    CheckAddress(ip, server.last.info.peer);
    uint32_t in = server.last.connection;
    assert(0 != in && out != in);
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSAcceptConnection(Client, in));
    assert(SB_OK == SteamBridge_SNSAcceptConnection(Server, in));
    assert(SB_OK == SteamBridge_SNSCreatePollGroup(Server, &group));
    assert(SB_OK == SteamBridge_SNSSetConnectionPollGroup(Server, in, group));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSSetConnectionPollGroup(Client, out, group));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSDestroyPollGroup(2, group));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSCloseConnection(Server, 0, 0, nullptr, 0));
    SteamBridgeSNSConnectionInfo info{};
    assert(SB_OK == SteamBridge_SNSGetConnectionInfo(Server, in, &info));
    assert(UINT64_C(76561198000000001) == info.peerSteamID && info.peerSteamID == server.last.info.peerSteamID);
    assert(listen == info.listen && k_ESteamNetworkingConnectionState_Connected == info.state && 0 == info.endReason);
    CheckAddress(ip, info.peer);
    SteamBridgeSNSRealTimeStatus status{};
    assert(SB_OK == SteamBridge_SNSGetConnectionRealTimeStatus(Client, out, &status));
    assert(k_ESteamNetworkingConnectionState_Connected == status.state && 17 == status.ping);
    assert(0.5f == status.qualityLocal && 0.75f == status.qualityRemote && 9000 == status.sendRate);
    assert(3 == status.pendingUnreliable && 5 == status.pendingReliable && 7 == status.sentUnackedReliable && INT64_C(5000000000) == status.queueTime);
    CheckConfig(f, listen, in);
    int64_t userData{};
    assert(SB_OK == SteamBridge_SNSSetConnectionUserData(Client, out, UserData));
    assert(SB_OK == SteamBridge_SNSSetConnectionUserData(Server, in, UserData));
    assert(SB_OK == SteamBridge_SNSGetConnectionUserData(Server, in, &userData) && UserData == userData);
    uint64_t clientLease{}, serverLease{};
    Exchange(f, out, in, group, clientLease, serverLease);
    if (closeListener)
    {
        assert(SB_OK == SteamBridge_SNSCloseListenSocket(Server, listen));
        assert(SB_INVALID_ARGUMENT == SteamBridge_SNSGetConnectionInfo(Server, in, &info));
    }
    else
    {
        assert(SB_OK == SteamBridge_SNSCloseConnection(Client, out, 1001, "finished", 1));
        assert(f.forwarded()->snsLinger);
        assert(SB_INVALID_ARGUMENT == SteamBridge_SNSCloseConnection(Client, out, 0, nullptr, 0));
        SteamBridge_ServerRunCallbacks();
        assert(k_ESteamNetworkingConnectionState_ClosedByPeer == server.last.info.state && 1001 == server.last.info.endReason);
        assert(0 == std::strcmp("finished", server.last.info.debug));
        assert(SB_OK == SteamBridge_SNSGetConnectionInfo(Server, in, &info));
        assert(1001 == info.endReason && 0 == std::strcmp("finished", info.debug));
    }
    uint32_t first{}, second{};
    assert(SB_OK == SteamBridge_SNSCreateSocketPair(Client, &first, &second));
    SteamBridge_ServerShutdown();
    if (!closeListener)
    {
        assert(0 == f.forwarded()->connectionsAtListenerClose);
        assert(0 == f.forwarded()->listenersAtGroupDestroy);
    }
    assert(0 == f.forwarded()->handlesAtSNSUnregister);
    assert(1 == f.stat(MOCK_SNS_MESSAGES));
    assert(SB_OK == SteamBridge_SNSReleaseMessages(Server, &serverLease, 1));
    assert(SB_OK == SteamBridge_SNSGetConnectionInfo(Client, first, &info));
    assert(SB_UNAVAILABLE == SteamBridge_SNSGetConnectionInfo(Server, in, &info));
    Send(Client, first, {'x'}, k_nSteamNetworkingSend_Reliable, 1);
    SteamBridgeSNSMessage pairMessage{};
    int32_t               count{};
    assert(SB_OK == SteamBridge_SNSReceiveMessagesOnConnection(Client, second, &pairMessage, 1, &count));
    assert(1 == count && second == pairMessage.connection && 1 == pairMessage.bytes);
    assert('x' == *static_cast<const char*>(pairMessage.data));
    // The remaining two client leases are collected by host shutdown.
    SteamBridge_HostShutdown();
    assert(0 == f.stat(MOCK_SNS_HANDLES) && 0 == f.stat(MOCK_SNS_MESSAGES) && 0 == f.stat(MOCK_HOST_CALLBACKS));
    assert(0 == f.stat(MOCK_HOST_QUEUED));
    assert(SB_OK == SteamBridge_HostInit(runtime, 1));
    const auto previousOut = out;
    assert(SB_OK == SteamBridge_SNSCreateSocketPair(Client, &out, &extra));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSGetConnectionInfo(Client, first, &info));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSGetConnectionInfo(Client, previousOut, &info));
    assert(SB_OK == SteamBridge_SNSReleaseMessages(Client, &clientLease, 1));
    assert(SB_OK == SteamBridge_SNSCreatePollGroup(Client, &group));
    assert(SB_OK == SteamBridge_SNSDestroyPollGroup(Client, group));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSDestroyPollGroup(Client, group));
    const auto previousClientEvents = client.count, previousServerEvents = server.count;
    assert(SB_OK == SteamBridge_ServerInit(0, 27015, 27016, SB_SERVER_MODE_SECURE, "1"));
    assert(SB_OK == SteamBridge_SNSCreateListenSocketIP(Server, &ip, &listen));
    assert(SB_OK == SteamBridge_SNSConnectByIPAddress(Client, &ip, &out));
    SteamBridge_HostRunCallbacks();
    SteamBridge_ServerRunCallbacks();
    assert(previousClientEvents == client.count && previousServerEvents == server.count);
    SteamBridge_HostShutdown();
    assert(0 == f.stat(MOCK_SNS_HANDLES) && 0 == f.stat(MOCK_SNS_MESSAGES) && 0 == f.stat(MOCK_HOST_CALLBACKS));
}
} // namespace
int main(int argc, char** argv)
{
    assert(2 == argc);
    auto module = platform::LoadRuntime(argv[1]);
    assert(module);
    Fixture f{platform::Resolve<StatFn>(module, "MockHostStat"), platform::Resolve<ForwardedFn>(module, "MockHostForwarded"),
              platform::Resolve<SendResultFn>(module, "MockHostSetSNSSendResult")};
    assert(f.stat && f.forwarded && f.sendResult);
    SteamBridgeSNSAddress ipv4{{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 192, 0, 2, 1}, 27015};
    SteamBridgeSNSAddress ipv6{{0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}, 27016};
    Run(f, argv[1], ipv4, false);
    Run(f, argv[1], ipv6, true);
    platform::UnloadRuntime(module);
}
