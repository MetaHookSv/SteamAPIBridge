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
// The handles and events of one client-to-server connection through an IP listener.
struct Scenario
{
    Events   client{}, server{};
    uint32_t listen{}, out{}, in{}, group{};
    // A client socket pair that survives the server shutdown, but not the host restart.
    uint32_t pair{};
    // Leases each side keeps after Exchange; they outlive the session shutdowns below.
    uint64_t clientLease{}, serverLease{};
};
void StartSessions(const char* runtime, Scenario& s)
{
    uint32_t group{};
    assert(SB_UNAVAILABLE == SteamBridge_SNSCreatePollGroup(Client, &group));
    assert(SB_OK == SteamBridge_HostInit(runtime, 1));
    assert(SB_UNAVAILABLE == SteamBridge_SNSCreatePollGroup(Server, &group));
    assert(SB_OK == SteamBridge_ServerInit(0, 27015, 27016, SB_SERVER_MODE_SECURE, "1"));
    assert(SB_OK == SteamBridge_SNSSetCallback(Client, Record, &s.client));
    assert(SB_OK == SteamBridge_SNSSetCallback(Server, Record, &s.server));
}
// The client connects, the server adopts the incoming connection from its Connecting event,
// accepts it and adds it to a poll group.
void Connect(Scenario& s, const SteamBridgeSNSAddress& ip)
{
    assert(SB_OK == SteamBridge_SNSCreateListenSocketIP(Server, &ip, &s.listen));
    SteamBridgeSNSAddress local{};
    assert(SB_OK == SteamBridge_SNSGetListenSocketAddress(Server, s.listen, &local));
    CheckAddress(ip, local);
    uint32_t serverOut{};
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSConnectByIPAddress(Server, &ip, &serverOut));
    assert(SB_OK == SteamBridge_SNSConnectByIPAddress(Client, &ip, &s.out));

    SteamBridge_HostRunCallbacks();
    assert(1 == s.client.count && 0 == s.server.count && Client == s.client.last.gameServer && s.out == s.client.last.connection);
    SteamBridge_ServerRunCallbacks();
    const auto& arrival = s.server.last;
    assert(1 == s.server.count && Server == arrival.gameServer && s.listen == arrival.info.listenSocket);
    assert(k_ESteamNetworkingConnectionState_None == arrival.oldState && k_ESteamNetworkingConnectionState_Connecting == arrival.info.state);
    CheckAddress(ip, arrival.info.peer);
    s.in = arrival.connection;
    assert(0 != s.in && s.out != s.in);

    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSAcceptConnection(Client, s.in));
    assert(SB_OK == SteamBridge_SNSAcceptConnection(Server, s.in));
    assert(SB_OK == SteamBridge_SNSCreatePollGroup(Server, &s.group));
    assert(SB_OK == SteamBridge_SNSSetConnectionPollGroup(Server, s.in, s.group));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSSetConnectionPollGroup(Client, s.out, s.group));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSDestroyPollGroup(2, s.group));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSCloseConnection(Server, SB_SNS_INVALID_HANDLE, 0, nullptr, 0));
}
void CheckQueries(const Fixture& f, const Scenario& s, const SteamBridgeSNSAddress& ip)
{
    SteamBridgeSNSConnectionInfo info{};
    assert(SB_OK == SteamBridge_SNSGetConnectionInfo(Server, s.in, &info));
    assert(UINT64_C(76561198000000001) == info.peerSteamID && info.peerSteamID == s.server.last.info.peerSteamID);
    assert(s.listen == info.listenSocket && k_ESteamNetworkingConnectionState_Connected == info.state && 0 == info.endReason);
    CheckAddress(ip, info.peer);

    SteamBridgeSNSRealTimeStatus status{};
    assert(SB_OK == SteamBridge_SNSGetConnectionRealTimeStatus(Client, s.out, &status));
    assert(k_ESteamNetworkingConnectionState_Connected == status.state && 17 == status.ping);
    assert(0.5f == status.qualityLocal && 0.75f == status.qualityRemote && 9000 == status.sendRate);
    assert(3 == status.pendingUnreliable && 5 == status.pendingReliable && 7 == status.sentUnackedReliable && INT64_C(5000000000) == status.queueTime);

    CheckConfig(f, s.listen, s.in);

    int64_t userData{};
    assert(SB_OK == SteamBridge_SNSSetConnectionUserData(Client, s.out, UserData));
    assert(SB_OK == SteamBridge_SNSSetConnectionUserData(Server, s.in, UserData));
    assert(SB_OK == SteamBridge_SNSGetConnectionUserData(Server, s.in, &userData) && UserData == userData);
}
// Closing the listener forgets the connection accepted on it.
void CloseListener(const Scenario& s)
{
    SteamBridgeSNSConnectionInfo info{};
    assert(SB_OK == SteamBridge_SNSCloseListenSocket(Server, s.listen));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSGetConnectionInfo(Server, s.in, &info));
}
// The server sees the client's close reason, and its own handle stays valid.
void CloseFromClient(const Fixture& f, const Scenario& s)
{
    assert(SB_OK == SteamBridge_SNSCloseConnection(Client, s.out, 1001, "finished", 1));
    assert(f.forwarded()->snsLinger);
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSCloseConnection(Client, s.out, 0, nullptr, 0));
    SteamBridge_ServerRunCallbacks();
    assert(k_ESteamNetworkingConnectionState_ClosedByPeer == s.server.last.info.state && 1001 == s.server.last.info.endReason);
    assert(0 == std::strcmp("finished", s.server.last.info.debug));
    SteamBridgeSNSConnectionInfo info{};
    assert(SB_OK == SteamBridge_SNSGetConnectionInfo(Server, s.in, &info));
    assert(1001 == info.endReason && 0 == std::strcmp("finished", info.debug));
}
// Server shutdown releases the server's resources in order and leaves the client session
// working; host shutdown then collects the client's remaining leases.
void ShutdownSessions(const Fixture& f, Scenario& s, bool closedListener)
{
    uint32_t first{}, second{};
    assert(SB_OK == SteamBridge_SNSCreateSocketPair(Client, &first, &second));
    s.pair = first;
    SteamBridge_ServerShutdown();
    if (!closedListener)
    {
        assert(0 == f.forwarded()->connectionsAtListenerClose);
        assert(0 == f.forwarded()->listenersAtGroupDestroy);
    }
    assert(0 == f.forwarded()->handlesAtSNSUnregister);
    assert(1 == f.stat(MOCK_SNS_MESSAGES));
    assert(SB_OK == SteamBridge_SNSReleaseMessages(Server, &s.serverLease, 1));

    SteamBridgeSNSConnectionInfo info{};
    assert(SB_OK == SteamBridge_SNSGetConnectionInfo(Client, first, &info));
    assert(SB_UNAVAILABLE == SteamBridge_SNSGetConnectionInfo(Server, s.in, &info));
    Send(Client, first, {'x'}, k_nSteamNetworkingSend_Reliable, 1);
    SteamBridgeSNSMessage pairMessage{};
    int32_t               count{};
    assert(SB_OK == SteamBridge_SNSReceiveMessagesOnConnection(Client, second, &pairMessage, 1, &count));
    assert(1 == count && second == pairMessage.connection && 1 == pairMessage.bytes);
    assert('x' == *static_cast<const char*>(pairMessage.data));

    // pairMessage and the client's Exchange lease are still outstanding.
    SteamBridge_HostShutdown();
    assert(0 == f.stat(MOCK_SNS_HANDLES) && 0 == f.stat(MOCK_SNS_MESSAGES) && 0 == f.stat(MOCK_HOST_CALLBACKS));
    assert(0 == f.stat(MOCK_HOST_QUEUED));
}
// After a restart, handles of the previous session stay invalid, its leases can still be
// released harmlessly, and the previous callbacks are no longer called.
void Restart(const Fixture& f, const char* runtime, Scenario& s, const SteamBridgeSNSAddress& ip)
{
    assert(SB_OK == SteamBridge_HostInit(runtime, 1));
    uint32_t first{}, second{};
    assert(SB_OK == SteamBridge_SNSCreateSocketPair(Client, &first, &second));
    SteamBridgeSNSConnectionInfo info{};
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSGetConnectionInfo(Client, s.pair, &info));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSGetConnectionInfo(Client, s.out, &info));
    assert(SB_OK == SteamBridge_SNSReleaseMessages(Client, &s.clientLease, 1));
    uint32_t group{};
    assert(SB_OK == SteamBridge_SNSCreatePollGroup(Client, &group));
    assert(SB_OK == SteamBridge_SNSDestroyPollGroup(Client, group));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSDestroyPollGroup(Client, group));

    const auto clientEvents = s.client.count, serverEvents = s.server.count;
    uint32_t   listen{}, out{};
    assert(SB_OK == SteamBridge_ServerInit(0, 27015, 27016, SB_SERVER_MODE_SECURE, "1"));
    assert(SB_OK == SteamBridge_SNSCreateListenSocketIP(Server, &ip, &listen));
    assert(SB_OK == SteamBridge_SNSConnectByIPAddress(Client, &ip, &out));
    SteamBridge_HostRunCallbacks();
    SteamBridge_ServerRunCallbacks();
    assert(clientEvents == s.client.count && serverEvents == s.server.count);
    SteamBridge_HostShutdown();
    assert(0 == f.stat(MOCK_SNS_HANDLES) && 0 == f.stat(MOCK_SNS_MESSAGES) && 0 == f.stat(MOCK_HOST_CALLBACKS));
}
void Run(const Fixture& f, const char* runtime, const SteamBridgeSNSAddress& ip, bool closeListener)
{
    Scenario s;
    StartSessions(runtime, s);
    Connect(s, ip);
    CheckQueries(f, s, ip);
    Exchange(f, s.out, s.in, s.group, s.clientLease, s.serverLease);
    if (closeListener) CloseListener(s);
    else
        CloseFromClient(f, s);
    ShutdownSessions(f, s, closeListener);
    Restart(f, runtime, s, ip);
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
