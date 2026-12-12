#include "MockHost.h"
#include "Platform.h"
#include <SteamAPIBridge.h>
#include <steam/steam_api.h>
#include <cassert>
#include <cstring>
#include <string>
#include <vector>

namespace
{
constexpr uint32_t Client = 0, Server = 1;
constexpr int64_t  UserData = INT64_C(0x123456789);
using StatFn                = int(S_CALLTYPE*)(int);
using ForwardedFn           = const MockHostForwardedData*(S_CALLTYPE*)();
using SendResultFn          = void(S_CALLTYPE*)(int);
using SetInterfacesFn       = void(S_CALLTYPE*)(int, int, int);
using SetAuthenticationFn   = void(S_CALLTYPE*)(int, int, const char*);
using ConfigReadFaultFn     = void(S_CALLTYPE*)(int);
struct Fixture
{
    StatFn              stat;
    ForwardedFn         forwarded;
    SendResultFn        sendResult;
    SetInterfacesFn     setInterfaces;
    SetAuthenticationFn setAuthentication;
    ConfigReadFaultFn   configReadFault;
};
constexpr uint64_t ServerCapabilities = SB_SNS_CAP_IP_LISTEN | SB_SNS_CAP_IPV6 | SB_SNS_CAP_REAL_TIME_STATUS | SB_SNS_CAP_TRANSPORT_AUTHENTICATION | SB_SNS_CAP_FAKE_NETWORK | SB_SNS_CAP_SESSION_TICKET;
constexpr uint64_t ClientCapabilities = ServerCapabilities | SB_SNS_CAP_IP_CONNECT;
constexpr uint32_t UnknownRole        = 2;
// Arguments of MockHostSetSNSInterfaces.
constexpr int Missing = 0, Present = 1;
// The ways Steam can fail a configuration read; each one is a runtime failure.
constexpr int ConfigReadFaults[] = {MOCK_SNS_CONFIG_READ_UNKNOWN_KEY, MOCK_SNS_CONFIG_READ_WRONG_TYPE, MOCK_SNS_CONFIG_READ_WRONG_SIZE};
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
void CheckForwardedConfig(const Fixture& f, int key, ESteamNetworkingConfigScope scope)
{
    assert(key == f.forwarded()->snsKey && int(scope) == f.forwarded()->snsScope && 4096 == f.forwarded()->snsValue);
}
void CheckConfig(const Fixture& f, SteamBridgeSNSListenSocketHandle listenSocket, SteamBridgeSNSConnectionHandle connection)
{
    for (int key : {SB_SNS_CONFIG_SEND_BUFFER_SIZE, SB_SNS_CONFIG_RECV_BUFFER_SIZE,
                    SB_SNS_CONFIG_RECV_BUFFER_MESSAGES, SB_SNS_CONFIG_RECV_MAX_MESSAGE_SIZE,
                    SB_SNS_CONFIG_SEND_RATE_MIN, SB_SNS_CONFIG_SEND_RATE_MAX, SB_SNS_CONFIG_TIMEOUT_INITIAL,
                    SB_SNS_CONFIG_TIMEOUT_CONNECTED, SB_SNS_CONFIG_NAGLE_TIME})
    {
        assert(SB_OK == SteamBridge_SNSSetConnectionConfigValue(connection, key, 4096));
        CheckForwardedConfig(f, key, k_ESteamNetworkingConfig_Connection);
        assert(SB_OK == SteamBridge_SNSSetListenSocketConfigValue(listenSocket, key, 4096));
        CheckForwardedConfig(f, key, k_ESteamNetworkingConfig_ListenSocket);
    }
    for (auto key : {k_ESteamNetworkingConfig_IP_AllowWithoutAuth, k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged, k_ESteamNetworkingConfig_FakePacketLoss_Send})
    {
        assert(SB_INVALID_ARGUMENT == SteamBridge_SNSSetConnectionConfigValue(connection, key, 1));
        assert(SB_INVALID_ARGUMENT == SteamBridge_SNSSetListenSocketConfigValue(listenSocket, key, 1));
    }
    // Each function takes only its own kind of handle.
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSSetListenSocketConfigValue(connection, SB_SNS_CONFIG_SEND_RATE_MIN, 1));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSSetConnectionConfigValue(listenSocket, SB_SNS_CONFIG_SEND_RATE_MIN, 1));
}
void CheckConnectionConfigValue(SteamBridgeSNSConnectionHandle connection, SteamBridgeSNSConfigKey key, SteamBridgeStatus expectedResult, int32_t expectedValue, uint32_t expectedInherited)
{
    int32_t  value     = -1;
    uint32_t inherited = 2;
    assert(expectedResult == SteamBridge_SNSGetConnectionConfigValue(connection, key, &value, &inherited));
    assert(expectedValue == value && expectedInherited == inherited);
}
// A connection reads back what it set itself; what it did not set it inherits, an incoming
// connection from its listen socket.
void CheckConfigReadback(const Fixture& f, SteamBridgeSNSListenSocketHandle listenSocket, SteamBridgeSNSConnectionHandle out, SteamBridgeSNSConnectionHandle in)
{
    constexpr int     key             = SB_SNS_CONFIG_SEND_RATE_MIN;
    constexpr int32_t ListenerValue   = 2048;
    constexpr int32_t ConnectionValue = 4096;
    CheckConnectionConfigValue(in, key, SB_OK, MOCK_SNS_DEFAULT_CONFIG_VALUE, 1);
    assert(SB_OK == SteamBridge_SNSSetListenSocketConfigValue(listenSocket, key, ListenerValue));
    CheckConnectionConfigValue(in, key, SB_OK, ListenerValue, 1);
    CheckConnectionConfigValue(out, key, SB_OK, MOCK_SNS_DEFAULT_CONFIG_VALUE, 1);
    assert(SB_OK == SteamBridge_SNSSetConnectionConfigValue(in, key, ConnectionValue));
    CheckConnectionConfigValue(in, key, SB_OK, ConnectionValue, 0);
    CheckConnectionConfigValue(in, SB_SNS_CONFIG_SEND_BUFFER_SIZE, SB_OK, MOCK_SNS_DEFAULT_CONFIG_VALUE, 1);

    // Keys outside the whitelist, other kinds of handles and missing outputs are refused.
    CheckConnectionConfigValue(in, k_ESteamNetworkingConfig_IP_AllowWithoutAuth, SB_INVALID_ARGUMENT, 0, 0);
    CheckConnectionConfigValue(in, SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LAG_SEND, SB_INVALID_ARGUMENT, 0, 0);
    CheckConnectionConfigValue(listenSocket, key, SB_INVALID_ARGUMENT, 0, 0);
    CheckConnectionConfigValue(SB_SNS_INVALID_HANDLE, key, SB_INVALID_ARGUMENT, 0, 0);
    int32_t  value{};
    uint32_t inherited{};
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSGetConnectionConfigValue(in, key, nullptr, &inherited));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSGetConnectionConfigValue(in, key, &value, nullptr));

    for (int fault : ConfigReadFaults)
    {
        f.configReadFault(fault);
        CheckConnectionConfigValue(in, key, SB_FAILED, 0, 0);
    }
    f.configReadFault(MOCK_SNS_CONFIG_READ_OK);
}
void Send(SteamBridgeSNSConnectionHandle connection, const std::vector<char>& data, int flags, int64_t expected)
{
    int32_t result{};
    int64_t number{};
    assert(SB_OK == SteamBridge_SNSSendMessageToConnection(connection, data.data(), uint32_t(data.size()), flags, &result, &number));
    assert(k_EResultOK == result && expected == number);
}
void Exchange(const Fixture& f, SteamBridgeSNSConnectionHandle out, SteamBridgeSNSConnectionHandle in, SteamBridgeSNSPollGroupHandle group, SteamBridgeSNSLease& clientLease, SteamBridgeSNSLease& serverLease)
{
    std::vector<char> data(128 * 1024, 's');
    data.back() = '!';
    for (auto error : {k_EResultLimitExceeded, k_EResultInvalidState})
    {
        f.sendResult(error);
        int32_t result{};
        int64_t number{};
        assert(SB_FAILED == SteamBridge_SNSSendMessageToConnection(out, data.data(), 1, 0, &result, &number));
        assert(error == result);
    }
    f.sendResult(k_EResultOK);
    int reliable   = k_nSteamNetworkingSend_ReliableNoNagle;
    int unreliable = k_nSteamNetworkingSend_UnreliableNoDelay;
    Send(out, data, reliable, 1);
    assert(reliable == f.forwarded()->snsFlags);
    Send(out, data, unreliable, 2);
    assert(unreliable == f.forwarded()->snsFlags);
    Send(in, data, unreliable, 1);
    Send(in, data, reliable, 2);
    SteamBridgeSNSMessage batch[2]{};
    int32_t               count{};
    for (auto role : {Server, Client})
    {
        auto status = role == Server ? SteamBridge_SNSReceiveMessagesOnPollGroup(group, batch, 2, &count) :
                                       SteamBridge_SNSReceiveMessagesOnConnection(out, batch, 2, &count);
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
        // A lease that was never issued fails the whole list, and nothing is released.
        const SteamBridgeSNSLease forged[] = {batch[0].lease, batch[1].lease + 2000, 0};
        assert(SB_INVALID_ARGUMENT == SteamBridge_SNSReleaseMessages(forged, 2));
        assert(SB_INVALID_ARGUMENT == SteamBridge_SNSReleaseMessages(forged + 2, 1));
        assert((role == Server ? 4 : 3) == f.stat(MOCK_SNS_MESSAGES));
        assert(SB_OK == SteamBridge_SNSReleaseMessages(&batch[0].lease, 1));
        assert(SB_OK == SteamBridge_SNSReleaseMessages(&batch[0].lease, 1));
        (role == Server ? serverLease : clientLease) = batch[1].lease;
    }
    assert(2 == f.stat(MOCK_SNS_MESSAGES));
}
// The handles and events of one client-to-server connection through an IP listener.
struct Scenario
{
    Events                           client{}, server{};
    SteamBridgeSNSListenSocketHandle listen{};
    SteamBridgeSNSConnectionHandle   out{}, in{};
    SteamBridgeSNSPollGroupHandle    group{};
    // A client socket pair that survives the server shutdown, but not the host restart.
    SteamBridgeSNSConnectionHandle pair{};
    // Leases each side keeps after Exchange; they outlive the session shutdowns below.
    SteamBridgeSNSLease clientLease{}, serverLease{};
};
template <class T> using GlobalConfigGetter = SteamBridgeStatus(STEAMBRIDGE_CALL*)(SteamBridgeSNSGlobalConfigKey, T*);
template <class T> void CheckGlobalConfigValue(GlobalConfigGetter<T> get, SteamBridgeSNSGlobalConfigKey key, SteamBridgeStatus expectedResult, T expectedValue)
{
    T value = T(-1);
    assert(expectedResult == get(key, &value) && expectedValue == value);
}
void CheckGlobalInt32(SteamBridgeSNSGlobalConfigKey key, SteamBridgeStatus expectedResult, int32_t expectedValue)
{
    CheckGlobalConfigValue(SteamBridge_SNSGetGlobalConfigValueInt32, key, expectedResult, expectedValue);
}
void CheckGlobalFloat(SteamBridgeSNSGlobalConfigKey key, SteamBridgeStatus expectedResult, float expectedValue)
{
    CheckGlobalConfigValue(SteamBridge_SNSGetGlobalConfigValueFloat, key, expectedResult, expectedValue);
}
// Every key gets a value of its own and is read back after all are set, so reading the wrong key
// shows.
void CheckGlobalConfig(const Fixture& f)
{
    const auto        global          = int(k_ESteamNetworkingConfig_Global);
    constexpr int32_t FirstInt32Value = 250;
    constexpr float   FirstFloatValue = 12.5f;
    const int         int32Keys[]     = {SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LAG_SEND, SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LAG_RECV, SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_REORDER_TIME,
                                         SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_DUP_TIME_MAX};
    const int         floatKeys[]     = {SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LOSS_SEND, SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LOSS_RECV, SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_REORDER_SEND,
                                         SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_REORDER_RECV, SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_DUP_SEND, SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_DUP_RECV,
                                         SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_SEND_AVG, SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_SEND_MAX, SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_SEND_PCT,
                                         SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_RECV_AVG, SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_RECV_MAX, SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_RECV_PCT};
    for (int i = 0; i < int(std::size(int32Keys)); ++i)
    {
        const int key = int32Keys[i];
        assert(SB_OK == SteamBridge_SNSSetGlobalConfigValueInt32(key, FirstInt32Value + i));
        assert(key == f.forwarded()->snsKey && global == f.forwarded()->snsScope && k_ESteamNetworkingConfig_Int32 == f.forwarded()->snsType);
        assert(FirstInt32Value + i == f.forwarded()->snsValue);
        assert(SB_INVALID_ARGUMENT == SteamBridge_SNSSetGlobalConfigValueFloat(key, 1.0f));
        CheckGlobalFloat(key, SB_INVALID_ARGUMENT, 0.0f);
    }
    for (int i = 0; i < int(std::size(floatKeys)); ++i)
    {
        const int key = floatKeys[i];
        assert(SB_OK == SteamBridge_SNSSetGlobalConfigValueFloat(key, FirstFloatValue + float(i)));
        assert(key == f.forwarded()->snsKey && global == f.forwarded()->snsScope && k_ESteamNetworkingConfig_Float == f.forwarded()->snsType);
        assert(FirstFloatValue + float(i) == f.forwarded()->snsFloatValue);
        assert(SB_INVALID_ARGUMENT == SteamBridge_SNSSetGlobalConfigValueInt32(key, 1));
        CheckGlobalInt32(key, SB_INVALID_ARGUMENT, 0);
    }
    for (int i = 0; i < int(std::size(int32Keys)); ++i)
        CheckGlobalInt32(int32Keys[i], SB_OK, FirstInt32Value + i);
    for (int i = 0; i < int(std::size(floatKeys)); ++i)
        CheckGlobalFloat(floatKeys[i], SB_OK, FirstFloatValue + float(i));
    // Connection settings are not global settings.
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSSetGlobalConfigValueInt32(SB_SNS_CONFIG_SEND_BUFFER_SIZE, 1));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSSetGlobalConfigValueFloat(SB_SNS_CONFIG_SEND_BUFFER_SIZE, 1.0f));
    CheckGlobalInt32(SB_SNS_CONFIG_SEND_BUFFER_SIZE, SB_INVALID_ARGUMENT, 0);
    CheckGlobalFloat(SB_SNS_CONFIG_SEND_BUFFER_SIZE, SB_INVALID_ARGUMENT, 0.0f);
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSGetGlobalConfigValueInt32(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LAG_SEND, nullptr));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSGetGlobalConfigValueFloat(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LOSS_SEND, nullptr));

    for (int fault : ConfigReadFaults)
    {
        f.configReadFault(fault);
        CheckGlobalInt32(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LAG_SEND, SB_FAILED, 0);
        CheckGlobalFloat(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LOSS_SEND, SB_FAILED, 0.0f);
    }
    f.configReadFault(MOCK_SNS_CONFIG_READ_OK);
}
void CheckDetailedStatus(const Scenario& s)
{
    const char expected[] = "Connection 'server in'\nPing: 17ms\n";
    assert(SB_OK == SteamBridge_SNSSetConnectionName(s.in, "server in"));
    uint32_t bytes{};
    assert(SB_OK == SteamBridge_SNSGetDetailedConnectionStatus(s.in, nullptr, 0, &bytes) && sizeof(expected) == bytes);
    char text[64];
    assert(SB_OK == SteamBridge_SNSGetDetailedConnectionStatus(s.in, text, 11, &bytes) && sizeof(expected) == bytes);
    assert(0 == std::strcmp("Connection", text));
    assert(SB_OK == SteamBridge_SNSGetDetailedConnectionStatus(s.in, text, sizeof(text), &bytes) && sizeof(expected) == bytes);
    assert(0 == std::strcmp(expected, text));

    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSSetConnectionName(s.in, nullptr));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSSetConnectionName(s.listen, "listener"));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSGetDetailedConnectionStatus(s.listen, text, sizeof(text), &bytes) && 0 == bytes && 0 == text[0]);
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSGetDetailedConnectionStatus(s.in, nullptr, 4, &bytes));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSGetDetailedConnectionStatus(s.in, text, sizeof(text), nullptr));
}
void CheckParsedAddress(const char* text, const SteamBridgeSNSAddress& expected, uint32_t expectedHasPort)
{
    SteamBridgeSNSAddress address{};
    uint32_t              hasPort = 2;
    assert(SB_OK == SteamBridge_SNSAddressFromString(text, &address, &hasPort));
    CheckAddress(expected, address);
    assert(expectedHasPort == hasPort);
}
// A refused text leaves both outputs zero.
void CheckRefusedAddress(const char* text)
{
    SteamBridgeSNSAddress address;
    std::memset(&address, 0xcc, sizeof(address));
    uint32_t hasPort = 2;
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSAddressFromString(text, &address, &hasPort));
    CheckAddress(SteamBridgeSNSAddress{}, address);
    assert(0 == hasPort);
}
SteamBridgeSNSAddress WithPort(SteamBridgeSNSAddress address, uint16_t port)
{
    address.port = port;
    return address;
}
// Parsing needs no session, so this runs before any starts.
void CheckAddressParsing()
{
    const SteamBridgeSNSAddress ipv4{{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 192, 0, 2, 1}, 0};
    const SteamBridgeSNSAddress ipv6{{0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}, 0};
    const SteamBridgeSNSAddress loopback{{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}, 0};
    CheckParsedAddress("192.0.2.1", ipv4, 0);
    CheckParsedAddress("192.0.2.1:27015", WithPort(ipv4, 27015), 1);
    CheckParsedAddress("192.0.2.1:0", ipv4, 1);
    CheckParsedAddress("192.0.2.1:65535", WithPort(ipv4, 65535), 1);
    CheckParsedAddress("0.0.0.0", {{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 0, 0, 0, 0}, 0}, 0);
    CheckParsedAddress("::ffff:192.0.2.1", ipv4, 0);
    CheckParsedAddress("[::FFFF:192.0.2.1]:27015", WithPort(ipv4, 27015), 1);
    CheckParsedAddress("2001:db8::1", ipv6, 0);
    CheckParsedAddress("2001:0DB8:0:0:0:0:0:1", ipv6, 0);
    CheckParsedAddress("[2001:db8::1]", ipv6, 0);
    CheckParsedAddress("[2001:db8::1]:27016", WithPort(ipv6, 27016), 1);
    CheckParsedAddress("::1", loopback, 0);
    CheckParsedAddress("[::]:1", WithPort(SteamBridgeSNSAddress{}, 1), 1);
    CheckParsedAddress("1::", {{0, 1}, 0}, 0);
    CheckParsedAddress("1:2:3:4:5:6:7::", {{0, 1, 0, 2, 0, 3, 0, 4, 0, 5, 0, 6, 0, 7, 0, 0}, 0}, 0);
    // A bare IPv6 address has no port: the last group is 443, not a port.
    CheckParsedAddress("2001:db8::1:443", {{0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0x04, 0x43}, 0}, 0);

    for (const char* text : {"", " 192.0.2.1", "192.0.2.1 ", "192.0.2", "192.0.2.1.5", "192.0.2.256", "192.0.2.01", "192.0.2.1:", "192.0.2.1:65536",
                             "192.0.2.1:-1", "192.0.2.1:+1", "192.0.2.1:270150", "192.0.2.1:27015:1", "localhost", "[192.0.2.1]:27015", "2001:db8::1:27015x",
                             "[2001:db8::1]:65536", "[2001:db8::1", "[2001:db8::1]27015", "[2001:db8::1]:", "[]", ":", ":::", ":1::", "1::2:", "1::2::3",
                             "1:2:3:4:5:6:7", "1:2:3:4:5:6:7:8:9", "1:2:3:4:5:6:7::8", "12345::", "g::", "fe80::1%eth0", "1.2.3.4::", "::1.2.3.4:5"})
        CheckRefusedAddress(text);
    CheckRefusedAddress(nullptr);
    SteamBridgeSNSAddress address{};
    uint32_t              hasPort{};
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSAddressFromString("192.0.2.1", nullptr, &hasPort));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSAddressFromString("192.0.2.1", &address, nullptr));
}
void CheckAddressText(const SteamBridgeSNSAddress& ip, const char* withPort, const char* withoutPort)
{
    char text[SB_SNS_ADDRESS_STRING_BYTES];
    assert(SB_OK == SteamBridge_SNSAddressToString(&ip, 1, text, sizeof(text)) && 0 == std::strcmp(withPort, text));
    assert(SB_OK == SteamBridge_SNSAddressToString(&ip, 0, text, sizeof(text)) && 0 == std::strcmp(withoutPort, text));
    // A buffer that could truncate an address is refused.
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSAddressToString(&ip, 1, text, sizeof(text) - 1));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSAddressToString(nullptr, 1, text, sizeof(text)) && 0 == text[0]);

    // What Steam formats parses back to the same address, with or without the port.
    CheckParsedAddress(withPort, ip, 1);
    SteamBridgeSNSAddress host = ip;
    host.port                  = 0;
    CheckParsedAddress(withoutPort, host, 0);
}
// Without a running session there are no networking utilities to forward to.
void CheckUnavailableDiagnostics(const SteamBridgeSNSAddress& ip)
{
    char text[SB_SNS_ADDRESS_STRING_BYTES];
    assert(SB_UNAVAILABLE == SteamBridge_SNSSetGlobalConfigValueInt32(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LAG_SEND, 1));
    assert(SB_UNAVAILABLE == SteamBridge_SNSSetGlobalConfigValueFloat(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LOSS_SEND, 1.0f));
    CheckGlobalInt32(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LAG_SEND, SB_UNAVAILABLE, 0);
    CheckGlobalFloat(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LOSS_SEND, SB_UNAVAILABLE, 0.0f);
    assert(SB_UNAVAILABLE == SteamBridge_SNSAddressToString(&ip, 1, text, sizeof(text)));
}
void StartSessions(const char* runtime, Scenario& s, const SteamBridgeSNSAddress& ip)
{
    SteamBridgeSNSPollGroupHandle group{};
    assert(SB_UNAVAILABLE == SteamBridge_SNSCreatePollGroup(Client, &group));
    CheckUnavailableDiagnostics(ip);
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
    assert(SB_OK == SteamBridge_SNSGetListenSocketAddress(s.listen, &local));
    CheckAddress(ip, local);
    SteamBridgeSNSConnectionHandle serverOut{};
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

    // A handle of another kind is unknown.
    SteamBridgeSNSConnectionInfo info{};
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSGetConnectionInfo(s.listen, &info));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSAcceptConnection(s.listen));
    assert(SB_OK == SteamBridge_SNSAcceptConnection(s.in));
    assert(SB_OK == SteamBridge_SNSCreatePollGroup(Server, &s.group));
    assert(SB_OK == SteamBridge_SNSSetConnectionPollGroup(s.in, s.group));
    // The poll group belongs to the server session, not to the client connection's.
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSSetConnectionPollGroup(s.out, s.group));
    SteamBridgeSNSPollGroupHandle unknownRole{};
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSCreatePollGroup(2, &unknownRole));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSCloseConnection(SB_SNS_INVALID_HANDLE, 0, nullptr, 0));
}
void CheckQueries(const Fixture& f, const Scenario& s, const SteamBridgeSNSAddress& ip)
{
    SteamBridgeSNSConnectionInfo info{};
    assert(SB_OK == SteamBridge_SNSGetConnectionInfo(s.in, &info));
    assert(UINT64_C(76561198000000001) == info.peerSteamID && info.peerSteamID == s.server.last.info.peerSteamID);
    assert(s.listen == info.listenSocket && k_ESteamNetworkingConnectionState_Connected == info.state && 0 == info.endReason);
    CheckAddress(ip, info.peer);

    SteamBridgeSNSRealTimeStatus status{};
    assert(SB_OK == SteamBridge_SNSGetConnectionRealTimeStatus(s.out, &status));
    assert(k_ESteamNetworkingConnectionState_Connected == status.state && 17 == status.ping);
    assert(0.5f == status.qualityLocal && 0.75f == status.qualityRemote && 9000 == status.sendRate);
    assert(3 == status.pendingUnreliable && 5 == status.pendingReliable && 7 == status.sentUnackedReliable && INT64_C(5000000000) == status.queueTime);

    CheckConfigReadback(f, s.listen, s.out, s.in);
    CheckConfig(f, s.listen, s.in);

    int64_t userData{};
    assert(SB_OK == SteamBridge_SNSSetConnectionUserData(s.out, UserData));
    assert(SB_OK == SteamBridge_SNSSetConnectionUserData(s.in, UserData));
    assert(SB_OK == SteamBridge_SNSGetConnectionUserData(s.in, &userData) && UserData == userData);
}
// Closing the listener forgets the connection accepted on it.
void CloseListener(const Scenario& s)
{
    SteamBridgeSNSConnectionInfo info{};
    assert(SB_OK == SteamBridge_SNSCloseListenSocket(s.listen));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSGetConnectionInfo(s.in, &info));
}
// The server sees the client's close reason, and its own handle stays valid.
void CloseFromClient(const Fixture& f, const Scenario& s)
{
    assert(SB_OK == SteamBridge_SNSCloseConnection(s.out, 1001, "finished", 1));
    assert(f.forwarded()->snsLinger);
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSCloseConnection(s.out, 0, nullptr, 0));
    SteamBridge_ServerRunCallbacks();
    assert(k_ESteamNetworkingConnectionState_ClosedByPeer == s.server.last.info.state && 1001 == s.server.last.info.endReason);
    assert(0 == std::strcmp("finished", s.server.last.info.debug));
    SteamBridgeSNSConnectionInfo info{};
    assert(SB_OK == SteamBridge_SNSGetConnectionInfo(s.in, &info));
    assert(1001 == info.endReason && 0 == std::strcmp("finished", info.debug));
}
// Server shutdown releases the server's resources in order and leaves the client session
// working; host shutdown then collects the client's remaining leases.
void ShutdownSessions(const Fixture& f, Scenario& s, bool closedListener)
{
    SteamBridgeSNSConnectionHandle first{}, second{};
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
    assert(SB_OK == SteamBridge_SNSReleaseMessages(&s.serverLease, 1));

    SteamBridgeSNSConnectionInfo info{};
    assert(SB_OK == SteamBridge_SNSGetConnectionInfo(first, &info));
    // The server's handles ended with its session.
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSGetConnectionInfo(s.in, &info));
    CheckConnectionConfigValue(s.in, SB_SNS_CONFIG_SEND_RATE_MIN, SB_INVALID_ARGUMENT, 0, 0);
    Send(first, {'x'}, k_nSteamNetworkingSend_Reliable, 1);
    SteamBridgeSNSMessage pairMessage{};
    int32_t               count{};
    assert(SB_OK == SteamBridge_SNSReceiveMessagesOnConnection(second, &pairMessage, 1, &count));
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
    SteamBridgeSNSConnectionHandle first{}, second{};
    assert(SB_OK == SteamBridge_SNSCreateSocketPair(Client, &first, &second));
    SteamBridgeSNSConnectionInfo info{};
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSGetConnectionInfo(s.pair, &info));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSGetConnectionInfo(s.out, &info));
    assert(SB_OK == SteamBridge_SNSReleaseMessages(&s.clientLease, 1));
    SteamBridgeSNSPollGroupHandle group{};
    assert(SB_OK == SteamBridge_SNSCreatePollGroup(Client, &group));
    assert(SB_OK == SteamBridge_SNSDestroyPollGroup(group));
    assert(SB_INVALID_ARGUMENT == SteamBridge_SNSDestroyPollGroup(group));

    const auto                       clientEvents = s.client.count, serverEvents = s.server.count;
    SteamBridgeSNSListenSocketHandle listen{};
    SteamBridgeSNSConnectionHandle   out{};
    assert(SB_OK == SteamBridge_ServerInit(0, 27015, 27016, SB_SERVER_MODE_SECURE, "1"));
    assert(SB_OK == SteamBridge_SNSCreateListenSocketIP(Server, &ip, &listen));
    assert(SB_OK == SteamBridge_SNSConnectByIPAddress(Client, &ip, &out));
    SteamBridge_HostRunCallbacks();
    SteamBridge_ServerRunCallbacks();
    assert(clientEvents == s.client.count && serverEvents == s.server.count);
    SteamBridge_HostShutdown();
    assert(0 == f.stat(MOCK_SNS_HANDLES) && 0 == f.stat(MOCK_SNS_MESSAGES) && 0 == f.stat(MOCK_HOST_CALLBACKS));
}
void CheckCapabilities(uint32_t role, SteamBridgeStatus expectedResult, uint64_t expectedCapabilities)
{
    uint64_t capabilities = UINT64_MAX;
    assert(expectedResult == SteamBridge_SNSGetCapabilities(role, &capabilities));
    assert(expectedCapabilities == capabilities);
}
// Calls SteamBridge_SNSInitAuthentication or SteamBridge_SNSGetAuthenticationStatus with an output
// full of garbage. Whatever they return, they must write the whole status and terminate its text.
using AuthenticationFn = SteamBridgeStatus(STEAMBRIDGE_CALL*)(uint32_t, SteamBridgeSNSAuthenticationStatus*);
void CheckAuthenticationCall(AuthenticationFn call, uint32_t role, SteamBridgeStatus expectedResult, int32_t expectedAvailability, const std::string& expectedDebug)
{
    SteamBridgeSNSAuthenticationStatus status;
    std::memset(&status, 'x', sizeof(status));
    assert(expectedResult == call(role, &status));
    assert(0 == status.debug[sizeof(status.debug) - 1]);
    assert(expectedAvailability == status.availability && expectedDebug == status.debug);
}
void CheckInitAuthentication(uint32_t role, SteamBridgeStatus expectedResult, int32_t expectedAvailability, const std::string& expectedDebug)
{
    CheckAuthenticationCall(SteamBridge_SNSInitAuthentication, role, expectedResult, expectedAvailability, expectedDebug);
}
void CheckGetAuthenticationStatus(uint32_t role, SteamBridgeStatus expectedResult, int32_t expectedAvailability, const std::string& expectedDebug)
{
    CheckAuthenticationCall(SteamBridge_SNSGetAuthenticationStatus, role, expectedResult, expectedAvailability, expectedDebug);
}
void StartClient(const char* runtime) { assert(SB_OK == SteamBridge_HostInit(runtime, 1)); }
void StartDedicated(const char* runtime) { assert(SB_OK == SteamBridge_HostInit(runtime, 0)); }
void StartServer() { assert(SB_OK == SteamBridge_ServerInit(0, 27015, 27016, SB_SERVER_MODE_SECURE, "1")); }
int  AuthenticationInits(const Fixture& f, uint32_t role) { return f.forwarded()->snsAuthenticationInits[role]; }

