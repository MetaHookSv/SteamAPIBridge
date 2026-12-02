#pragma once
class ISteamNetworkingSockets;
class ISteamNetworkingUtils;
struct SteamNetConnectionStatusChangedCallback_t;

// SteamNetworkingSockets IP transport (SteamBridge_SNS*) of the host's client and game server
// sessions. Host.cpp drives these from the session's lifetime and callback dispatch.
namespace sns
{
// Called after the session initialized; sockets may be NULL, which leaves SNS unavailable.
void StartSession(bool gameServer, ISteamNetworkingSockets* sockets, ISteamNetworkingUtils* utils);
// Called before the session's callbacks are unregistered: closes the connections and
// listen sockets, destroys the poll groups and releases every leased message.
void StopSession(bool gameServer);
void OnConnectionStatusChanged(bool gameServer, const SteamNetConnectionStatusChangedCallback_t& change);
} // namespace sns
