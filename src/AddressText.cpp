#include "AddressText.h"
#include <algorithm>
#include <cstdint>
#include <optional>

namespace
{
constexpr uint32_t         MaxPort          = 65535;
constexpr size_t           MaxPortDigits    = 5;
constexpr uint32_t         MaxOctet         = 255;
constexpr size_t           MaxOctetDigits   = 3;
constexpr size_t           MaxGroupDigits   = 4;
constexpr int              IPv4Octets       = 4;
constexpr int              IPv6Groups       = 8;
constexpr size_t           AddressBytes     = sizeof(SteamBridgeSNSAddress::ipv6);
constexpr int              IPv4MappedPrefix = 10;   // ::ffff:a.b.c.d has 10 zero bytes,
constexpr uint8_t          IPv4MappedMarker = 0xff; // then two of these, then the IPv4 address.
constexpr std::string_view Compression      = "::";
constexpr auto             npos             = std::string_view::npos;

bool IsDecimalDigit(char c) { return c >= '0' && c <= '9'; }
int  HexDigitValue(char c)
{
    if (IsDecimalDigit(c)) return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
// Some parsers read a number with a leading zero as octal.
bool HasLeadingZero(std::string_view digits) { return digits.size() > 1 && digits[0] == '0'; }

// Parses 1 to maxDigits decimal digits whose value is at most max.
bool ParseDecimal(std::string_view text, size_t maxDigits, uint32_t max, uint32_t& value)
{
    if (text.empty() || text.size() > maxDigits) return false;
    value = 0;
    for (char c : text)
    {
        if (!IsDecimalDigit(c)) return false;
        value = value * 10 + uint32_t(c - '0');
    }
    return value <= max;
}
// Parses 1 to MaxGroupDigits hexadecimal digits of an IPv6 group.
bool ParseGroup(std::string_view text, uint16_t& group)
{
    if (text.empty() || text.size() > MaxGroupDigits) return false;
    group = 0;
    for (char c : text)
    {
        const int digit = HexDigitValue(c);
        if (digit < 0) return false;
        group = uint16_t(group << 4 | digit);
    }
    return true;
}
// Parses a.b.c.d, refusing octets with leading zeros.
bool ParseIPv4(std::string_view text, uint8_t (&octets)[IPv4Octets])
{
    for (int i = 0; i < IPv4Octets; ++i)
    {
        const bool   last = i + 1 == IPv4Octets;
        const size_t end  = last ? text.size() : text.find('.');
        if (end == npos) return false; // A dot is missing.
        const std::string_view octet = text.substr(0, end);
        uint32_t               value = 0;
        if (HasLeadingZero(octet) || !ParseDecimal(octet, MaxOctetDigits, MaxOctet, value)) return false;
        octets[i] = uint8_t(value);
        text.remove_prefix(last ? end : end + 1);
    }
    return true;
}
// Stores count groups as bytes. gap is the number of groups before "::", or -1 without one: the
// groups after it move to the end, and the groups it stands for stay zero.
void ExpandGroups(const uint16_t (&groups)[IPv6Groups], int count, int gap, uint8_t (&bytes)[AddressBytes])
{
    const int head = gap < 0 ? count : gap;
    uint16_t  expanded[IPv6Groups]{};
    for (int i = 0; i < head; ++i)
        expanded[i] = groups[i];
    for (int i = head; i < count; ++i)
        expanded[IPv6Groups - (count - i)] = groups[i];
    for (int i = 0; i < IPv6Groups; ++i)
    {
        bytes[2 * i]     = uint8_t(expanded[i] >> 8);
        bytes[2 * i + 1] = uint8_t(expanded[i]);
    }
}
// Parses eight groups, or fewer around one "::" that stands for at least one zero group. The
// last two groups may be written as a dotted IPv4 address.
bool ParseIPv6(std::string_view text, uint8_t (&bytes)[AddressBytes])
{
    uint16_t groups[IPv6Groups]{};
    int      count = 0;
    int      gap   = -1;
    if (text.starts_with(Compression))
    {
        gap = 0;
        text.remove_prefix(Compression.size());
    }
    while (!text.empty())
    {
        const size_t           end   = std::min(text.find(':'), text.size());
        const std::string_view token = text.substr(0, end);
        if (token.find('.') != npos)
        {
            uint8_t octets[IPv4Octets];
            if (end != text.size() || count + 2 > IPv6Groups || !ParseIPv4(token, octets)) return false;
            groups[count++] = uint16_t(octets[0] << 8 | octets[1]);
            groups[count++] = uint16_t(octets[2] << 8 | octets[3]);
            break;
        }
        if (count == IPv6Groups || !ParseGroup(token, groups[count++])) return false;
        if (end == text.size()) break;
        text.remove_prefix(end + 1);
        if (text.starts_with(':'))
        {
            if (gap >= 0) return false;
            gap = count;
            text.remove_prefix(1);
        }
        else if (text.empty())
            return false; // A single trailing colon.
    }
    if (gap < 0 ? count != IPv6Groups : count == IPv6Groups) return false;
    ExpandGroups(groups, count, gap, bytes);
    return true;
}
bool ParseIPv4Mapped(std::string_view text, uint8_t (&bytes)[AddressBytes])
{
    uint8_t octets[IPv4Octets];
    if (!ParseIPv4(text, octets)) return false;
    bytes[IPv4MappedPrefix] = bytes[IPv4MappedPrefix + 1] = IPv4MappedMarker;
    std::copy(octets, octets + IPv4Octets, bytes + IPv4MappedPrefix + 2);
    return true;
}
// Splits text into its host and the port text after the colon, if any; ipv6 tells which kind the
// host is. Text in brackets is IPv6. Otherwise one colon separates an IPv4 address from its port,
// and more make the whole text a bare IPv6 address, which cannot carry a port.
bool SplitHostAndPort(std::string_view text, std::string_view& host, std::optional<std::string_view>& port, bool& ipv6)
{
    host = text;
    port.reset();
    ipv6 = false;
    if (text.starts_with('['))
    {
        const size_t close = text.find(']');
        if (close == npos) return false;
        host                        = text.substr(1, close - 1);
        const std::string_view rest = text.substr(close + 1);
        if (!rest.empty())
        {
            if (!rest.starts_with(':')) return false;
            port = rest.substr(1);
        }
        ipv6 = true;
    }
    else if (const size_t colon = text.find(':'); colon != npos)
    {
        ipv6 = text.find(':', colon + 1) != npos;
        if (!ipv6)
        {
            host = text.substr(0, colon);
            port = text.substr(colon + 1);
        }
    }
    return true;
}
} // namespace

bool sns::ParseIPLiteral(std::string_view text, SteamBridgeSNSAddress& address, bool& hasPort)
{
    address = {};
    hasPort = false;
    std::string_view                host;
    std::optional<std::string_view> port;
    bool                            ipv6       = false;
    uint32_t                        portNumber = 0;
    if (!SplitHostAndPort(text, host, port, ipv6)) return false;
    if (port && !ParseDecimal(*port, MaxPortDigits, MaxPort, portNumber)) return false;

    SteamBridgeSNSAddress parsed{};
    if (!(ipv6 ? ParseIPv6(host, parsed.ipv6) : ParseIPv4Mapped(host, parsed.ipv6))) return false;
    parsed.port = uint16_t(portNumber);
    address     = parsed;
    hasPort     = port.has_value();
    return true;
}
