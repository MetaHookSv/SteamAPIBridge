#include "SteamNetworkingSockets.h"
#include "AddressText.h"
#include <SteamAPIBridge.h>
#include <steam/steam_api.h>
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <type_traits>
#include <unordered_map>
#include <vector>

// The public structures have the same layout on x86 and x64, Windows and Linux.
static_assert(sizeof(SteamBridgeSNSAddress) == 18 && offsetof(SteamBridgeSNSAddress, port) == 16);
static_assert(sizeof(SteamBridgeSNSConnectionInfo) == 168 && offsetof(SteamBridgeSNSConnectionInfo, debug) == 38);
static_assert(sizeof(SteamBridgeSNSEvent) == 184 && offsetof(SteamBridgeSNSEvent, info) == 16);
static_assert(sizeof(SteamBridgeSNSMessage) == 48 && offsetof(SteamBridgeSNSMessage, data) == 24 && offsetof(SteamBridgeSNSMessage, bytes) == 32 &&
              offsetof(SteamBridgeSNSMessage, lane) == 44 && offsetof(SteamBridgeSNSMessage, reserved) == 44);
static_assert(sizeof(SteamBridgeSNSRealTimeStatus) == 40 && offsetof(SteamBridgeSNSRealTimeStatus, sendRate) == 24);
static_assert(sizeof(SteamBridgeSNSLaneStatus) == 24 && offsetof(SteamBridgeSNSLaneStatus, sentUnackedReliable) == 16);
static_assert(sizeof(SteamBridgeSNSAuthenticationStatus) == 260 && offsetof(SteamBridgeSNSAuthenticationStatus, debug) == 4);
static_assert(sizeof(SteamBridgeSNSRouteInfo) == 20 && offsetof(SteamBridgeSNSRouteInfo, remotePOP) == 16);
static_assert(sizeof(SteamBridgeSNSRelayNetworkStatus) == 272 && offsetof(SteamBridgeSNSRelayNetworkStatus, debug) == 16);
static_assert(sizeof(SteamBridgeSNSRelayNetworkEvent) == 276 && offsetof(SteamBridgeSNSRelayNetworkEvent, status) == 4);
static_assert(SB_SNS_DEBUG_BYTES == k_cchSteamNetworkingMaxConnectionCloseReason);
static_assert(SB_SNS_AUTHENTICATION_DEBUG_BYTES == sizeof(SteamNetAuthenticationStatus_t::m_debugMsg));
static_assert(SB_SNS_RELAY_DEBUG_BYTES == sizeof(SteamRelayNetworkStatus_t::m_debugMsg));
// The public sizes and configuration keys are Steam's values, passed through unchanged.
constexpr bool SameValue(int bridge, int steam) { return bridge == steam; }
static_assert(SameValue(SB_SNS_ADDRESS_STRING_BYTES, SteamNetworkingIPAddr::k_cchMaxString));
static_assert(SameValue(SB_SNS_CONFIG_SEND_BUFFER_SIZE, k_ESteamNetworkingConfig_SendBufferSize) && SameValue(SB_SNS_CONFIG_SEND_RATE_MIN, k_ESteamNetworkingConfig_SendRateMin) &&
              SameValue(SB_SNS_CONFIG_SEND_RATE_MAX, k_ESteamNetworkingConfig_SendRateMax) && SameValue(SB_SNS_CONFIG_NAGLE_TIME, k_ESteamNetworkingConfig_NagleTime) &&
              SameValue(SB_SNS_CONFIG_TIMEOUT_INITIAL, k_ESteamNetworkingConfig_TimeoutInitial) && SameValue(SB_SNS_CONFIG_TIMEOUT_CONNECTED, k_ESteamNetworkingConfig_TimeoutConnected) &&
              SameValue(SB_SNS_CONFIG_RECV_BUFFER_SIZE, k_ESteamNetworkingConfig_RecvBufferSize) && SameValue(SB_SNS_CONFIG_RECV_BUFFER_MESSAGES, k_ESteamNetworkingConfig_RecvBufferMessages) &&
              SameValue(SB_SNS_CONFIG_RECV_MAX_MESSAGE_SIZE, k_ESteamNetworkingConfig_RecvMaxMessageSize));
static_assert(SameValue(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LAG_SEND, k_ESteamNetworkingConfig_FakePacketLag_Send) && SameValue(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LAG_RECV, k_ESteamNetworkingConfig_FakePacketLag_Recv) &&
              SameValue(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_REORDER_TIME, k_ESteamNetworkingConfig_FakePacketReorder_Time) &&
              SameValue(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_DUP_TIME_MAX, k_ESteamNetworkingConfig_FakePacketDup_TimeMax) &&
              SameValue(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LOSS_SEND, k_ESteamNetworkingConfig_FakePacketLoss_Send) && SameValue(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LOSS_RECV, k_ESteamNetworkingConfig_FakePacketLoss_Recv) &&
              SameValue(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_REORDER_SEND, k_ESteamNetworkingConfig_FakePacketReorder_Send) &&
              SameValue(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_REORDER_RECV, k_ESteamNetworkingConfig_FakePacketReorder_Recv) &&
              SameValue(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_DUP_SEND, k_ESteamNetworkingConfig_FakePacketDup_Send) && SameValue(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_DUP_RECV, k_ESteamNetworkingConfig_FakePacketDup_Recv) &&
              SameValue(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_SEND_AVG, k_ESteamNetworkingConfig_FakePacketJitter_Send_Avg) &&
              SameValue(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_SEND_MAX, k_ESteamNetworkingConfig_FakePacketJitter_Send_Max) &&
              SameValue(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_SEND_PCT, k_ESteamNetworkingConfig_FakePacketJitter_Send_Pct) &&
              SameValue(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_RECV_AVG, k_ESteamNetworkingConfig_FakePacketJitter_Recv_Avg) &&
              SameValue(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_RECV_MAX, k_ESteamNetworkingConfig_FakePacketJitter_Recv_Max) &&
              SameValue(SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_RECV_PCT, k_ESteamNetworkingConfig_FakePacketJitter_Recv_Pct));
static_assert(SameValue(SB_SNS_AVAILABILITY_CANNOT_TRY, k_ESteamNetworkingAvailability_CannotTry) && SameValue(SB_SNS_AVAILABILITY_FAILED, k_ESteamNetworkingAvailability_Failed) &&
              SameValue(SB_SNS_AVAILABILITY_PREVIOUSLY, k_ESteamNetworkingAvailability_Previously) && SameValue(SB_SNS_AVAILABILITY_RETRYING, k_ESteamNetworkingAvailability_Retrying) &&
              SameValue(SB_SNS_AVAILABILITY_UNKNOWN, k_ESteamNetworkingAvailability_Unknown) && SameValue(SB_SNS_AVAILABILITY_NEVER_TRIED, k_ESteamNetworkingAvailability_NeverTried) &&
              SameValue(SB_SNS_AVAILABILITY_WAITING, k_ESteamNetworkingAvailability_Waiting) && SameValue(SB_SNS_AVAILABILITY_ATTEMPTING, k_ESteamNetworkingAvailability_Attempting) &&
              SameValue(SB_SNS_AVAILABILITY_CURRENT, k_ESteamNetworkingAvailability_Current));
