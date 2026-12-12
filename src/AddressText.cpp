#include "AddressText.h"
#include <algorithm>
#include <cstdint>

namespace
{
constexpr uint32_t MaxPort          = 65535;
constexpr size_t   MaxPortDigits    = 5;
constexpr uint32_t MaxOctet         = 255;
constexpr size_t   MaxOctetDigits   = 3;
constexpr size_t   MaxGroupDigits   = 4;
constexpr int      IPv4Octets       = 4;
constexpr int      IPv6Groups       = 8;
constexpr int      IPv4MappedPrefix = 10; // ::ffff:a.b.c.d has 10 zero bytes, then 0xff 0xff.
constexpr auto     npos             = std::string_view::npos;

bool IsDecimalDigit(char c) { return c >= '0' && c <= '9'; }
int  HexDigitValue(char c)
{
    if (IsDecimalDigit(c)) return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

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
// Parses 1 to 4 hexadecimal digits of an IPv6 group.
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
// Parses a.b.c.d. Octets with leading zeros are refused: some parsers read them as octal.
bool ParseIPv4(std::string_view text, uint8_t (&octets)[IPv4Octets])
{
    for (int i = 0; i < IPv4Octets; ++i)
    {
        const bool             last  = i + 1 == IPv4Octets;
        const size_t           end   = last ? text.size() : text.find('.');
        const std::string_view octet = text.substr(0, end);
        uint32_t               value = 0;
        if (end == npos || !ParseDecimal(octet, MaxOctetDigits, MaxOctet, value) || (octet.size() > 1 && octet[0] == '0')) return false;
        octets[i] = uint8_t(value);
        text.remove_prefix(last ? end : end + 1);
    }
    return true;
}
// Parses eight groups, or fewer around one "::" that stands for at least one zero group. The
// last two groups may be written as a dotted IPv4 address.
bool ParseIPv6(std::string_view text, uint8_t (&bytes)[16])
{
    uint16_t groups[IPv6Groups]{};
    int      count = 0;
    int      gap   = -1; // The number of groups before "::", if any.
    if (text.starts_with("::"))
    {
        gap = 0;
        text.remove_prefix(2);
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

    // The groups after "::" move to the end; the gap between stays zero.
    const int tail = gap < 0 ? 0 : count - gap;
    uint16_t  expanded[IPv6Groups]{};
    for (int i = 0; i < count; ++i)
        expanded[i < count - tail ? i : IPv6Groups - (count - i)] = groups[i];
    for (int i = 0; i < IPv6Groups; ++i)
    {
        bytes[2 * i]     = uint8_t(expanded[i] >> 8);
        bytes[2 * i + 1] = uint8_t(expanded[i]);
    }
    return true;
}
bool ParseIPv4Mapped(std::string_view text, uint8_t (&bytes)[16])
{
    uint8_t octets[IPv4Octets];
    if (!ParseIPv4(text, octets)) return false;
    bytes[IPv4MappedPrefix] = bytes[IPv4MappedPrefix + 1] = 0xff;
    std::copy(octets, octets + IPv4Octets, bytes + IPv4MappedPrefix + 2);
    return true;
}
} // namespace

bool sns::ParseAddress(std::string_view text, SteamBridgeSNSAddress& address, bool& hasPort)
{
    address               = {};
    hasPort               = false;
    std::string_view host = text;
    std::string_view port; // With its leading colon.
    bool             ipv6 = false;
    if (text.starts_with('['))
    {
        const size_t close = text.find(']');
        if (close == npos) return false;
        host = text.substr(1, close - 1);
        port = text.substr(close + 1);
        if (!port.empty() && !port.starts_with(':')) return false;
        ipv6 = true;
    }
    else if (const size_t colon = text.find(':'); colon != npos)
    {
        // One colon separates an IPv4 address from its port; an IPv6 address has more and needs
        // brackets to carry a port.
        ipv6 = text.find(':', colon + 1) != npos;
        if (!ipv6)
        {
            host = text.substr(0, colon);
            port = text.substr(colon);
        }
    }

    SteamBridgeSNSAddress parsed{};
    uint32_t              number = 0;
    if (!port.empty() && !ParseDecimal(port.substr(1), MaxPortDigits, MaxPort, number)) return false;
    if (!(ipv6 ? ParseIPv6(host, parsed.ipv6) : ParseIPv4Mapped(host, parsed.ipv6))) return false;
    parsed.port = uint16_t(number);
    address     = parsed;
    hasPort     = !port.empty();
    return true;
}
