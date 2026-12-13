#pragma once
#include <cstdint>
class ISteamNetworkingSockets;
class ISteamNetworkingUtils;
struct SteamNetConnectionStatusChangedCallback_t;
struct SteamRelayNetworkStatus_t;

// SteamNetworkingSockets IP and P2P transport (SteamBridge_SNS*) of the host's client and game
// server sessions. Host.cpp drives these from the session's lifetime and callback dispatch.
namespace sns
{
// Called after the session initialized; sockets may be NULL, which leaves SNS unavailable.
// hostCapabilities are the SB_SNS_CAP_* bits the session provides outside SteamNetworkingSockets,
// such as session tickets; SteamBridge_SNSGetCapabilities reports them with its own.
void StartSession(bool gameServer, ISteamNetworkingSockets* sockets, ISteamNetworkingUtils* utils, uint64_t hostCapabilities);
// Called before the session's callbacks are unregistered: closes the connections and
// listen sockets, destroys the poll groups and releases every leased message.
void StopSession(bool gameServer);
void OnConnectionStatusChanged(bool gameServer, const SteamNetConnectionStatusChangedCallback_t& change);
void OnRelayNetworkStatusChanged(bool gameServer, const SteamRelayNetworkStatus_t& status);
} // namespace sns
