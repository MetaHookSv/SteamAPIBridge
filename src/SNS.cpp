#include "SNS.h"
#include <SteamAPIBridge.h>
#include <steam/steam_api.h>
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <unordered_map>
#include <vector>

static_assert(sizeof(SteamBridgeSNSAddress) == 18 && offsetof(SteamBridgeSNSAddress, port) == 16);
static_assert(sizeof(SteamBridgeSNSConnectionInfo) == 168 && offsetof(SteamBridgeSNSConnectionInfo, debug) == 38);
static_assert(sizeof(SteamBridgeSNSEvent) == 184 && offsetof(SteamBridgeSNSEvent, info) == 16);
static_assert(sizeof(SteamBridgeSNSMessage) == 48 && offsetof(SteamBridgeSNSMessage, data) == 24 && offsetof(SteamBridgeSNSMessage, bytes) == 32);
static_assert(sizeof(SteamBridgeSNSRealTimeStatus) == 40 && offsetof(SteamBridgeSNSRealTimeStatus, sendRate) == 24);
static_assert(SB_SNS_DEBUG_BYTES == k_cchSteamNetworkingMaxConnectionCloseReason);

namespace
{
// All three kinds share a public ID sequence. Never recycle an ID across session restarts.
uint32_t lastHandle{};
uint64_t lastLease[2]{};
struct Entry
{
    uint32_t native, listen;
};
struct Handles
{
    std::unordered_map<uint32_t, Entry>    entries;
    std::unordered_map<uint32_t, uint32_t> byNative;
    uint32_t                               Add(uint32_t native, uint32_t listen = 0)
    {
        if (!native || lastHandle == UINT32_MAX) return 0;
        const auto id = ++lastHandle;
        try
        {
            entries.emplace(id, Entry{native, listen});
            if (byNative.emplace(native, id).second) return id;
        }
        catch (...)
        {}
        entries.erase(id);
        return 0;
    }
    uint32_t Native(uint32_t id) const
    {
        auto it = entries.find(id);
        return it == entries.end() ? 0 : it->second.native;
    }
    uint32_t Public(uint32_t native) const
    {
        auto it = byNative.find(native);
        return it == byNative.end() ? 0 : it->second;
    }
    void Remove(uint32_t id)
    {
        byNative.erase(Native(id));
        entries.erase(id);
    }
};
struct Session
{
    ISteamNetworkingSockets*                                sockets{};
    ISteamNetworkingUtils*                                  utils{};
    Handles                                                 connections, listeners, groups;
    std::unordered_map<uint64_t, SteamNetworkingMessage_t*> leases;
    SteamBridgeSNSCallback                                  callback{};
    void*                                                   user{};
} sessions[2];

template <class F> SteamBridgeStatus WithSession(uint32_t role, F fn)
{
    if (role > 1) return SB_INVALID_ARGUMENT;
    auto& s = sessions[role];
    if (!s.sockets) return SB_UNAVAILABLE;
    return fn(s);
}
template <class F> SteamBridgeStatus WithHandle(uint32_t role, Handles Session::* handles, uint32_t id, F fn)
{
    return WithSession(role, [&](Session& s) {
        auto native = (s.*handles).Native(id);
        return native ? fn(s, native) : SB_INVALID_ARGUMENT;
    });
}
SteamNetworkingIPAddr NativeAddress(const SteamBridgeSNSAddress& address)
{
    SteamNetworkingIPAddr native;
    native.SetIPv6(address.ipv6, address.port);
    return native;
}
SteamBridgeSNSAddress Address(const SteamNetworkingIPAddr& native)
{
    SteamBridgeSNSAddress address{};
    std::memcpy(address.ipv6, native.m_ipv6, sizeof(address.ipv6));
    address.port = native.m_port;
    return address;
}
SteamBridgeSNSConnectionInfo Info(const Session& s, const SteamNetConnectionInfo_t& native)
{
    SteamBridgeSNSConnectionInfo info{};
    info.peerSteamID = native.m_identityRemote.GetSteamID64();
    info.listen      = s.listeners.Public(native.m_hListenSocket);
    info.state       = native.m_eState;
    info.endReason   = native.m_eEndReason;
    info.peer        = Address(native.m_addrRemote);
    std::memcpy(info.debug, native.m_szEndDebug, strnlen(native.m_szEndDebug, sizeof(info.debug) - 1));
    return info;
}
void Close(ISteamNetworkingSockets& sockets, uint32_t native)
{
    sockets.CloseConnection(native, 0, nullptr, false);
}
bool Allowed(int32_t key)
{
    switch (key)
    {
        case k_ESteamNetworkingConfig_SendBufferSize:
        case k_ESteamNetworkingConfig_RecvBufferSize:
        case k_ESteamNetworkingConfig_RecvBufferMessages:
        case k_ESteamNetworkingConfig_RecvMaxMessageSize:
        case k_ESteamNetworkingConfig_SendRateMin:
        case k_ESteamNetworkingConfig_SendRateMax:
        case k_ESteamNetworkingConfig_TimeoutInitial:
        case k_ESteamNetworkingConfig_TimeoutConnected:
        case k_ESteamNetworkingConfig_NagleTime: return true;
        default: return false;
    }
}
} // namespace

