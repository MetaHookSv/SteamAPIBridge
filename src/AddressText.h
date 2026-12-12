#pragma once
#include <SteamAPIBridge.h>
#include <string_view>

namespace sns
{
// Parses an IP literal: a.b.c.d, a.b.c.d:port, a bare IPv6 address, [ipv6] or [ipv6]:port.
// IPv4 becomes ::ffff:a.b.c.d. hasPort tells whether the text named a port; a bare IPv6 address
// never does. Host names, scope IDs, surrounding spaces, IPv4 octets with leading zeros and ports
// above 65535 are refused.
bool ParseIPLiteral(std::string_view text, SteamBridgeSNSAddress& address, bool& hasPort);
} // namespace sns