// NULL outputs and unknown roles are refused, whether or not the sessions run.
void CheckBadArguments()
{
    for (uint32_t role : {Client, Server})
    {
        assert(SB_INVALID_ARGUMENT == SteamBridge_SNSGetCapabilities(role, nullptr));
        assert(SB_INVALID_ARGUMENT == SteamBridge_SNSInitAuthentication(role, nullptr));
        assert(SB_INVALID_ARGUMENT == SteamBridge_SNSGetAuthenticationStatus(role, nullptr));
    }
    CheckCapabilities(UnknownRole, SB_INVALID_ARGUMENT, 0);
    CheckInitAuthentication(UnknownRole, SB_INVALID_ARGUMENT, 0, "");
    CheckGetAuthenticationStatus(UnknownRole, SB_INVALID_ARGUMENT, 0, "");
}
// Without a running session every call is SB_UNAVAILABLE and reports zero.
void CheckRoleUnavailable(uint32_t role)
{
    CheckCapabilities(role, SB_UNAVAILABLE, 0);
    CheckInitAuthentication(role, SB_UNAVAILABLE, 0, "");
    CheckGetAuthenticationStatus(role, SB_UNAVAILABLE, 0, "");
}
void CheckNoSessions()
{
    CheckRoleUnavailable(Client);
    CheckRoleUnavailable(Server);
    CheckBadArguments();
}