static_assert(SameValue(SB_SNS_CONNECTION_FLAG_UNAUTHENTICATED, k_nSteamNetworkConnectionInfoFlags_Unauthenticated) &&
              SameValue(SB_SNS_CONNECTION_FLAG_UNENCRYPTED, k_nSteamNetworkConnectionInfoFlags_Unencrypted) &&
              SameValue(SB_SNS_CONNECTION_FLAG_LOOPBACK_BUFFERS, k_nSteamNetworkConnectionInfoFlags_LoopbackBuffers) &&
              SameValue(SB_SNS_CONNECTION_FLAG_FAST, k_nSteamNetworkConnectionInfoFlags_Fast) && SameValue(SB_SNS_CONNECTION_FLAG_RELAYED, k_nSteamNetworkConnectionInfoFlags_Relayed) &&
              SameValue(SB_SNS_CONNECTION_FLAG_DUAL_WIFI, k_nSteamNetworkConnectionInfoFlags_DualWifi));

namespace
{
constexpr uint32_t ClientRole = 0, ServerRole = 1;
constexpr uint32_t InvalidHandle = SB_SNS_INVALID_HANDLE;
// The transport of a handle that is not a connection or listen socket, or of an unknown handle.
constexpr uint32_t NoTransport = 0;

// Public handle IDs come from one sequence shared by both sessions and every handle kind, and
// are never reused, not even after a restart. A handle therefore identifies its session, and a
// handle of another kind or of an earlier session is unknown rather than mistaken for a live one.
uint32_t lastHandleID{};

// Maps the public IDs of one handle kind to Steam's native handles. Native handles of the
// client and the game server overlap, so each session keeps its own tables.
class HandleTable
{
public:
    // Returns the new public ID, or 0 when native is 0 or the ID could not be recorded.
    // transport is the SB_SNS_TRANSPORT_* of a connection or listen socket, and listener the public
    // listen socket an accepted connection arrived on.
    uint32_t Add(uint32_t native, uint32_t transport = NoTransport, uint32_t listener = InvalidHandle)
    {
        if (!native || lastHandleID == UINT32_MAX) return InvalidHandle;
        const uint32_t id = ++lastHandleID;
        try
        {
            entries.emplace(id, Entry{native, listener, transport});
            if (publicIDs.emplace(native, id).second) return id;
        }
        catch (...)
        {}
        entries.erase(id);
        return InvalidHandle;
    }
    // Both lookups return 0 for an unknown handle.
    uint32_t Native(uint32_t id) const
    {
        auto entry = entries.find(id);
        return entry == entries.end() ? 0 : entry->second.native;
    }
    uint32_t Public(uint32_t native) const
    {
        auto id = publicIDs.find(native);
        return id == publicIDs.end() ? InvalidHandle : id->second;
    }
    // The transport the handle was added with, or NoTransport for an unknown handle.
    uint32_t Transport(uint32_t id) const
    {
        auto entry = entries.find(id);
        return entry == entries.end() ? NoTransport : entry->second.transport;
    }
    // The outbound lanes configured on a connection, or 0 for an unknown handle. Steam configures
    // each direction independently, so this says nothing about the lanes the peer sends on.
    int32_t OutboundLaneCount(uint32_t id) const
    {
        auto entry = entries.find(id);
        return entry == entries.end() ? 0 : entry->second.outboundLaneCount;
    }
    void SetOutboundLaneCount(uint32_t id, int32_t laneCount)
    {
        auto entry = entries.find(id);
        if (entry != entries.end()) entry->second.outboundLaneCount = laneCount;
    }