void sns::Start(bool server, ISteamNetworkingSockets* sockets, ISteamNetworkingUtils* utils)
{
    sessions[server].sockets = sockets;
    sessions[server].utils   = utils;
}
void sns::Stop(bool server)
{
    auto& s    = sessions[server];
    s.callback = nullptr;
    for (const auto& [id, entry] : s.connections.entries) Close(*s.sockets, entry.native);
    for (const auto& [id, entry] : s.listeners.entries) s.sockets->CloseListenSocket(entry.native);
    for (const auto& [id, entry] : s.groups.entries) s.sockets->DestroyPollGroup(entry.native);
    for (auto& [lease, message] : s.leases) message->Release();
    s = {};
}
void sns::OnStatus(bool server, const SteamNetConnectionStatusChangedCallback_t& change)
{
    auto& s = sessions[server];
    if (!s.sockets) return;
    SteamBridgeSNSEvent event{};
    event.gameServer = server;
    event.oldState   = change.m_eOldState;
    event.info       = Info(s, change.m_info);
    event.connection = s.connections.Public(change.m_hConn);
    if (!event.connection)
    {
        // Adopt only a live incoming connection on a listener we own. Steam can dispatch
        // a queued Connecting snapshot after the application has already closed the handle.
        if (!event.info.listen || change.m_eOldState != k_ESteamNetworkingConnectionState_None ||
            change.m_info.m_eState != k_ESteamNetworkingConnectionState_Connecting) return;
        SteamNetConnectionInfo_t current{};
        if (!s.sockets->GetConnectionInfo(change.m_hConn, &current)) return;
        if (s.callback) event.connection = s.connections.Add(change.m_hConn, event.info.listen);
        if (!event.connection)
        {
            Close(*s.sockets, change.m_hConn);
            return;
        }
    }
    if (s.callback)
    {
        try
        {
            s.callback(s.user, &event);
        }
        catch (...)
        {}
    }
}