// Initialization reaches only the session it names, and each session has its own status.
void CheckAuthenticationRoleIsolation(const Fixture& f)
{
    const int clientInits = AuthenticationInits(f, Client), serverInits = AuthenticationInits(f, Server);
    CheckGetAuthenticationStatus(Client, SB_OK, SB_SNS_AVAILABILITY_NEVER_TRIED, "");
    CheckInitAuthentication(Client, SB_OK, SB_SNS_AVAILABILITY_ATTEMPTING, "");
    assert(clientInits + 1 == AuthenticationInits(f, Client) && serverInits == AuthenticationInits(f, Server));
    CheckGetAuthenticationStatus(Server, SB_OK, SB_SNS_AVAILABILITY_NEVER_TRIED, "");

    CheckInitAuthentication(Server, SB_OK, SB_SNS_AVAILABILITY_ATTEMPTING, "");
    assert(clientInits + 1 == AuthenticationInits(f, Client) && serverInits + 1 == AuthenticationInits(f, Server));
}
// A problem Steam reports is SB_FAILED with its diagnostics, and initializing again retries.
void CheckAuthenticationRetry(const Fixture& f)
{
    f.setAuthentication(Server, SB_SNS_AVAILABILITY_FAILED, "No certificate");
    CheckGetAuthenticationStatus(Server, SB_FAILED, SB_SNS_AVAILABILITY_FAILED, "No certificate");
    CheckGetAuthenticationStatus(Client, SB_OK, SB_SNS_AVAILABILITY_ATTEMPTING, "");
    CheckInitAuthentication(Server, SB_FAILED, SB_SNS_AVAILABILITY_RETRYING, "No certificate");
    CheckGetAuthenticationStatus(Client, SB_OK, SB_SNS_AVAILABILITY_ATTEMPTING, "");
    f.setAuthentication(Server, SB_SNS_AVAILABILITY_CURRENT, "Ready");
    CheckGetAuthenticationStatus(Server, SB_OK, SB_SNS_AVAILABILITY_CURRENT, "Ready");
}
// Steam may fill its whole diagnostics buffer without a NUL; the bridge truncates the copy.
void CheckAuthenticationTruncation(const Fixture& f)
{
    const std::string full(SB_SNS_AUTHENTICATION_DEBUG_BYTES, 'd');
    f.setAuthentication(Client, SB_SNS_AVAILABILITY_CURRENT, full.c_str());
    CheckGetAuthenticationStatus(Client, SB_OK, SB_SNS_AVAILABILITY_CURRENT, full.substr(0, SB_SNS_AUTHENTICATION_DEBUG_BYTES - 1));
}