    void Remove(uint32_t id)
    {
        publicIDs.erase(Native(id));
        entries.erase(id);
    }
    // Forgets the connections accepted on a listener; Steam closes them with the listener.
    void RemoveAcceptedOn(uint32_t listener)
    {
        std::erase_if(entries, [&](const auto& item) {
            if (item.second.listener != listener) return false;
            publicIDs.erase(item.second.native);
            return true;
        });
    }
    template <class F> void ForEachNative(F fn) const
    {
        for (const auto& item : entries)
            fn(item.second.native);
    }

private:
    struct Entry
    {
        uint32_t native;
        uint32_t listener;
        uint32_t transport;
        int32_t  outboundLaneCount{1};
    };
    std::unordered_map<uint32_t, Entry>    entries;
    std::unordered_map<uint32_t, uint32_t> publicIDs;
};

// A lease ID carries its session in the low bit and a per-session serial above it, so that a
// lease names the session that issued it. Serials are never reused, which makes releasing a
// lease again harmless even after the session restarts.
constexpr uint64_t LastLeaseSerial = UINT64_MAX >> 1;
uint64_t           lastLeaseSerial[2]{};
uint64_t           LeaseID(uint32_t role, uint64_t serial) { return (serial << 1) | role; }
uint32_t           LeaseRole(uint64_t lease) { return uint32_t(lease & 1); }
uint64_t           LeaseSerial(uint64_t lease) { return lease >> 1; }
bool               WasIssued(uint64_t lease) { return LeaseSerial(lease) && LeaseSerial(lease) <= lastLeaseSerial[LeaseRole(lease)]; }

// The SteamNetworkingSockets state of the client or the game server session.
struct Session
{
    ISteamNetworkingSockets* sockets{};
    ISteamNetworkingUtils*   utils{};
    HandleTable              connections, listeners, pollGroups;
    // Received messages the caller has not released yet, by lease ID.
    std::unordered_map<SteamBridgeSNSLease, SteamNetworkingMessage_t*> leases;
    SteamBridgeSNSCallback                                             callback{};
    void*                                                              callbackUser{};
    SteamBridgeSNSRelayNetworkCallback                                 relayCallback{};
    void*                                                              relayCallbackUser{};
    // SB_SNS_CAP_* bits the host session provides outside SteamNetworkingSockets.
    uint64_t hostCapabilities{};
} sessions[2];
uint32_t RoleOf(const Session& session) { return uint32_t(&session - sessions); }

// Runs fn(session) for an initialized session. An unknown role is SB_INVALID_ARGUMENT and a
// session that is not running is SB_UNAVAILABLE.
template <class F> SteamBridgeStatus WithSession(uint32_t role, F fn)
{
    if (role != ClientRole && role != ServerRole) return SB_INVALID_ARGUMENT;
    Session& session = sessions[role];
    if (!session.sockets) return SB_UNAVAILABLE;
    return fn(session);
}
// Runs fn(session, native) for the session that owns a public handle. A handle that is
// unknown, closed or from a session that shut down is SB_INVALID_ARGUMENT.
template <class F> SteamBridgeStatus WithHandle(HandleTable Session::* table, uint32_t id, F fn)
{
    for (Session& session : sessions)
    {
        if (!session.sockets) continue;
        if (const uint32_t native = (session.*table).Native(id)) return fn(session, native);
    }
    return SB_INVALID_ARGUMENT;
}
// The networking utilities of the client, or of the game server when no client runs. Steam
// keeps one global configuration for the process, so either session can set it.
ISteamNetworkingUtils* AnyUtils()
{
    for (const Session& session : sessions)
        if (session.utils) return session.utils;
    return nullptr;
}
template <class F> SteamBridgeStatus WithConnection(SteamBridgeSNSConnectionHandle connection, F fn) { return WithHandle(&Session::connections, connection, fn); }
template <class F> SteamBridgeStatus WithListener(SteamBridgeSNSListenSocketHandle listener, F fn) { return WithHandle(&Session::listeners, listener, fn); }
template <class F> SteamBridgeStatus WithPollGroup(SteamBridgeSNSPollGroupHandle group, F fn) { return WithHandle(&Session::pollGroups, group, fn); }
// Runs fn on a session that has its own networking utilities; SB_UNAVAILABLE for one without.
template <class F> SteamBridgeStatus WithUtilsSession(uint32_t gameServer, F fn)
{
    return WithSession(gameServer, [&](Session& session) -> SteamBridgeStatus { return session.utils ? fn(session) : SB_UNAVAILABLE; });
}
bool IsVirtualPort(int32_t port) { return port >= 0 && port <= SB_SNS_MAX_VIRTUAL_PORT; }

// The SB_SNS_CAP_* bits a running session supports.
uint64_t CapabilityBits(const Session& session)
{
    uint64_t capabilities = SB_SNS_CAP_IP_LISTEN | SB_SNS_CAP_IPV6 | SB_SNS_CAP_REAL_TIME_STATUS | SB_SNS_CAP_TRANSPORT_AUTHENTICATION | SB_SNS_CAP_P2P | session.hostCapabilities;
    // Only the client connects out.
    if (RoleOf(session) == ClientRole) capabilities |= SB_SNS_CAP_IP_CONNECT;
    // The fake packet settings are global and go through whichever session has the utilities.
    if (AnyUtils()) capabilities |= SB_SNS_CAP_FAKE_NETWORK;
    // Relay network functions and allocating outbound messages use the session's own utilities.
    if (session.utils) capabilities |= SB_SNS_CAP_SDR | SB_SNS_CAP_LANES;
    return capabilities;
}

// Reads the session's authentication status into status. The caller zeroes status, so the
// copied diagnostics stay NUL-terminated even when Steam fills its whole buffer. A negative
// availability is a problem Steam reports: SB_FAILED.
SteamBridgeStatus ReadAuthenticationStatus(Session& session, SteamBridgeSNSAuthenticationStatus& status)
{
    SteamNetAuthenticationStatus_t details{};
    status.availability = session.sockets->GetAuthenticationStatus(&details);
    std::memcpy(status.debug, details.m_debugMsg, strnlen(details.m_debugMsg, sizeof(status.debug) - 1));
    return status.availability < 0 ? SB_FAILED : SB_OK;
}
// Copies Steam's relay network status; the diagnostics stay NUL-terminated even when Steam fills
// its whole buffer.
SteamBridgeSNSRelayNetworkStatus ToPublic(const SteamRelayNetworkStatus_t& native)
{
    SteamBridgeSNSRelayNetworkStatus status{};
    status.availability              = native.m_eAvail;
    status.networkConfig             = native.m_eAvailNetworkConfig;
    status.anyRelay                  = native.m_eAvailAnyRelay;
    status.pingMeasurementInProgress = native.m_bPingMeasurementInProgress != 0;
    std::memcpy(status.debug, native.m_debugMsg, strnlen(native.m_debugMsg, sizeof(status.debug) - 1));
    return status;
}
// Reads the relay network status through the session's utilities. A negative availability is a
// problem Steam reports: SB_FAILED.
SteamBridgeStatus ReadRelayNetworkStatus(Session& session, SteamBridgeSNSRelayNetworkStatus& status)
{
    SteamRelayNetworkStatus_t details{};
    session.utils->GetRelayNetworkStatus(&details);
    status = ToPublic(details);
    return status.availability < 0 ? SB_FAILED : SB_OK;
}

SteamNetworkingIPAddr ToNative(const SteamBridgeSNSAddress& address)
{
    SteamNetworkingIPAddr native;
    native.SetIPv6(address.ipv6, address.port);
    return native;
}
SteamBridgeSNSAddress ToPublic(const SteamNetworkingIPAddr& native)
{
    SteamBridgeSNSAddress address{};
    std::memcpy(address.ipv6, native.m_ipv6, sizeof(address.ipv6));
    address.port = native.m_port;
    return address;
}
SteamBridgeSNSConnectionInfo ToPublic(const Session& session, const SteamNetConnectionInfo_t& native)
{
    SteamBridgeSNSConnectionInfo info{};
    info.peerSteamID  = native.m_identityRemote.GetSteamID64();
    info.listenSocket = session.listeners.Public(native.m_hListenSocket);
    info.state        = native.m_eState;
    info.endReason    = native.m_eEndReason;
    info.peer         = ToPublic(native.m_addrRemote);
    // info is zeroed, so the copy stays NUL-terminated.
    std::memcpy(info.debug, native.m_szEndDebug, strnlen(native.m_szEndDebug, sizeof(info.debug) - 1));
    return info;
}
// The route of a connection added with transport. Steam knows the path only once connected, and
// marks a relayed path, whether through SDR or TURN, with the Relayed flag.
SteamBridgeSNSRouteInfo ToRouteInfo(uint32_t transport, const SteamNetConnectionInfo_t& native)
{
    SteamBridgeSNSRouteInfo info{};
    info.transport = transport;
    info.flags     = native.m_nFlags;
    info.relayPOP  = native.m_idPOPRelay;
    info.remotePOP = native.m_idPOPRemote;
    if (native.m_eState == k_ESteamNetworkingConnectionState_Connected)
        info.route = (native.m_nFlags & k_nSteamNetworkConnectionInfoFlags_Relayed) ? SB_SNS_ROUTE_RELAYED : SB_SNS_ROUTE_DIRECT;
    return info;
}

// Closes a connection the caller never saw or no longer owns, without a reason or linger.
void CloseUnowned(Session& session, uint32_t native) { session.sockets->CloseConnection(native, 0, nullptr, false); }

bool IsAllowedConfigKey(SteamBridgeSNSConfigKey key)
{
    switch (key)
    {
        case SB_SNS_CONFIG_SEND_BUFFER_SIZE:
        case SB_SNS_CONFIG_RECV_BUFFER_SIZE:
        case SB_SNS_CONFIG_RECV_BUFFER_MESSAGES:
        case SB_SNS_CONFIG_RECV_MAX_MESSAGE_SIZE:
        case SB_SNS_CONFIG_SEND_RATE_MIN:
        case SB_SNS_CONFIG_SEND_RATE_MAX:
        case SB_SNS_CONFIG_TIMEOUT_INITIAL:
        case SB_SNS_CONFIG_TIMEOUT_CONNECTED:
        case SB_SNS_CONFIG_NAGLE_TIME: return true;
        default: return false;
    }
}
// Sets an allowed int32 key on a connection or listen socket of the session.
SteamBridgeStatus SetConfigValue(Session& session, ESteamNetworkingConfigScope scope, uint32_t native, SteamBridgeSNSConfigKey key, int32_t value)
{
    if (!session.utils) return SB_UNAVAILABLE;
    const bool done = session.utils->SetConfigValue(ESteamNetworkingConfigValue(key), scope, intptr_t(native), k_ESteamNetworkingConfig_Int32, &value);
    return done ? SB_OK : SB_FAILED;
}

// Whether key is a global key that simulates network conditions and takes values of type.
bool IsAllowedGlobalConfigKey(SteamBridgeSNSGlobalConfigKey key, ESteamNetworkingConfigDataType type)
{
    switch (key)
    {
        case SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LAG_SEND:
        case SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LAG_RECV:
        case SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_REORDER_TIME:
        case SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_DUP_TIME_MAX: return type == k_ESteamNetworkingConfig_Int32;
        case SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LOSS_SEND:
        case SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LOSS_RECV:
        case SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_REORDER_SEND:
        case SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_REORDER_RECV:
        case SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_DUP_SEND:
        case SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_DUP_RECV:
        case SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_SEND_AVG:
        case SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_SEND_MAX:
        case SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_SEND_PCT:
        case SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_RECV_AVG:
        case SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_RECV_MAX:
        case SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_RECV_PCT: return type == k_ESteamNetworkingConfig_Float;
        default: return false;
    }
}
// Sets an allowed global key; value points to a value of type.
SteamBridgeStatus SetGlobalConfigValue(SteamBridgeSNSGlobalConfigKey key, ESteamNetworkingConfigDataType type, const void* value)
{
    if (!IsAllowedGlobalConfigKey(key, type)) return SB_INVALID_ARGUMENT;
    ISteamNetworkingUtils* utils = AnyUtils();
    if (!utils) return SB_UNAVAILABLE;
    return utils->SetConfigValue(ESteamNetworkingConfigValue(key), k_ESteamNetworkingConfig_Global, 0, type, value) ? SB_OK : SB_FAILED;
}
// The Steam data type of a configuration value held in a T.
template <class T> constexpr ESteamNetworkingConfigDataType ConfigDataType = std::is_same_v<T, float> ? k_ESteamNetworkingConfig_Float : k_ESteamNetworkingConfig_Int32;
// The value of key in effect at the scope, which must be of type T. inherited tells whether the
// scope did not set it itself. value is written only on success.
template <class T> SteamBridgeStatus ReadConfigValue(ISteamNetworkingUtils& utils, ESteamNetworkingConfigScope scope, intptr_t object, int32_t key, T& value, bool& inherited)
{
    static_assert(std::is_same_v<T, int32_t> || std::is_same_v<T, float>);
    T                              read{};
    size_t                         bytes = sizeof(read);
    ESteamNetworkingConfigDataType type{};
    const auto                     result = utils.GetConfigValue(ESteamNetworkingConfigValue(key), scope, object, &type, &read, &bytes);
    if (result != k_ESteamNetworkingGetConfigValue_OK && result != k_ESteamNetworkingGetConfigValue_OKInherited) return SB_FAILED;
    if (type != ConfigDataType<T> || bytes != sizeof(read)) return SB_FAILED;
    value     = read;
    inherited = result == k_ESteamNetworkingGetConfigValue_OKInherited;
    return SB_OK;
}
// Reads an allowed global key of type T into value, which the caller has zeroed.
template <class T> SteamBridgeStatus GetGlobalConfigValue(SteamBridgeSNSGlobalConfigKey key, T& value)
{
    if (!IsAllowedGlobalConfigKey(key, ConfigDataType<T>)) return SB_INVALID_ARGUMENT;
    ISteamNetworkingUtils* utils = AnyUtils();
    if (!utils) return SB_UNAVAILABLE;
    bool inherited = false;
    return ReadConfigValue(*utils, k_ESteamNetworkingConfig_Global, 0, key, value, inherited);
}

// Gives an incoming connection a public handle. Only a live connection that is just arriving
// on one of the session's listeners is adopted: Steam can still dispatch a queued Connecting
// snapshot after the connection was closed. Without a subscriber nobody could accept the
// connection, so it is closed instead. Returns the public handle, or 0.
SteamBridgeSNSConnectionHandle AdoptIncomingConnection(Session& session, const SteamNetConnectionStatusChangedCallback_t& change, SteamBridgeSNSListenSocketHandle listener)
{
    const bool arriving = change.m_eOldState == k_ESteamNetworkingConnectionState_None && change.m_info.m_eState == k_ESteamNetworkingConnectionState_Connecting;
    if (!listener || !arriving) return InvalidHandle;
    SteamNetConnectionInfo_t current{};
    if (!session.sockets->GetConnectionInfo(change.m_hConn, &current)) return InvalidHandle;
    const SteamBridgeSNSConnectionHandle connection = session.callback ? session.connections.Add(change.m_hConn, session.listeners.Transport(listener), listener) : InvalidHandle;
    if (!connection) CloseUnowned(session, change.m_hConn);
    return connection;
}

// Describes a received message under a new lease. Fails when the message belongs
// to a connection without a public handle or no lease can be recorded.
bool LeaseMessage(Session& session, SteamNetworkingMessage_t* message, SteamBridgeSNSMessage& descriptor)
{
    const uint32_t role       = RoleOf(session);
    const uint32_t connection = session.connections.Public(message->m_conn);
    if (!connection || lastLeaseSerial[role] >= LastLeaseSerial) return false;
    const SteamBridgeSNSLease lease = LeaseID(role, ++lastLeaseSerial[role]);
    try
    {
        session.leases.emplace(lease, message);
    }
    catch (...)
    {
        return false;
    }
    descriptor               = {};
    descriptor.lease         = lease;
    descriptor.connection    = connection;
    descriptor.data          = message->m_pData;
    descriptor.bytes         = message->m_cbSize;
    descriptor.userData      = message->m_nConnUserData;
    descriptor.messageNumber = message->m_nMessageNumber;
    descriptor.flags         = message->m_nFlags & k_nSteamNetworkingSend_Reliable;
    descriptor.lane          = message->m_idxLane;
    return true;
}

// Sends a copy of data on a lane other than zero. SendMessages owns the allocated message whether
// or not the send succeeds. number is written only on success.
EResult SendCopyOnLane(Session& session, uint32_t native, uint16 lane, const void* data, uint32_t bytes, int32_t flags, int64& number)
{
    // AllocateMessage takes an int. Steam rejects a larger message on lane zero with the same result.
    if (bytes > k_cbMaxSteamNetworkingSocketsMessageSizeSend) return k_EResultLimitExceeded;
    auto* message = session.utils->AllocateMessage(int(bytes));
    // Nothing reached Steam, so there is no send result.
    if (!message) return k_EResultNone;
    if (bytes) std::memcpy(message->m_pData, data, bytes);
    message->m_conn    = native;
    message->m_nFlags  = flags;
    message->m_idxLane = lane;
    int64 sent{};
    session.sockets->SendMessages(1, &message, &sent, true);
    // A failed send reports the negated EResult in place of the message number.
    if (sent <= 0) return EResult(-sent);
    number = sent;
    return k_EResultOK;
}

SteamBridgeSNSRealTimeStatus ToPublic(const SteamNetConnectionRealTimeStatus_t& native)
{
    SteamBridgeSNSRealTimeStatus status{};
    status.state               = native.m_eState;
    status.ping                = native.m_nPing;
    status.qualityLocal        = native.m_flConnectionQualityLocal;
    status.qualityRemote       = native.m_flConnectionQualityRemote;
    status.sendRate            = native.m_nSendRateBytesPerSecond;
    status.pendingUnreliable   = native.m_cbPendingUnreliable;
    status.pendingReliable     = native.m_cbPendingReliable;
    status.sentUnackedReliable = native.m_cbSentUnackedReliable;
    status.queueTime           = native.m_usecQueueTime;
    return status;
}

SteamBridgeSNSLaneStatus ToPublic(const SteamNetConnectionRealTimeLaneStatus_t& native)
{
    SteamBridgeSNSLaneStatus status{};
    status.queueTime           = native.m_usecQueueTime;
    status.pendingUnreliable   = native.m_cbPendingUnreliable;
    status.pendingReliable     = native.m_cbPendingReliable;
    status.sentUnackedReliable = native.m_cbSentUnackedReliable;
    return status;
}

// Receives on a connection or a poll group. A batch is delivered whole or not at all: when
// one message cannot be leased, the leases already issued are withdrawn and every message
// of the batch is released.
SteamBridgeStatus Receive(HandleTable Session::* table, uint32_t id, SteamBridgeSNSMessage* messages, int32_t capacity, int32_t* count)
{
    if (!count) return SB_INVALID_ARGUMENT;
    *count = 0;
    if (capacity < 0 || (capacity && !messages)) return SB_INVALID_ARGUMENT;
    return WithHandle(table, id, [&](Session& session, uint32_t native) {
        if (!capacity) return SB_OK;
        std::vector<SteamNetworkingMessage_t*> batch;
        try
        {
            batch.resize(capacity);
        }
        catch (...)
        {
            return SB_FAILED;
        }
        const int received = table == &Session::pollGroups ? session.sockets->ReceiveMessagesOnPollGroup(native, batch.data(), capacity) :
                                                             session.sockets->ReceiveMessagesOnConnection(native, batch.data(), capacity);
        if (received < 0) return SB_FAILED;
        int leased = 0;
        while (leased < received && LeaseMessage(session, batch[leased], messages[leased]))
            ++leased;
        if (leased == received)
        {
            *count = received;
            return SB_OK;
        }
        for (int i = 0; i < leased; ++i)
        {
            session.leases.erase(messages[i].lease);
            messages[i] = {};
        }
        for (int i = 0; i < received; ++i)
            batch[i]->Release();
        return SB_FAILED;
    });
}
} // namespace