namespace
{
SteamBridgeStatus Receive(uint32_t role, bool poll, uint32_t id, SteamBridgeSNSMessage* messages, int32_t capacity, int32_t* count)
{
    if (!count) return SB_INVALID_ARGUMENT;
    *count = 0;
    if (capacity < 0 || (capacity && !messages)) return SB_INVALID_ARGUMENT;
    return WithHandle(role, poll ? &Session::groups : &Session::connections, id, [&](Session& s, uint32_t native) {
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
        int n = poll ? s.sockets->ReceiveMessagesOnPollGroup(native, batch.data(), capacity) :
                       s.sockets->ReceiveMessagesOnConnection(native, batch.data(), capacity);
        if (n < 0) return SB_FAILED;
        for (int i = 0; i < n; ++i)
        {
            auto* m          = batch[i];
            auto  connection = s.connections.Public(m->m_conn);
            if (connection && lastLease[role] < (UINT64_MAX >> 1))
            {
                auto lease = (++lastLease[role] << 1) | role;
                try
                {
                    s.leases.emplace(lease, m);
                    auto& out         = messages[i];
                    out               = {};
                    out.lease         = lease;
                    out.connection    = connection;
                    out.bytes         = m->m_cbSize;
                    out.data          = m->m_pData;
                    out.userData      = m->m_nConnUserData;
                    out.flags         = m->m_nFlags & k_nSteamNetworkingSend_Reliable;
                    out.messageNumber = m->m_nMessageNumber;
                    continue;
                }
                catch (...)
                {}
            }
            // No partial batch escapes on failure.
            for (int j = 0; j < i; ++j)
            {
                s.leases.erase(messages[j].lease);
                messages[j] = {};
            }
            for (int j = 0; j < n; ++j) batch[j]->Release();
            return SB_FAILED;
        }
        *count = n;
        return SB_OK;
    });
}
} // namespace
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetCallback(uint32_t gameServer, SteamBridgeSNSCallback callback, void* user)
{
    return WithSession(gameServer, [&](Session& s) {
        s.callback = callback;
        s.user     = user;
        return SB_OK;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSCreateListenSocketIP(uint32_t gameServer, const SteamBridgeSNSAddress* address, uint32_t* listen)
{
    if (!listen) return SB_INVALID_ARGUMENT;
    *listen = 0;
    if (!address) return SB_INVALID_ARGUMENT;
    return WithSession(gameServer, [&](Session& s) {
        auto native = s.sockets->CreateListenSocketIP(NativeAddress(*address), 0, nullptr);
        *listen     = s.listeners.Add(native);
        if (native && !*listen) s.sockets->CloseListenSocket(native);
        return *listen ? SB_OK : SB_FAILED;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetListenSocketAddress(uint32_t gameServer, uint32_t listen, SteamBridgeSNSAddress* address)
{
    if (!address) return SB_INVALID_ARGUMENT;
    *address = {};
    return WithHandle(gameServer, &Session::listeners, listen, [&](Session& s, uint32_t native) {
        SteamNetworkingIPAddr ip{};
        if (!s.sockets->GetListenSocketAddress(native, &ip)) return SB_FAILED;
        *address = Address(ip);
        return SB_OK;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSCloseListenSocket(uint32_t gameServer, uint32_t listen)
{
    return WithHandle(gameServer, &Session::listeners, listen, [&](Session& s, uint32_t native) {
        if (!s.sockets->CloseListenSocket(native)) return SB_FAILED;
        s.listeners.Remove(listen);
        std::erase_if(s.connections.entries, [&](const auto& item) {
            if (item.second.listen != listen) return false;
            s.connections.byNative.erase(item.second.native);
            return true;
        });
        return SB_OK;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSCreatePollGroup(uint32_t gameServer, uint32_t* group)
{
    if (!group) return SB_INVALID_ARGUMENT;
    *group = 0;
    return WithSession(gameServer, [&](Session& s) {
        auto native = s.sockets->CreatePollGroup();
        *group      = s.groups.Add(native);
        if (native && !*group) s.sockets->DestroyPollGroup(native);
        return *group ? SB_OK : SB_FAILED;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetConnectionPollGroup(uint32_t gameServer, uint32_t connection, uint32_t group)
{
    return WithHandle(gameServer, &Session::connections, connection, [&](Session& s, uint32_t native) {
        auto poll = s.groups.Native(group);
        if (group && !poll) return SB_INVALID_ARGUMENT;
        return s.sockets->SetConnectionPollGroup(native, poll) ? SB_OK : SB_FAILED;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSDestroyPollGroup(uint32_t gameServer, uint32_t group)
{
    return WithHandle(gameServer, &Session::groups, group, [&](Session& s, uint32_t native) {
        if (!s.sockets->DestroyPollGroup(native)) return SB_FAILED;
        s.groups.Remove(group);
        return SB_OK;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSConnectByIPAddress(uint32_t gameServer, const SteamBridgeSNSAddress* address, uint32_t* connection)
{
    if (!connection) return SB_INVALID_ARGUMENT;
    *connection = 0;
    if (!address || gameServer) return SB_INVALID_ARGUMENT;
    return WithSession(gameServer, [&](Session& s) {
        auto native = s.sockets->ConnectByIPAddress(NativeAddress(*address), 0, nullptr);
        *connection = s.connections.Add(native);
        if (native && !*connection) Close(*s.sockets, native);
        return *connection ? SB_OK : SB_FAILED;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSAcceptConnection(uint32_t gameServer, uint32_t connection)
{
    return WithHandle(gameServer, &Session::connections, connection, [](Session& s, uint32_t native) {
        return s.sockets->AcceptConnection(native) == k_EResultOK ? SB_OK : SB_FAILED;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSCloseConnection(uint32_t gameServer, uint32_t connection, int32_t reason, const char* debug, uint32_t linger)
{
    return WithHandle(gameServer, &Session::connections, connection, [&](Session& s, uint32_t native) {
        if (!s.sockets->CloseConnection(native, reason, debug, linger != 0)) return SB_FAILED;
        s.connections.Remove(connection);
        return SB_OK;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetConnectionInfo(uint32_t gameServer, uint32_t connection, SteamBridgeSNSConnectionInfo* info)
{
    if (!info) return SB_INVALID_ARGUMENT;
    *info = {};
    return WithHandle(gameServer, &Session::connections, connection, [&](Session& s, uint32_t native) {
        SteamNetConnectionInfo_t snapshot{};
        if (!s.sockets->GetConnectionInfo(native, &snapshot)) return SB_FAILED;
        *info = Info(s, snapshot);
        return SB_OK;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetConnectionUserData(uint32_t gameServer, uint32_t connection, int64_t userData)
{
    return WithHandle(gameServer, &Session::connections, connection, [&](Session& s, uint32_t native) {
        return s.sockets->SetConnectionUserData(native, userData) ? SB_OK : SB_FAILED;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetConnectionUserData(uint32_t gameServer, uint32_t connection, int64_t* userData)
{
    if (!userData) return SB_INVALID_ARGUMENT;
    *userData = 0;
    return WithHandle(gameServer, &Session::connections, connection, [&](Session& s, uint32_t native) {
        *userData = s.sockets->GetConnectionUserData(native);
        return SB_OK;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSendMessageToConnection(uint32_t gameServer, uint32_t connection, const void* data, uint32_t bytes, int32_t flags, int32_t* result, int64_t* messageNumber)
{
    if (!result || !messageNumber) return SB_INVALID_ARGUMENT;
    *result        = 0;
    *messageNumber = 0;
    if (bytes && !data) return SB_INVALID_ARGUMENT;
    return WithHandle(gameServer, &Session::connections, connection, [&](Session& s, uint32_t native) {
        int64 number{};
        *result        = s.sockets->SendMessageToConnection(native, data, bytes, flags, &number);
        *messageNumber = number;
        return *result == k_EResultOK ? SB_OK : SB_FAILED;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSReceiveMessagesOnConnection(uint32_t gameServer, uint32_t connection, SteamBridgeSNSMessage* messages, int32_t capacity, int32_t* count)
{
    return Receive(gameServer, false, connection, messages, capacity, count);
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSReceiveMessagesOnPollGroup(uint32_t gameServer, uint32_t group, SteamBridgeSNSMessage* messages, int32_t capacity, int32_t* count)
{
    return Receive(gameServer, true, group, messages, capacity, count);
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSReleaseMessages(uint32_t gameServer, const uint64_t* leases, int32_t count)
{
    if (gameServer > 1 || count < 0 || (count && !leases)) return SB_INVALID_ARGUMENT;
    auto& s = sessions[gameServer];
    for (int32_t i = 0; i < count; ++i)
    {
        auto lease = leases[i];
        if (lease < 2 || (lease & 1) != gameServer || (lease >> 1) > lastLease[gameServer]) return SB_INVALID_ARGUMENT;
    }
    for (int32_t i = 0; i < count; ++i)
    {
        auto entry = s.leases.extract(leases[i]);
        if (entry) entry.mapped()->Release();
    }
    return SB_OK;
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetConnectionRealTimeStatus(uint32_t gameServer, uint32_t connection, SteamBridgeSNSRealTimeStatus* status)
{
    if (!status) return SB_INVALID_ARGUMENT;
    *status = {};
    return WithHandle(gameServer, &Session::connections, connection, [&](Session& s, uint32_t native) {
        SteamNetConnectionRealTimeStatus_t rt{};
        if (s.sockets->GetConnectionRealTimeStatus(native, &rt, 0, nullptr) != k_EResultOK) return SB_FAILED;
        status->state               = rt.m_eState;
        status->ping                = rt.m_nPing;
        status->qualityLocal        = rt.m_flConnectionQualityLocal;
        status->qualityRemote       = rt.m_flConnectionQualityRemote;
        status->sendRate            = rt.m_nSendRateBytesPerSecond;
        status->pendingUnreliable   = rt.m_cbPendingUnreliable;
        status->pendingReliable     = rt.m_cbPendingReliable;
        status->sentUnackedReliable = rt.m_cbSentUnackedReliable;
        status->queueTime           = rt.m_usecQueueTime;
        return SB_OK;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetConfigValue(uint32_t gameServer, uint32_t scope, uint32_t handle, int32_t key, int32_t value)
{
    if (!Allowed(key) || (scope != SB_SNS_SCOPE_CONNECTION && scope != SB_SNS_SCOPE_LISTEN_SOCKET)) return SB_INVALID_ARGUMENT;
    return WithHandle(gameServer, scope == SB_SNS_SCOPE_CONNECTION ? &Session::connections : &Session::listeners, handle, [&](Session& s, uint32_t native) {
        if (!s.utils) return SB_UNAVAILABLE;
        return s.utils->SetConfigValue(ESteamNetworkingConfigValue(key), ESteamNetworkingConfigScope(scope), intptr_t(native), k_ESteamNetworkingConfig_Int32, &value) ? SB_OK : SB_FAILED;
    });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSCreateSocketPair(uint32_t gameServer, uint32_t* first, uint32_t* second)
{
    if (!first || !second) return SB_INVALID_ARGUMENT;
    *first = *second = 0;
    if (first == second) return SB_INVALID_ARGUMENT;
    return WithSession(gameServer, [&](Session& s) {
        HSteamNetConnection a{}, b{};
        if (!s.sockets->CreateSocketPair(&a, &b, false, nullptr, nullptr)) return SB_FAILED;
        *first  = s.connections.Add(a);
        *second = s.connections.Add(b);
        if (*first && *second) return SB_OK;
        Close(*s.sockets, a);
        Close(*s.sockets, b);
        s.connections.Remove(*first);
        s.connections.Remove(*second);
        *first = *second = 0;
        return SB_FAILED;
    });
}