// The client alone, then both sessions; the server shuts down and restarts without touching the
// client, and restarted sessions start from a fresh authentication status.
void CheckClientAndServer(const Fixture& f, const char* runtime)
{
    StartClient(runtime);
    CheckCapabilities(Client, SB_OK, ClientCapabilities);
    CheckRoleUnavailable(Server);
    StartServer();
    CheckCapabilities(Client, SB_OK, ClientCapabilities);
    CheckCapabilities(Server, SB_OK, ServerCapabilities);
    // Nothing set these yet, so they read the defaults.
    CheckGlobalInt32(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_REORDER_TIME, SB_OK, MOCK_SNS_DEFAULT_CONFIG_VALUE);
    CheckGlobalFloat(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_RECV_PCT, SB_OK, 0.0f);
    CheckBadArguments();
    CheckAuthenticationRoleIsolation(f);
    CheckAuthenticationRetry(f);
    CheckAuthenticationTruncation(f);

    SteamBridgeSNSAuthenticationStatus client{};
    assert(SB_OK == SteamBridge_SNSGetAuthenticationStatus(Client, &client));
    SteamBridge_ServerShutdown();
    CheckRoleUnavailable(Server);
    CheckCapabilities(Client, SB_OK, ClientCapabilities);
    CheckGetAuthenticationStatus(Client, SB_OK, client.availability, client.debug);
    StartServer();
    CheckGetAuthenticationStatus(Server, SB_OK, SB_SNS_AVAILABILITY_NEVER_TRIED, "");
    SteamBridge_HostShutdown();
    CheckNoSessions();

    StartClient(runtime);
    CheckGetAuthenticationStatus(Client, SB_OK, SB_SNS_AVAILABILITY_NEVER_TRIED, "");
    SteamBridge_HostShutdown();
}
// A dedicated server has only the game server session, and authenticates without a client.
void CheckServerOnly(const Fixture& f, const char* runtime)
{
    StartDedicated(runtime);
    CheckRoleUnavailable(Client);
    CheckRoleUnavailable(Server);
    StartServer();
    CheckRoleUnavailable(Client);
    CheckCapabilities(Server, SB_OK, ServerCapabilities);
    const int clientInits = AuthenticationInits(f, Client);
    CheckInitAuthentication(Server, SB_OK, SB_SNS_AVAILABILITY_ATTEMPTING, "");
    assert(clientInits == AuthenticationInits(f, Client));
    SteamBridge_HostShutdown();
}
// A session Steam gives no SteamNetworkingSockets has no capabilities and no authentication; the
// other session is unaffected.
void CheckMissingSockets(const Fixture& f, const char* runtime, uint32_t role)
{
    f.setInterfaces(role, Missing, Present);
    StartClient(runtime);
    StartServer();
    CheckRoleUnavailable(role);
    CheckCapabilities(role == Client ? Server : Client, SB_OK, role == Client ? ServerCapabilities : ClientCapabilities);
    SteamBridge_HostShutdown();
    f.setInterfaces(role, Present, Present);
}
// Fake network simulation is reported exactly while some session has the networking utilities.
void CheckFakeNetworkFollowsUtilities(const Fixture& f, const char* runtime)
{
    constexpr uint64_t NoFakeNetwork = ~uint64_t(SB_SNS_CAP_FAKE_NETWORK);
    // The client has none: they come and go with the game server's.
    f.setInterfaces(Client, Present, Missing);
    StartClient(runtime);
    CheckCapabilities(Client, SB_OK, ClientCapabilities & NoFakeNetwork);
    // Reading settings needs the networking utilities too.
    SteamBridgeSNSConnectionHandle first{}, second{};
    assert(SB_OK == SteamBridge_SNSCreateSocketPair(Client, &first, &second));
    CheckConnectionConfigValue(first, SB_SNS_CONFIG_SEND_RATE_MIN, SB_UNAVAILABLE, 0, 0);
    CheckGlobalInt32(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LAG_SEND, SB_UNAVAILABLE, 0);
    StartServer();
    CheckCapabilities(Client, SB_OK, ClientCapabilities);
    assert(SB_OK == SteamBridge_SNSSetGlobalConfigValueInt32(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LAG_SEND, 1));
    SteamBridge_ServerShutdown();
    CheckCapabilities(Client, SB_OK, ClientCapabilities & NoFakeNetwork);
    assert(SB_UNAVAILABLE == SteamBridge_SNSSetGlobalConfigValueInt32(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LAG_SEND, 1));
    StartServer();
    CheckCapabilities(Client, SB_OK, ClientCapabilities);
    SteamBridge_HostShutdown();
    f.setInterfaces(Client, Present, Present);

    // The game server has none: the client's serve it, and a dedicated server goes without.
    f.setInterfaces(Server, Present, Missing);
    StartClient(runtime);
    StartServer();
    CheckCapabilities(Server, SB_OK, ServerCapabilities);
    SteamBridge_HostShutdown();
    StartDedicated(runtime);
    StartServer();
    CheckCapabilities(Server, SB_OK, ServerCapabilities & NoFakeNetwork);
    SteamBridge_HostShutdown();
    f.setInterfaces(Server, Present, Present);
}
void RunCapabilities(const Fixture& f, const char* runtime)
{
    CheckNoSessions();
    CheckClientAndServer(f, runtime);
    CheckServerOnly(f, runtime);
    CheckMissingSockets(f, runtime, Client);
    CheckMissingSockets(f, runtime, Server);
    CheckFakeNetworkFollowsUtilities(f, runtime);
    assert(0 == f.stat(MOCK_HOST_CALLBACKS) && 0 == f.stat(MOCK_SNS_HANDLES));
}
void Run(const Fixture& f, const char* runtime, const SteamBridgeSNSAddress& ip, const char* ipText, const char* hostText, bool closeListener)
{
    Scenario s;
    StartSessions(runtime, s, ip);
    Connect(s, ip);
    CheckQueries(f, s, ip);
    CheckGlobalConfig(f);
    CheckDetailedStatus(s);
    CheckAddressText(ip, ipText, hostText);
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
              platform::Resolve<SendResultFn>(module, "MockHostSetSNSSendResult"), platform::Resolve<SetInterfacesFn>(module, "MockHostSetSNSInterfaces"),
              platform::Resolve<SetAuthenticationFn>(module, "MockHostSetSNSAuthentication"), platform::Resolve<ConfigReadFaultFn>(module, "MockHostSetSNSConfigReadFault")};
    assert(f.stat && f.forwarded && f.sendResult && f.setInterfaces && f.setAuthentication && f.configReadFault);
    CheckAddressParsing();
    RunCapabilities(f, argv[1]);
    SteamBridgeSNSAddress ipv4{{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 192, 0, 2, 1}, 27015};
    SteamBridgeSNSAddress ipv6{{0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}, 27016};
    Run(f, argv[1], ipv4, "192.0.2.1:27015", "192.0.2.1", false);
    Run(f, argv[1], ipv6, "[2001:db8:0:0:0:0:0:1]:27016", "[2001:db8:0:0:0:0:0:1]", true);
    platform::UnloadRuntime(module);
}
