#pragma once
class ISteamNetworkingSockets;
class ISteamNetworkingUtils;
struct SteamNetConnectionStatusChangedCallback_t;
namespace sns
{
void Start(bool server, ISteamNetworkingSockets* sockets, ISteamNetworkingUtils* utils);
void Stop(bool server);
void OnStatus(bool server, const SteamNetConnectionStatusChangedCallback_t& change);
} // namespace sns