void sns::StartSession(bool gameServer, ISteamNetworkingSockets* sockets, ISteamNetworkingUtils* utils, uint64_t hostCapabilities)
{
    sessions[gameServer].sockets          = sockets;
    sessions[gameServer].utils            = utils;
    sessions[gameServer].hostCapabilities = hostCapabilities;
}
void sns::StopSession(bool gameServer)
{
    Session& session = sessions[gameServer];
    session.callback = nullptr;
    session.connections.ForEachNative([&](uint32_t native) { CloseUnowned(session, native); });
    session.listeners.ForEachNative([&](uint32_t native) { session.sockets->CloseListenSocket(native); });
    session.pollGroups.ForEachNative([&](uint32_t native) { session.sockets->DestroyPollGroup(native); });
    for (auto& [lease, message] : session.leases)
        message->Release();
    session = {};
}
void sns::OnConnectionStatusChanged(bool gameServer, const SteamNetConnectionStatusChangedCallback_t& change)
{
    Session& session = sessions[gameServer];
    if (!session.sockets) return;
    SteamBridgeSNSEvent event{};
    event.gameServer = gameServer;
    event.oldState   = change.m_eOldState;
    event.info       = ToPublic(session, change.m_info);
    event.connection = session.connections.Public(change.m_hConn);
    if (!event.connection) event.connection = AdoptIncomingConnection(session, change, event.info.listenSocket);
    if (!event.connection || !session.callback) return;
    try
    {
        session.callback(session.callbackUser, &event);
    }
    catch (...)
    {}
}
void sns::OnRelayNetworkStatusChanged(bool gameServer, const SteamRelayNetworkStatus_t& status)
{
    Session& session = sessions[gameServer];
    if (!session.sockets || !session.relayCallback) return;
    SteamBridgeSNSRelayNetworkEvent event{};
    event.gameServer = gameServer;
    event.status     = ToPublic(status);
    try
    {
        session.relayCallback(session.relayCallbackUser, &event);
    }
    catch (...)
    {}
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetCallback(uint32_t gameServer, SteamBridgeSNSCallback callback, void* user)
{
    return WithSession(gameServer, [&](Session& session) {
        session.callback     = callback;
        session.callbackUser = user;
        return SB_OK;
    });
}


SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSCreateListenSocketIP(uint32_t gameServer, const SteamBridgeSNSAddress* address, SteamBridgeSNSListenSocketHandle* listenSocket)
{
    if (!listenSocket) return SB_INVALID_ARGUMENT;
    *listenSocket = InvalidHandle;
    if (!address) return SB_INVALID_ARGUMENT;
    return WithSession(gameServer, [&](Session& session) {
        const HSteamListenSocket native = session.sockets->CreateListenSocketIP(ToNative(*address), 0, nullptr);
        *listenSocket                   = session.listeners.Add(native, SB_SNS_TRANSPORT_IP);
        if (native && !*listenSocket) session.sockets->CloseListenSocket(native);
        return *listenSocket ? SB_OK : SB_FAILED;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSCreateListenSocketP2P(uint32_t gameServer, int32_t virtualPort, SteamBridgeSNSListenSocketHandle* listenSocket)
{
    if (!listenSocket) return SB_INVALID_ARGUMENT;
    *listenSocket = InvalidHandle;
    if (!IsVirtualPort(virtualPort)) return SB_INVALID_ARGUMENT;
    return WithSession(gameServer, [&](Session& session) {
        const HSteamListenSocket native = session.sockets->CreateListenSocketP2P(virtualPort, 0, nullptr);
        *listenSocket                   = session.listeners.Add(native, SB_SNS_TRANSPORT_P2P);
        if (native && !*listenSocket) session.sockets->CloseListenSocket(native);
        return *listenSocket ? SB_OK : SB_FAILED;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetListenSocketAddress(SteamBridgeSNSListenSocketHandle listenSocket, SteamBridgeSNSAddress* address)
{
    if (!address) return SB_INVALID_ARGUMENT;
    *address = {};
    return WithListener(listenSocket, [&](Session& session, uint32_t native) {
        SteamNetworkingIPAddr local{};
        if (!session.sockets->GetListenSocketAddress(native, &local)) return SB_FAILED;
        *address = ToPublic(local);
        return SB_OK;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSCloseListenSocket(SteamBridgeSNSListenSocketHandle listenSocket)
{
    return WithListener(listenSocket, [&](Session& session, uint32_t native) {
        if (!session.sockets->CloseListenSocket(native)) return SB_FAILED;
        session.listeners.Remove(listenSocket);
        session.connections.RemoveAcceptedOn(listenSocket);
        return SB_OK;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSCreatePollGroup(uint32_t gameServer, SteamBridgeSNSPollGroupHandle* group)
{
    if (!group) return SB_INVALID_ARGUMENT;
    *group = InvalidHandle;
    return WithSession(gameServer, [&](Session& session) {
        const HSteamNetPollGroup native = session.sockets->CreatePollGroup();
        *group                          = session.pollGroups.Add(native);
        if (native && !*group) session.sockets->DestroyPollGroup(native);
        return *group ? SB_OK : SB_FAILED;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetConnectionPollGroup(SteamBridgeSNSConnectionHandle connection, SteamBridgeSNSPollGroupHandle group)
{
    return WithConnection(connection, [&](Session& session, uint32_t native) {
        // Group 0 detaches the connection; any other group must be in the connection's session.
        const uint32_t nativeGroup = session.pollGroups.Native(group);
        if (group && !nativeGroup) return SB_INVALID_ARGUMENT;
        return session.sockets->SetConnectionPollGroup(native, nativeGroup) ? SB_OK : SB_FAILED;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSDestroyPollGroup(SteamBridgeSNSPollGroupHandle group)
{
    return WithPollGroup(group, [&](Session& session, uint32_t native) {
        if (!session.sockets->DestroyPollGroup(native)) return SB_FAILED;
        session.pollGroups.Remove(group);
        return SB_OK;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSConnectByIPAddress(uint32_t gameServer, const SteamBridgeSNSAddress* address, SteamBridgeSNSConnectionHandle* connection)
{
    if (!connection) return SB_INVALID_ARGUMENT;
    *connection = InvalidHandle;
    if (!address || gameServer != ClientRole) return SB_INVALID_ARGUMENT;
    return WithSession(gameServer, [&](Session& session) {
        const HSteamNetConnection native = session.sockets->ConnectByIPAddress(ToNative(*address), 0, nullptr);
        *connection                      = session.connections.Add(native, SB_SNS_TRANSPORT_IP);
        if (native && !*connection) CloseUnowned(session, native);
        return *connection ? SB_OK : SB_FAILED;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSConnectP2P(uint32_t gameServer, uint64_t remoteSteamID, int32_t virtualPort, SteamBridgeSNSConnectionHandle* connection)
{
    if (!connection) return SB_INVALID_ARGUMENT;
    *connection = InvalidHandle;
    if (gameServer != ClientRole || !IsVirtualPort(virtualPort) || !CSteamID(uint64(remoteSteamID)).IsValid()) return SB_INVALID_ARGUMENT;
    return WithSession(gameServer, [&](Session& session) {
        SteamNetworkingIdentity remote{};
        remote.SetSteamID64(remoteSteamID);
        const HSteamNetConnection native = session.sockets->ConnectP2P(remote, virtualPort, 0, nullptr);
        *connection                      = session.connections.Add(native, SB_SNS_TRANSPORT_P2P);
        if (native && !*connection) CloseUnowned(session, native);
        return *connection ? SB_OK : SB_FAILED;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSAcceptConnection(SteamBridgeSNSConnectionHandle connection)
{
    return WithConnection(connection, [](Session& session, uint32_t native) {
        return session.sockets->AcceptConnection(native) == k_EResultOK ? SB_OK : SB_FAILED;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSCloseConnection(SteamBridgeSNSConnectionHandle connection, int32_t reason, const char* debug, uint32_t linger)
{
    return WithConnection(connection, [&](Session& session, uint32_t native) {
        if (!session.sockets->CloseConnection(native, reason, debug, linger != 0)) return SB_FAILED;
        session.connections.Remove(connection);
        return SB_OK;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetConnectionInfo(SteamBridgeSNSConnectionHandle connection, SteamBridgeSNSConnectionInfo* info)
{
    if (!info) return SB_INVALID_ARGUMENT;
    *info = {};
    return WithConnection(connection, [&](Session& session, uint32_t native) {
        SteamNetConnectionInfo_t snapshot{};
        if (!session.sockets->GetConnectionInfo(native, &snapshot)) return SB_FAILED;
        *info = ToPublic(session, snapshot);
        return SB_OK;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetConnectionRouteInfo(SteamBridgeSNSConnectionHandle connection, SteamBridgeSNSRouteInfo* info)
{
    if (!info) return SB_INVALID_ARGUMENT;
    *info = {};
    return WithConnection(connection, [&](Session& session, uint32_t native) {
        SteamNetConnectionInfo_t snapshot{};
        if (!session.sockets->GetConnectionInfo(native, &snapshot)) return SB_FAILED;
        *info = ToRouteInfo(session.connections.Transport(connection), snapshot);
        return SB_OK;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetConnectionUserData(SteamBridgeSNSConnectionHandle connection, int64_t userData)
{
    return WithConnection(connection, [&](Session& session, uint32_t native) {
        return session.sockets->SetConnectionUserData(native, userData) ? SB_OK : SB_FAILED;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetConnectionUserData(SteamBridgeSNSConnectionHandle connection, int64_t* userData)
{
    if (!userData) return SB_INVALID_ARGUMENT;
    *userData = 0;
    return WithConnection(connection, [&](Session& session, uint32_t native) {
        *userData = session.sockets->GetConnectionUserData(native);
        return SB_OK;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSConfigureConnectionLanes(SteamBridgeSNSConnectionHandle connection, int32_t laneCount, const int32_t* priorities, const uint16_t* weights)
{
    if (laneCount < 1 || laneCount > SB_SNS_MAX_LANES) return SB_INVALID_ARGUMENT;
    if (weights && std::any_of(weights, weights + laneCount, [](uint16_t weight) { return weight == 0; })) return SB_INVALID_ARGUMENT;
    return WithConnection(connection, [&](Session& session, uint32_t native) {
        // Without the session's own utilities only lane zero can be sent on.
        if (!session.utils) return SB_UNAVAILABLE;
        if (laneCount < session.connections.OutboundLaneCount(connection)) return SB_INVALID_ARGUMENT;
        if (session.sockets->ConfigureConnectionLanes(native, laneCount, priorities, weights) != k_EResultOK) return SB_FAILED;
        session.connections.SetOutboundLaneCount(connection, laneCount);
        return SB_OK;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSendMessageToConnection(SteamBridgeSNSConnectionHandle connection, const void* data, uint32_t bytes, int32_t flags, int32_t* result, int64_t* messageNumber)
{
    if (!result || !messageNumber) return SB_INVALID_ARGUMENT;
    *result        = 0;
    *messageNumber = 0;
    if (bytes && !data) return SB_INVALID_ARGUMENT;
    return WithConnection(connection, [&](Session& session, uint32_t native) {
        int64 number{};
        *result        = session.sockets->SendMessageToConnection(native, data, bytes, flags, &number);
        *messageNumber = number;
        return *result == k_EResultOK ? SB_OK : SB_FAILED;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSendMessageOnLane(SteamBridgeSNSConnectionHandle connection, uint32_t lane, const void* data, uint32_t bytes, int32_t flags, int32_t* result, int64_t* messageNumber)
{
    // Lane zero needs no allocated message, so it works without SB_SNS_CAP_LANES.
    if (lane == 0) return SteamBridge_SNSSendMessageToConnection(connection, data, bytes, flags, result, messageNumber);
    if (!result || !messageNumber) return SB_INVALID_ARGUMENT;
    *result        = 0;
    *messageNumber = 0;
    if (bytes && !data) return SB_INVALID_ARGUMENT;
    return WithConnection(connection, [&](Session& session, uint32_t native) {
        if (!session.utils) return SB_UNAVAILABLE;
        if (lane >= uint32_t(session.connections.OutboundLaneCount(connection))) return SB_INVALID_ARGUMENT;
        int64 number{};
        *result        = SendCopyOnLane(session, native, uint16(lane), data, bytes, flags, number);
        *messageNumber = number;
        return *result == k_EResultOK ? SB_OK : SB_FAILED;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSReceiveMessagesOnConnection(SteamBridgeSNSConnectionHandle connection, SteamBridgeSNSMessage* messages, int32_t capacity, int32_t* count)
{
    return Receive(&Session::connections, connection, messages, capacity, count);
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSReceiveMessagesOnPollGroup(SteamBridgeSNSPollGroupHandle group, SteamBridgeSNSMessage* messages, int32_t capacity, int32_t* count)
{
    return Receive(&Session::pollGroups, group, messages, capacity, count);
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSReleaseMessages(const SteamBridgeSNSLease* leases, int32_t count)
{
    if (count < 0 || (count && !leases)) return SB_INVALID_ARGUMENT;
    // Validate the whole list before releasing anything.
    if (!std::all_of(leases, leases + count, WasIssued)) return SB_INVALID_ARGUMENT;
    // Leases already released, or collected by a session shutdown, are no longer recorded.
    for (int32_t i = 0; i < count; ++i)
    {
        auto lease = sessions[LeaseRole(leases[i])].leases.extract(leases[i]);
        if (lease) lease.mapped()->Release();
    }
    return SB_OK;
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetConnectionRealTimeStatus(SteamBridgeSNSConnectionHandle connection, SteamBridgeSNSRealTimeStatus* status)
{
    return SteamBridge_SNSGetConnectionRealTimeStatusWithLanes(connection, status, 0, nullptr);
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetConnectionRealTimeStatusWithLanes(SteamBridgeSNSConnectionHandle connection, SteamBridgeSNSRealTimeStatus* status, int32_t laneCount, SteamBridgeSNSLaneStatus* lanes)
{
    // Clear every output the caller supplied before rejecting any argument.
    const bool validLanes = laneCount >= 0 && laneCount <= SB_SNS_MAX_LANES && (laneCount == 0 || lanes);
    if (status) *status = {};
    if (validLanes) std::fill_n(lanes, laneCount, SteamBridgeSNSLaneStatus{});
    if (!status || !validLanes) return SB_INVALID_ARGUMENT;
    return WithConnection(connection, [&](Session& session, uint32_t native) {
        if (laneCount > session.connections.OutboundLaneCount(connection)) return SB_INVALID_ARGUMENT;
        std::vector<SteamNetConnectionRealTimeLaneStatus_t> nativeLanes;
        try
        {
            nativeLanes.resize(size_t(laneCount));
        }
        catch (...)
        {
            return SB_FAILED;
        }
        SteamNetConnectionRealTimeStatus_t realTime{};
        if (session.sockets->GetConnectionRealTimeStatus(native, &realTime, laneCount, laneCount ? nativeLanes.data() : nullptr) != k_EResultOK) return SB_FAILED;
        *status = ToPublic(realTime);
        std::transform(nativeLanes.begin(), nativeLanes.end(), lanes, [](const auto& lane) { return ToPublic(lane); });
        return SB_OK;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetConnectionConfigValue(SteamBridgeSNSConnectionHandle connection, SteamBridgeSNSConfigKey key, int32_t value)
{
    if (!IsAllowedConfigKey(key)) return SB_INVALID_ARGUMENT;
    return WithConnection(connection, [&](Session& session, uint32_t native) {
        return SetConfigValue(session, k_ESteamNetworkingConfig_Connection, native, key, value);
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetListenSocketConfigValue(SteamBridgeSNSListenSocketHandle listenSocket, SteamBridgeSNSConfigKey key, int32_t value)
{
    if (!IsAllowedConfigKey(key)) return SB_INVALID_ARGUMENT;
    return WithListener(listenSocket, [&](Session& session, uint32_t native) {
        return SetConfigValue(session, k_ESteamNetworkingConfig_ListenSocket, native, key, value);
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetConnectionConfigValue(SteamBridgeSNSConnectionHandle connection, SteamBridgeSNSConfigKey key, int32_t* value, uint32_t* inherited)
{
    if (!value || !inherited) return SB_INVALID_ARGUMENT;
    *value     = 0;
    *inherited = 0;
    if (!IsAllowedConfigKey(key)) return SB_INVALID_ARGUMENT;
    return WithConnection(connection, [&](Session& session, uint32_t native) -> SteamBridgeStatus {
        if (!session.utils) return SB_UNAVAILABLE;
        bool       isInherited = false;
        const auto status      = ReadConfigValue(*session.utils, k_ESteamNetworkingConfig_Connection, intptr_t(native), key, *value, isInherited);
        *inherited             = isInherited;
        return status;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetGlobalConfigValueInt32(SteamBridgeSNSGlobalConfigKey key, int32_t value)
{
    return SetGlobalConfigValue(key, k_ESteamNetworkingConfig_Int32, &value);
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetGlobalConfigValueFloat(SteamBridgeSNSGlobalConfigKey key, float value)
{
    return SetGlobalConfigValue(key, k_ESteamNetworkingConfig_Float, &value);
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetGlobalConfigValueInt32(SteamBridgeSNSGlobalConfigKey key, int32_t* value)
{
    if (!value) return SB_INVALID_ARGUMENT;
    *value = 0;
    return GetGlobalConfigValue(key, *value);
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetGlobalConfigValueFloat(SteamBridgeSNSGlobalConfigKey key, float* value)
{
    if (!value) return SB_INVALID_ARGUMENT;
    *value = 0;
    return GetGlobalConfigValue(key, *value);
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetDetailedConnectionStatus(SteamBridgeSNSConnectionHandle connection, char* text, uint32_t capacity, uint32_t* bytes)
{
    if (!bytes) return SB_INVALID_ARGUMENT;
    *bytes = 0;
    if (capacity > uint32_t(INT32_MAX) || (capacity && !text)) return SB_INVALID_ARGUMENT;
    if (capacity) text[0] = 0;
    return WithConnection(connection, [&](Session& session, uint32_t native) {
        // -1 is an unknown connection, 0 a complete copy, and more the size the text needs.
        const int needed = session.sockets->GetDetailedConnectionStatus(native, capacity ? text : nullptr, int(capacity));
        if (needed < 0) return SB_FAILED;
        if (capacity) text[capacity - 1] = 0;
        *bytes = needed ? uint32_t(needed) : uint32_t(std::strlen(text) + 1);
        return SB_OK;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetConnectionName(SteamBridgeSNSConnectionHandle connection, const char* name)
{
    if (!name) return SB_INVALID_ARGUMENT;
    return WithConnection(connection, [&](Session& session, uint32_t native) {
        session.sockets->SetConnectionName(native, name);
        return SB_OK;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSAddressToString(const SteamBridgeSNSAddress* address, uint32_t withPort, char* text, uint32_t capacity)
{
    if (!text || capacity < SB_SNS_ADDRESS_STRING_BYTES) return SB_INVALID_ARGUMENT;
    text[0] = 0;
    if (!address) return SB_INVALID_ARGUMENT;
    ISteamNetworkingUtils* utils = AnyUtils();
    if (!utils) return SB_UNAVAILABLE;
    utils->SteamNetworkingIPAddr_ToString(ToNative(*address), text, capacity, withPort != 0);
    return SB_OK;
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSAddressFromString(const char* text, SteamBridgeSNSAddress* address, uint32_t* hasPort)
{
    if (!address || !hasPort) return SB_INVALID_ARGUMENT;
    *address       = {};
    *hasPort       = 0;
    bool portGiven = false;
    if (!text || !sns::ParseIPLiteral(text, *address, portGiven)) return SB_INVALID_ARGUMENT;
    *hasPort = portGiven;
    return SB_OK;
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSCreateSocketPair(uint32_t gameServer, SteamBridgeSNSConnectionHandle* first, SteamBridgeSNSConnectionHandle* second)
{
    if (!first || !second) return SB_INVALID_ARGUMENT;
    *first = *second = InvalidHandle;
    if (first == second) return SB_INVALID_ARGUMENT;
    return WithSession(gameServer, [&](Session& session) {
        HSteamNetConnection nativeFirst{}, nativeSecond{};
        if (!session.sockets->CreateSocketPair(&nativeFirst, &nativeSecond, false, nullptr, nullptr)) return SB_FAILED;
        *first  = session.connections.Add(nativeFirst, SB_SNS_TRANSPORT_SOCKET_PAIR);
        *second = session.connections.Add(nativeSecond, SB_SNS_TRANSPORT_SOCKET_PAIR);
        if (*first && *second) return SB_OK;
        CloseUnowned(session, nativeFirst);
        CloseUnowned(session, nativeSecond);
        session.connections.Remove(*first);
        session.connections.Remove(*second);
        *first = *second = InvalidHandle;
        return SB_FAILED;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetCapabilities(uint32_t gameServer, uint64_t* capabilities)
{
    if (!capabilities) return SB_INVALID_ARGUMENT;
    *capabilities = 0;
    return WithSession(gameServer, [&](const Session& session) {
        *capabilities = CapabilityBits(session);
        return SB_OK;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSInitAuthentication(uint32_t gameServer, SteamBridgeSNSAuthenticationStatus* status)
{
    if (!status) return SB_INVALID_ARGUMENT;
    *status = {};
    return WithSession(gameServer, [&](Session& session) {
        // InitAuthentication returns the availability; the details come with the status query.
        session.sockets->InitAuthentication();
        return ReadAuthenticationStatus(session, *status);
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetAuthenticationStatus(uint32_t gameServer, SteamBridgeSNSAuthenticationStatus* status)
{
    if (!status) return SB_INVALID_ARGUMENT;
    *status = {};
    return WithSession(gameServer, [&](Session& session) { return ReadAuthenticationStatus(session, *status); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSInitRelayNetworkAccess(uint32_t gameServer, SteamBridgeSNSRelayNetworkStatus* status)
{
    if (!status) return SB_INVALID_ARGUMENT;
    *status = {};
    return WithUtilsSession(gameServer, [&](Session& session) {
        session.utils->InitRelayNetworkAccess();
        return ReadRelayNetworkStatus(session, *status);
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetRelayNetworkStatus(uint32_t gameServer, SteamBridgeSNSRelayNetworkStatus* status)
{
    if (!status) return SB_INVALID_ARGUMENT;
    *status = {};
    return WithUtilsSession(gameServer, [&](Session& session) { return ReadRelayNetworkStatus(session, *status); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetRelayNetworkCallback(uint32_t gameServer, SteamBridgeSNSRelayNetworkCallback callback, void* user)
{
    return WithUtilsSession(gameServer, [&](Session& session) {
        session.relayCallback     = callback;
        session.relayCallbackUser = user;
        return SB_OK;
    });
}
