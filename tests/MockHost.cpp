// Host-mode fixture runtime. It exports the modern entry points that SteamBridge_HostInit
// resolves, records forwarded arguments and dispatches queued callback payloads.
#include "HostStubs.h"
#include "MockHost.h"
#include "../src/LegacyInterfaces.h"
#include <steam/steamnetworkingfakeip.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace
{
int                         failInit, voiceResult = k_EVoiceResultOK;
int                         shutdowns, serverShutdowns;
bool                        serverInitialized, clientInitialized;
MockHostForwardedData       forwarded;
std::vector<CCallbackBase*> callbacks;
// MockHostSetAuthTicket and MockHostSetBeginAuthSession control session tickets.
int                     authTicketMode         = MOCK_AUTH_TICKET_ISSUE;
EBeginAuthSessionResult beginAuthSessionResult = k_EBeginAuthSessionResultOK;
struct Queued
{
    int               id;
    bool              gameServer;
    std::vector<char> payload;
};
std::vector<Queued> queue;

// MockHostSetHTMLSurface controls whether ISteamHTMLSurface exists and whether Init fails. Browsers
// whose user agent is "fail" are reported as failed creations.
bool htmlAvailable = true, htmlInitFailure = false;
class MockHTMLSurface final : public ISteamHTMLSurface
{
public:
    bool                                     active{};
    SteamAPICall_t                           lastCall{};
    HHTMLBrowser                             lastBrowser{};
    std::set<HHTMLBrowser>                   live;
    std::map<SteamAPICall_t, CCallbackBase*> results;
    std::set<SteamAPICall_t>                 failed;
    template <class T> void                  Queue(const T& payload)
    {
        auto data = reinterpret_cast<const char*>(&payload);
        queue.push_back({T::k_iCallback, false, {data, data + sizeof(T)}});
    }
    void Complete()
    {
        // Deliberately answer newest first.
        auto pending = results;
        for (auto it = pending.rbegin(); it != pending.rend(); ++it)
        {
            auto [id, callback] = *it;
            if (!results.erase(id)) continue;
            HTML_BrowserReady_t ready{};
            bool                failure = failed.erase(id) != 0;
            if (!failure)
            {
                ready.unBrowserHandle = ++lastBrowser;
                live.insert(lastBrowser);
            }
            callback->Run(&ready, failure, id);
        }
    }
    bool Init() override
    {
        if (active || htmlInitFailure) return false;
        active = true;
        return true;
    }
    bool Shutdown() override
    {
        active = false;
        return true;
    }
    SteamAPICall_t CreateBrowser(const char* agent, const char*) override
    {
        if (!active) return 0;
        ++lastCall;
        if (agent && !std::strcmp(agent, "fail")) failed.insert(lastCall);
        return lastCall;
    }
    void RemoveBrowser(HHTMLBrowser browser) override { live.erase(browser); }
    void LoadURL(HHTMLBrowser browser, const char*, const char*) override
    {
        HTML_StartRequest_t start{};
        start.unBrowserHandle = browser;
        start.pchURL          = "https://example.invalid/";
        Queue(start);
    }
    void AllowStartRequest(HHTMLBrowser browser, bool allow) override
    {
        if (!allow) return;
        HTML_NeedsPaint_t paint{};
        paint.unBrowserHandle = browser;
        paint.pBGRA           = "BGRA";
        paint.unWide = paint.unTall = 1;
        Queue(paint);
    }
    void SetSize(HHTMLBrowser, uint32, uint32) override {}
    void StopLoad(HHTMLBrowser) override {}
    void Reload(HHTMLBrowser) override {}
    void GoBack(HHTMLBrowser) override {}
    void GoForward(HHTMLBrowser) override {}
    void AddHeader(HHTMLBrowser, const char*, const char*) override {}
    void ExecuteJavascript(HHTMLBrowser, const char*) override {}
    void MouseUp(HHTMLBrowser, EHTMLMouseButton) override {}
    void MouseDown(HHTMLBrowser, EHTMLMouseButton) override {}
    void MouseDoubleClick(HHTMLBrowser, EHTMLMouseButton) override {}
    void MouseMove(HHTMLBrowser, int, int) override {}
    void MouseWheel(HHTMLBrowser, int32) override {}
    void KeyDown(HHTMLBrowser, uint32, EHTMLKeyModifiers, bool) override {}
    void KeyUp(HHTMLBrowser, uint32, EHTMLKeyModifiers) override {}
    void KeyChar(HHTMLBrowser, uint32, EHTMLKeyModifiers) override {}
    void SetHorizontalScroll(HHTMLBrowser, uint32) override {}
    void SetVerticalScroll(HHTMLBrowser, uint32) override {}
    void SetKeyFocus(HHTMLBrowser, bool) override {}
    void ViewSource(HHTMLBrowser) override {}
    void CopyToClipboard(HHTMLBrowser) override {}
    void PasteFromClipboard(HHTMLBrowser) override {}
    void Find(HHTMLBrowser, const char*, bool, bool) override {}
    void StopFind(HHTMLBrowser) override {}
    void GetLinkAtPosition(HHTMLBrowser, int, int) override {}
    void SetCookie(const char*, const char*, const char*, const char*, RTime32, bool, bool) override {}
    void SetPageScaleFactor(HHTMLBrowser, float, int, int) override {}
    void SetBackgroundMode(HHTMLBrowser, bool) override {}
    void SetDPIScalingFactor(HHTMLBrowser, float) override {}
    void OpenDeveloperTools(HHTMLBrowser) override {}
    void JSDialogResponse(HHTMLBrowser, bool) override {}
    void FileLoadDialogResponse(HHTMLBrowser, const char**) override {}
} htmlSurface;

// Reads the protected flags of any callback. A derived class may form a pointer to a protected
// member of its base and apply it to a base object; casting the callback to Peek, which it is not,
// would be undefined behavior.
struct Peek : CCallbackBase
{
    static bool GameServer(const CCallbackBase* callback)
    {
        constexpr auto flags = &Peek::m_nCallbackFlags;
        return (callback->*flags & k_ECallbackFlagsGameServer) != 0;
    }
};
void Dispatch(bool gameServer)
{
    auto pending = std::move(queue);
    queue.clear();
    for (auto& item : pending)
    {
        if (item.gameServer != gameServer)
        {
            queue.push_back(std::move(item));
            continue;
        }
        auto snapshot = callbacks;
        for (auto callback : snapshot)
            if (std::find(callbacks.begin(), callbacks.end(), callback) != callbacks.end() && callback->GetICallback() == item.id && Peek::GameServer(callback) == gameServer)
                callback->Run(item.payload.empty() ? nullptr : item.payload.data());
    }
}

class User final : public StubUser
{
public:
    CSteamID GetSteamID() override { return CSteamID(uint64(76561198000000001)); }
    int      InitiateGameConnection_DEPRECATED(void* blob, int max, CSteamID server, uint32 ip, uint16 port, bool secure) override
    {
        forwarded.serverSteamID = server.ConvertToUint64();
        forwarded.ip            = ip;
        forwarded.port          = port;
        forwarded.secure        = secure;
        if (max < 4) return 0;
        std::memcpy(blob, "tick", 4);
        return 4;
    }
    void TerminateGameConnection_DEPRECATED(uint32 ip, uint16) override { forwarded.terminated = ip; }
    // Native ticket handles restart with each client session, so a later session reuses them.
    HAuthTicket lastTicket{};
    HAuthTicket GetAuthSessionTicket(void* ticket, int max, uint32* bytes, const SteamNetworkingIdentity* server) override
    {
        forwarded.ticketServerSteamID = server ? server->GetSteamID64() : 0;
        *bytes                        = 0;
        if (authTicketMode == MOCK_AUTH_TICKET_REFUSE || max < MOCK_AUTH_TICKET_BYTES) return k_HAuthTicketInvalid;
        forwarded.issuedTicket = ++lastTicket;
        // An empty ticket gets a handle and no bytes.
        if (authTicketMode == MOCK_AUTH_TICKET_EMPTY) return lastTicket;
        std::memcpy(ticket, MockAuthTicket, MOCK_AUTH_TICKET_BYTES);
        *bytes = MOCK_AUTH_TICKET_BYTES;
        return lastTicket;
    }
    void CancelAuthTicket(HAuthTicket ticket) override
    {
        ++forwarded.ticketsCancelled;
        forwarded.cancelledTicket = ticket;
    }
    EVoiceResult GetAvailableVoice(uint32* bytes, uint32*, uint32) override
    {
        *bytes = 3;
        return EVoiceResult(voiceResult);
    }
    EVoiceResult GetVoice(bool, void* dest, uint32 size, uint32* written, bool wantPCM, void* pcm, uint32 pcmSize, uint32* pcmWritten, uint32 rate) override
    {
        if (size < 3) return k_EVoiceResultBufferTooSmall;
        std::memcpy(dest, "abc", 3);
        *written               = 3;
        forwarded.pcmRequested = wantPCM;
        forwarded.pcmRate      = rate;
        if (wantPCM && pcmSize >= 2)
        {
            std::memcpy(pcm, "pc", 2);
            *pcmWritten = 2;
        }
        return EVoiceResult(voiceResult);
    }
    EVoiceResult DecompressVoice(const void*, uint32 bytes, void* dest, uint32 size, uint32* written, uint32 rate) override
    {
        forwarded.pcmRate = rate;
        if (size < bytes * 2) return k_EVoiceResultBufferTooSmall;
        std::memset(dest, 1, bytes * 2);
        *written = bytes * 2;
        return EVoiceResult(voiceResult);
    }
    uint32 GetVoiceOptimalSampleRate() override { return 24000; }
} user;

// MockHostSetApps controls whether SteamApps exists and what it reports.
bool appsAvailable, appsHasLanguage, appsLowViolence, appsVACBanned;
char appsLanguage[32];
char appsLaunchCommandLine[256];
class Apps final : public StubApps
{
public:
    bool        BIsLowViolence() override { return appsLowViolence; }
    const char* GetCurrentGameLanguage() override { return appsHasLanguage ? appsLanguage : nullptr; }
    bool        BIsSubscribedApp(AppId_t appID) override { return appID == 70; }
    bool        BIsVACBanned() override { return appsVACBanned; }
    int         GetLaunchCommandLine(char* commandLine, int capacity) override
    {
        size_t length = std::strlen(appsLaunchCommandLine);
        if (!length)
        {
            if (commandLine && capacity > 0) commandLine[0] = 0;
            return 0;
        }
        if (!commandLine || capacity <= 0) return int(length + 1);
        size_t copied = std::min(length, size_t(capacity - 1));
        std::memcpy(commandLine, appsLaunchCommandLine, copied);
        commandLine[copied] = 0;
        return int(copied + 1);
    }
} apps;

// Answers queued for the next client dispatch.
std::vector<std::function<void()>> answers;

class Matchmaking final : public StubMatchmaking
{
public:
    int  GetFavoriteGameCount() override { return 2; }
    void Record(AppId_t appID, uint32 ip, uint16 connectionPort, uint16 queryPort, uint32 flags)
    {
        forwarded.favoriteAppID          = appID;
        forwarded.favoriteIP             = ip;
        forwarded.favoriteConnectionPort = connectionPort;
        forwarded.favoriteQueryPort      = queryPort;
        forwarded.favoriteFlags          = flags;
    }
    int AddFavoriteGame(AppId_t appID, uint32 ip, uint16 connectionPort, uint16 queryPort, uint32 flags, uint32 lastPlayed) override
    {
        Record(appID, ip, connectionPort, queryPort, flags);
        forwarded.favoriteLastPlayed = lastPlayed;
        return 0;
    }
    bool RemoveFavoriteGame(AppId_t appID, uint32 ip, uint16 connectionPort, uint16 queryPort, uint32 flags) override
    {
        Record(appID, ip, connectionPort, queryPort, flags);
        return ip != 0;
    }
} matchmaking;

// Requests and queries are numbered from 1; a request handle points at its number.
template <class Base, class Item, class PingResponse> class MatchmakingServers final : public Base
{
public:
    std::deque<int>                      requests;
    ISteamMatchmakingServerListResponse* lastList{};
    HServerListRequest                   lastRequest{};
    PingResponse*                        lastPing{};
    ISteamMatchmakingPlayersResponse*    lastPlayers{};
    HServerQuery                         lastQuery{};
    Item                                 details{};
    HServerListRequest                   Request(int kind, AppId_t appID, MatchMakingKeyValuePair_t** filters, uint32 count, ISteamMatchmakingServerListResponse* response)
    {
        forwarded.listKind    = kind;
        forwarded.listAppID   = appID;
        forwarded.listFilters = count;
        // Steam reads the filters as an array through *filters.
        if (count)
        {
            std::snprintf(forwarded.listFilterKey, sizeof(forwarded.listFilterKey), "%.*s", int(sizeof(forwarded.listFilterKey) - 1), (*filters)[0].m_szKey);
            std::snprintf(forwarded.listFilterValue, sizeof(forwarded.listFilterValue), "%.*s", int(sizeof(forwarded.listFilterValue) - 1), (*filters)[count - 1].m_szValue);
        }
        // App 0 has no servers to list.
        if (!appID) return nullptr;
        requests.push_back(int(requests.size()) + 1);
        lastList    = response;
        lastRequest = &requests.back();
        return lastRequest;
    }
    HServerListRequest RequestInternetServerList(AppId_t app, MatchMakingKeyValuePair_t** filters, uint32 count, ISteamMatchmakingServerListResponse* response) override { return Request(0, app, filters, count, response); }
    HServerListRequest RequestLANServerList(AppId_t app, ISteamMatchmakingServerListResponse* response) override { return Request(1, app, nullptr, 0, response); }
    HServerListRequest RequestFriendsServerList(AppId_t app, MatchMakingKeyValuePair_t** filters, uint32 count, ISteamMatchmakingServerListResponse* response) override { return Request(2, app, filters, count, response); }
    HServerListRequest RequestFavoritesServerList(AppId_t app, MatchMakingKeyValuePair_t** filters, uint32 count, ISteamMatchmakingServerListResponse* response) override { return Request(3, app, filters, count, response); }
    HServerListRequest RequestHistoryServerList(AppId_t app, MatchMakingKeyValuePair_t** filters, uint32 count, ISteamMatchmakingServerListResponse* response) override { return Request(4, app, filters, count, response); }
    HServerListRequest RequestSpectatorServerList(AppId_t app, MatchMakingKeyValuePair_t** filters, uint32 count, ISteamMatchmakingServerListResponse* response) override { return Request(5, app, filters, count, response); }
    // Steam answers neither a released request nor a cancelled query.
    void ReleaseRequest(HServerListRequest request) override
    {
        ++forwarded.listsReleased;
        *static_cast<int*>(request) = 0;
    }
    Item*        GetServerDetails(HServerListRequest, int index) override { return index == 0 ? &details : nullptr; }
    void         CancelQuery(HServerListRequest) override { ++forwarded.listCancels; }
    void         RefreshQuery(HServerListRequest) override { ++forwarded.listRefreshes; }
    bool         IsRefreshing(HServerListRequest) override { return true; }
    void         RefreshServer(HServerListRequest, int index) override { forwarded.refreshedServer = index; }
    int          GetServerCount(HServerListRequest) override { return 1; }
    HServerQuery ServerRules(uint32, uint16, ISteamMatchmakingRulesResponse*) override { return HSERVERQUERY_INVALID; }
    HServerQuery Query(uint32 ip, uint16 port)
    {
        forwarded.queryIP   = ip;
        forwarded.queryPort = port;
        // Port 0 cannot be queried.
        return port ? ++lastQuery : HSERVERQUERY_INVALID;
    }
    HServerQuery PingServer(uint32 ip, uint16 port, PingResponse* response) override
    {
        lastPing = response;
        return Query(ip, port);
    }
    HServerQuery PlayerDetails(uint32 ip, uint16 port, ISteamMatchmakingPlayersResponse* response) override
    {
        lastPlayers = response;
        return Query(ip, port);
    }
    std::vector<HServerQuery> cancelled;
    void                      CancelServerQuery(HServerQuery query) override
    {
        ++forwarded.queriesCancelled;
        cancelled.push_back(query);
    }
    bool Answers(HServerQuery query) const { return std::find(cancelled.begin(), cancelled.end(), query) == cancelled.end(); }
};
MatchmakingServers<StubMatchmakingServers, gameserveritem_t, ISteamMatchmakingPingResponse>       servers003;
MatchmakingServers<legacy::MatchmakingServers002, legacy::ServerItem002, legacy::PingResponse002> servers002;
int                                                                                               serverInterfaces = MOCK_SERVERS_BOTH;

template <class F> void WithMockServers(F fn)
{
    if (serverInterfaces == MOCK_SERVERS_ONLY_002)
        fn(servers002);
    else
        fn(servers003);
}

// MockHostSetFriends controls whether SteamFriends exists for the next client initialization.
bool friendsAvailable;
class Friends final : public StubFriends
{
public:
    const char* GetFriendPersonaName(CSteamID id) override { return id.ConvertToUint64() == 76561198000000005 ? "friend" : nullptr; }
    bool        GetFriendGamePlayed(CSteamID id, FriendGameInfo_t* info) override
    {
        if (id.ConvertToUint64() != 76561198000000005) return false;
        info->m_gameID       = CGameID(uint64(70));
        info->m_unGameIP     = 0x0a000002;
        info->m_usGamePort   = 27015;
        info->m_usQueryPort  = 27016;
        info->m_steamIDLobby = CSteamID(uint64(76561198000000006));
        return true;
    }
    EFriendRelationship GetFriendRelationship(CSteamID id) override { return id.ConvertToUint64() == 76561198000000005 ? k_EFriendRelationshipIgnoredFriend : k_EFriendRelationshipNone; }
    // The friend's small avatar is image 7, the medium one is still loading and there is no large one.
    int GetSmallFriendAvatar(CSteamID id) override { return id.ConvertToUint64() == 76561198000000005 ? 7 : 0; }
    int GetMediumFriendAvatar(CSteamID id) override { return id.ConvertToUint64() == 76561198000000005 ? -1 : 0; }
    // Steam is still downloading the friend's avatar, but has the name.
    bool RequestUserInformation(CSteamID id, bool requireNameOnly) override { return id.ConvertToUint64() == 76561198000000005 && !requireNameOnly; }
} friends;

// Image 7 is 2x1 pixels.
const uint8 avatarPixels[] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};
class Utils final : public StubUtils
{
public:
    bool GetImageSize(int image, uint32* width, uint32* height) override
    {
        if (image != 7) return false;
        *width  = 2;
        *height = 1;
        return true;
    }
    bool GetImageRGBA(int image, uint8* rgba, int capacity) override
    {
        if (image != 7 || capacity < int(sizeof(avatarPixels))) return false;
        std::memcpy(rgba, avatarPixels, sizeof(avatarPixels));
        return true;
    }
} steamUtils;

class GameServer final : public StubGameServer
{
public:
    void     SetProduct(const char* product) override { std::strncpy(forwarded.product, product, sizeof(forwarded.product) - 1); }
    bool     BSecure() override { return true; }
    CSteamID GetSteamID() override { return CSteamID(uint64(90000000000000042)); }
    void     SetKeyValue(const char* key, const char* value) override
    {
        std::strncpy(forwarded.key, key, sizeof(forwarded.key) - 1);
        std::strncpy(forwarded.value, value, sizeof(forwarded.value) - 1);
    }
    bool SendUserConnectAndAuthenticate_DEPRECATED(uint32 ip, const void*, uint32 bytes, CSteamID* id) override
    {
        forwarded.authIP    = ip;
        forwarded.authBytes = bytes;
        *id                 = CSteamID(uint64(76561198000000002));
        return bytes != 1;
    }
    // Players with an authentication session; Steam refuses a second one as a duplicate.
    std::set<uint64>        authSessions;
    EBeginAuthSessionResult BeginAuthSession(const void* ticket, int bytes, CSteamID player) override
    {
        forwarded.beganSteamID = player.ConvertToUint64();
        forwarded.beganBytes   = uint32_t(bytes);
        // Only the ticket the fixture issues is well formed.
        if (bytes != MOCK_AUTH_TICKET_BYTES || std::memcmp(ticket, MockAuthTicket, MOCK_AUTH_TICKET_BYTES)) return k_EBeginAuthSessionResultInvalidTicket;
        if (authSessions.contains(player.ConvertToUint64())) return k_EBeginAuthSessionResultDuplicateRequest;
        if (beginAuthSessionResult == k_EBeginAuthSessionResultOK) authSessions.insert(player.ConvertToUint64());
        return beginAuthSessionResult;
    }
    void EndAuthSession(CSteamID player) override
    {
        ++forwarded.sessionsEnded;
        forwarded.endedSteamID = player.ConvertToUint64();
        authSessions.erase(player.ConvertToUint64());
    }
    int GetNextOutgoingPacket(void* out, int max, uint32* ip, uint16* port) override
    {
        if (max < 2) return 0;
        std::memcpy(out, "mp", 2);
        *ip   = 0x7f000001;
        *port = 27010;
        return 2;
    }
} server;

} // namespace

// The SDK declares these destructors and leaves their definition to the runtime.
ISteamNetworkingSockets::~ISteamNetworkingSockets() {}
ISteamNetworkingUtils::~ISteamNetworkingUtils() {}

namespace
{
// A FakeIP datagram waiting on a port; Release frees it.
struct FakeMessage : SteamNetworkingMessage_t
{
    // The base has a protected destructor, so it cannot be aggregate-initialized.
    FakeMessage() : SteamNetworkingMessage_t() {}
    std::vector<char> bytes;
};
void ReleaseFakeMessage(SteamNetworkingMessage_t* message)
{
    ++forwarded.messagesReleased;
    delete static_cast<FakeMessage*>(message);
}
std::deque<FakeMessage*> fakeMessages;

class FakePort final : public ISteamNetworkingFakeUDPPort
{
public:
    void DestroyFakeUDPPort() override
    {
        ++forwarded.portsDestroyed;
        delete this;
    }
    EResult SendMessageToFakeIP(const SteamNetworkingIPAddr& address, const void*, uint32 bytes, int flags) override
    {
        forwarded.sendIP    = address.GetIPv4();
        forwarded.sendPort  = address.m_port;
        forwarded.sendBytes = bytes;
        forwarded.sendFlags = flags;
        return address.GetIPv4() ? k_EResultOK : k_EResultInvalidParam;
    }
    int ReceiveMessages(SteamNetworkingMessage_t** messages, int count) override
    {
        if (fakeMessages.empty() || count < 1) return 0;
        messages[0] = fakeMessages.front();
        fakeMessages.pop_front();
        return 1;
    }
    void ScheduleCleanup(const SteamNetworkingIPAddr& address) override
    {
        forwarded.cleanupIP   = address.GetIPv4();
        forwarded.cleanupPort = address.m_port;
    }
};

SteamNetworkingFakeIPResult_t fakeIP{};

// A legacy P2P packet waiting on a channel.
struct P2PPacket
{
    uint64            sender;
    int               channel;
    std::vector<char> bytes;
};
std::deque<P2PPacket> p2pPackets;
class Networking final : public StubNetworking
{
    static auto Find(int channel)
    {
        return std::find_if(p2pPackets.begin(), p2pPackets.end(), [&](const P2PPacket& packet) { return packet.channel == channel; });
    }

public:
    // As Steam does, refuses unreliable packets above 1200 bytes.
    bool SendP2PPacket(CSteamID user, const void*, uint32 bytes, EP2PSend type, int channel) override
    {
        forwarded.p2pSendSteamID = user.ConvertToUint64();
        forwarded.p2pSendBytes   = bytes;
        forwarded.p2pSendType    = type;
        forwarded.p2pSendChannel = channel;
        return type == k_EP2PSendReliable || bytes <= 1200;
    }
    bool IsP2PPacketAvailable(uint32* bytes, int channel) override
    {
        auto packet = Find(channel);
        if (packet == p2pPackets.end()) return false;
        *bytes = uint32(packet->bytes.size());
        return true;
    }
    bool ReadP2PPacket(void* data, uint32 capacity, uint32* bytes, CSteamID* user, int channel) override
    {
        auto packet = Find(channel);
        if (packet == p2pPackets.end()) return false;
        *bytes = std::min(capacity, uint32(packet->bytes.size()));
        std::memcpy(data, packet->bytes.data(), *bytes);
        *user = CSteamID(packet->sender);
        p2pPackets.erase(packet);
        return true;
    }
    bool AcceptP2PSessionWithUser(CSteamID user) override
    {
        forwarded.p2pAcceptedSteamID = user.ConvertToUint64();
        return true;
    }
    bool CloseP2PSessionWithUser(CSteamID user) override
    {
        forwarded.p2pClosedSteamID = user.ConvertToUint64();
        return true;
    }
} networking;

class NetworkingSockets;
extern NetworkingSockets clientSockets, serverSockets;
int                      snsMessages{};
EResult                  snsSendResult = k_EResultOK;
bool                     snsAllocateFails{};

FakeMessage* AllocateSNSMessage(int bytes)
{
    auto* message = new FakeMessage;
    ++snsMessages;
    message->m_pfnRelease = [](SteamNetworkingMessage_t* msg) {
        --snsMessages;
        delete static_cast<FakeMessage*>(msg);
    };
    message->bytes.resize(bytes);
    message->m_pData  = message->bytes.data();
    message->m_cbSize = bytes;
    return message;
}
// The networking interfaces Steam provides to the client [0] and the game server [1];
// MockHostSetSNSInterfaces changes them.
struct SNSInterfaces
{
    bool sockets = true;
    bool utils   = true;
};
SNSInterfaces snsInterfaces[2];

struct Endpoint
{
    NetworkingSockets*       peer{};
    HSteamNetConnection      remote{};
    SteamNetConnectionInfo_t info{};
    HSteamNetPollGroup       group{};
    int64                    userData{-1};
    std::vector<int64>       nextNumber{0}; // One message sequence per outbound lane.
    std::string              name;
    std::map<int, int32>     config; // The settings made on this connection.
    bool                     p2p{};
};
// Steam's flags for a connection through internal buffers: a socket pair without network
// loopback, or a P2P connection to a session of the same process.
constexpr int PipeFlags = k_nSteamNetworkConnectionInfoFlags_LoopbackBuffers | k_nSteamNetworkConnectionInfoFlags_Fast;
// The path of P2P connections (a MOCK_SNS_ROUTE_* value) and the flags they report besides the
// path's own; MockHostSetSNSRoute changes both.
int  snsRoute = MOCK_SNS_ROUTE_LOCAL_PIPE, snsRouteFlags{};
void ApplyRoute(SteamNetConnectionInfo_t& info)
{
    const bool relayed = snsRoute == MOCK_SNS_ROUTE_SDR || snsRoute == MOCK_SNS_ROUTE_TURN;
    info.m_nFlags      = snsRouteFlags | (relayed ? k_nSteamNetworkConnectionInfoFlags_Relayed : 0) | (snsRoute == MOCK_SNS_ROUTE_LOCAL_PIPE ? PipeFlags : 0);
    info.m_idPOPRelay  = snsRoute == MOCK_SNS_ROUTE_SDR ? MockRelayPOP : 0;
    info.m_idPOPRemote = snsRoute == MOCK_SNS_ROUTE_SDR ? MockRemotePOP : 0;
    // The fixture reports an address only for a direct path.
    info.m_addrRemote.Clear();
    if (snsRoute == MOCK_SNS_ROUTE_DIRECT) info.m_addrRemote.SetIPv4(MockDirectPeerIPv4, MockDirectPeerPort);
}
class NetworkingSockets final : public StubNetworkingSockets
{
public:
    // Native handle ranges deliberately overlap between sessions.
    uint32                                  next{};
    std::map<uint32, Endpoint>              connections;
    std::map<uint32, SteamNetworkingIPAddr> listeners;
    std::set<uint32>                        groups;
    std::deque<FakeMessage*>                messages;
    // The settings made on each listen socket; its incoming connections inherit them.
    std::map<uint32, std::map<int, int32>> listenerConfig;
    // The virtual ports of the P2P listen sockets, which are in listeners without an address.
    std::map<uint32, int> p2pPorts;
    // The P2P listen socket on port, or 0.
    HSteamListenSocket P2PListener(int port) const
    {
        for (const auto& [id, listening] : p2pPorts)
            if (listening == port) return id;
        return 0;
    }
    uint64 SteamID() const { return this == &serverSockets ? MockGameServerSteamID : MockClientSteamID; }
    // Transport authentication. InitAuthentication starts the first attempt and retries after a
    // failure; MockHostSetSNSAuthentication sets any status, and a session shutdown resets it.
    ESteamNetworkingAvailability authentication = k_ESteamNetworkingAvailability_NeverTried;
    std::string                  authenticationDebug;
    ESteamNetworkingAvailability InitAuthentication() override
    {
        ++forwarded.snsAuthenticationInits[this == &serverSockets];
        if (authentication == k_ESteamNetworkingAvailability_NeverTried) authentication = k_ESteamNetworkingAvailability_Attempting;
        else if (authentication < k_ESteamNetworkingAvailability_Retrying)
            authentication = k_ESteamNetworkingAvailability_Retrying;
        return authentication;
    }
    ESteamNetworkingAvailability GetAuthenticationStatus(SteamNetAuthenticationStatus_t* details) override
    {
        if (details)
        {
            // Like Steam's own buffer, text that fills it is not NUL-terminated.
            details->m_eAvail = authentication;
            std::memset(details->m_debugMsg, 0, sizeof(details->m_debugMsg));
            authenticationDebug.copy(details->m_debugMsg, sizeof(details->m_debugMsg));
        }
        return authentication;
    }
    void ResetAuthentication()
    {
        authentication = k_ESteamNetworkingAvailability_NeverTried;
        authenticationDebug.clear();
    }
    HSteamListenSocket CreateListenSocketIP(const SteamNetworkingIPAddr& addr, int options, const SteamNetworkingConfigValue_t* config) override
    {
        if (options || config) return 0;
        listeners[++next] = addr;
        return next;
    }
    HSteamListenSocket CreateListenSocketP2P(int port, int options, const SteamNetworkingConfigValue_t* config) override
    {
        forwarded.p2pListenPort = port;
        if (options || config) return 0;
        listeners[++next] = {};
        p2pPorts[next]    = port;
        return next;
    }
    bool GetListenSocketAddress(HSteamListenSocket id, SteamNetworkingIPAddr* addr) override
    {
        if (!listeners.count(id) || p2pPorts.count(id)) return false;
        *addr = listeners.at(id);
        return true;
    }
    bool CloseListenSocket(HSteamListenSocket id) override
    {
        forwarded.connectionsAtListenerClose = int(connections.size());
        for (auto it = connections.begin(); it != connections.end();)
        {
            auto current = it++;
            if (current->second.info.m_hListenSocket == id)
                CloseConnection(current->first, 0, nullptr, false);
        }
        listenerConfig.erase(id);
        p2pPorts.erase(id);
        return listeners.erase(id) != 0;
    }
    void Status(uint32 id, ESteamNetworkingConnectionState state)
    {
        auto&                                     info = connections.at(id).info;
        SteamNetConnectionStatusChangedCallback_t event{};
        event.m_hConn     = id;
        event.m_eOldState = info.m_eState;
        info.m_eState     = state;
        event.m_info      = info;
        auto data         = reinterpret_cast<const char*>(&event);
        queue.push_back({event.k_iCallback, this == &serverSockets, {data, data + sizeof(event)}});
    }
    HSteamNetConnection ConnectByIPAddress(const SteamNetworkingIPAddr& addr, int options, const SteamNetworkingConfigValue_t* config) override
    {
        if (options || config) return 0;
        for (auto& [listen, local] : serverSockets.listeners)
        {
            if (!(local == addr)) continue;
            auto  a = ++next, b = ++serverSockets.next;
            auto& out             = connections[a];
            auto& in              = serverSockets.connections[b];
            out.peer              = &serverSockets;
            out.remote            = b;
            in.peer               = this;
            in.remote             = a;
            out.info.m_addrRemote = in.info.m_addrRemote = addr;
            in.info.m_hListenSocket                      = listen;
            in.info.m_identityRemote.SetSteamID64(76561198000000001ull);
            Status(a, k_ESteamNetworkingConnectionState_Connecting);
            serverSockets.Status(b, k_ESteamNetworkingConnectionState_Connecting);
            return a;
        }
        return 0;
    }
    // Reaches a P2P listen socket on port of the session remote names. Like Steam, the fixture
    // connects to a session of the process through a local pipe and refuses at once when that
    // session does not listen on port, unless MockHostSetSNSRoute simulates the game server as a
    // remote peer. A remote peer Steam cannot reach is reported later, as a state change.
    HSteamNetConnection ConnectP2P(const SteamNetworkingIdentity& remote, int port, int options, const SteamNetworkingConfigValue_t* config) override
    {
        forwarded.p2pRemoteSteamID = remote.GetSteamID64();
        forwarded.p2pConnectPort   = port;
        if (options || config) return 0;
        NetworkingSockets* target = nullptr;
        if (remote.GetSteamID64() == MockGameServerSteamID && serverInitialized) target = &serverSockets;
        if (remote.GetSteamID64() == MockClientSteamID && clientInitialized) target = &clientSockets;
        const HSteamListenSocket listen = target ? target->P2PListener(port) : 0;
        if (target && !listen && snsRoute == MOCK_SNS_ROUTE_LOCAL_PIPE) return 0;
        const auto a              = ++next;
        auto&      out            = connections[a];
        out.info.m_identityRemote = remote;
        if (!listen)
        {
            Status(a, k_ESteamNetworkingConnectionState_Connecting);
            out.info.m_eEndReason = k_ESteamNetConnectionEnd_Misc_P2P_Rendezvous;
            std::snprintf(out.info.m_szEndDebug, sizeof(out.info.m_szEndDebug), "No P2P listener");
            Status(a, k_ESteamNetworkingConnectionState_ProblemDetectedLocally);
            return a;
        }
        out.p2p = true;
        ApplyRoute(out.info);
        Status(a, k_ESteamNetworkingConnectionState_Connecting);
        const auto b            = ++target->next;
        auto&      in           = target->connections[b];
        out.peer                = target;
        out.remote              = b;
        in.peer                 = this;
        in.remote               = a;
        in.p2p                  = true;
        in.info.m_hListenSocket = listen;
        in.info.m_identityRemote.SetSteamID64(SteamID());
        ApplyRoute(in.info);
        target->Status(b, k_ESteamNetworkingConnectionState_Connecting);
        return a;
    }
    EResult AcceptConnection(HSteamNetConnection id) override
    {
        if (!connections.count(id)) return k_EResultInvalidState;
        auto& c = connections.at(id);
        Status(id, k_ESteamNetworkingConnectionState_Connected);
        c.peer->Status(c.remote, k_ESteamNetworkingConnectionState_Connected);
        return k_EResultOK;
    }
    bool CreateSocketPair(HSteamNetConnection* a, HSteamNetConnection* b, bool network, const SteamNetworkingIdentity* x, const SteamNetworkingIdentity* y) override
    {
        if (network || x || y) return false;
        *a                            = ++next;
        *b                            = ++next;
        connections[*a]               = {this, *b};
        connections[*b]               = {this, *a};
        connections[*a].info.m_eState = connections[*b].info.m_eState = k_ESteamNetworkingConnectionState_Connected;
        // Without network loopback the pair goes through internal buffers.
        connections[*a].info.m_nFlags = connections[*b].info.m_nFlags = PipeFlags;
        return true;
    }
    bool CloseConnection(HSteamNetConnection id, int reason, const char* debug, bool linger) override
    {
        auto it = connections.find(id);
        if (it == connections.end()) return false;
        auto& c = it->second;
        if (c.peer && c.peer->connections.count(c.remote))
        {
            auto& peer             = c.peer->connections.at(c.remote);
            peer.info.m_eEndReason = reason;
            std::snprintf(peer.info.m_szEndDebug, sizeof(peer.info.m_szEndDebug), "%s", debug ? debug : "");
            c.peer->Status(c.remote, k_ESteamNetworkingConnectionState_ClosedByPeer);
            peer.peer = nullptr;
        }
        std::erase_if(messages, [&](FakeMessage* m) {
            if (m->m_conn != id) return false;
            m->Release();
            return true;
        });
        forwarded.snsLinger = linger;
        connections.erase(it);
        return true;
    }
    HSteamNetPollGroup CreatePollGroup() override
    {
        groups.insert(++next);
        return next;
    }
    bool DestroyPollGroup(HSteamNetPollGroup group) override
    {
        forwarded.listenersAtGroupDestroy = int(listeners.size());
        for (auto& [id, c] : connections)
            if (c.group == group) c.group = 0;
        return groups.erase(group) != 0;
    }
    bool SetConnectionPollGroup(HSteamNetConnection id, HSteamNetPollGroup group) override
    {
        if (!connections.count(id) || (group && !groups.count(group))) return false;
        connections.at(id).group = group;
        return true;
    }
    bool SetConnectionUserData(HSteamNetConnection id, int64 data) override
    {
        if (!connections.count(id)) return false;
        connections.at(id).userData = data;
        return true;
    }
    int64 GetConnectionUserData(HSteamNetConnection id) override { return connections.at(id).userData; }
    bool  GetConnectionInfo(HSteamNetConnection id, SteamNetConnectionInfo_t* info) override
    {
        if (!connections.count(id)) return false;
        *info = connections.at(id).info;
        return true;
    }
    void SetConnectionName(HSteamNetConnection id, const char* name) override
    {
        if (connections.count(id)) connections.at(id).name = name;
    }
    // Steam's contract: -1 for an unknown connection, 0 when the text fit, otherwise the size
    // the text needs after copying what fits.
    int GetDetailedConnectionStatus(HSteamNetConnection id, char* text, int capacity) override
    {
        if (!connections.count(id)) return -1;
        const std::string status = "Connection '" + connections.at(id).name + "'\nPing: 17ms\n";
        if (text && capacity > int(status.size()))
        {
            std::memcpy(text, status.c_str(), status.size() + 1);
            return 0;
        }
        // Truncated text is not terminated, the worst case the contract allows.
        if (text && capacity > 0) std::memcpy(text, status.data(), size_t(capacity));
        return int(status.size()) + 1;
    }
    EResult ConfigureConnectionLanes(HSteamNetConnection id, int count, const int* priorities, const uint16* weights) override
    {
        auto& numbers = connections.at(id).nextNumber;
        if (count < int(numbers.size())) return k_EResultInvalidParam;
        forwarded.snsLastPriority = priorities ? priorities[count - 1] : 0;
        forwarded.snsLastWeight   = weights ? weights[count - 1] : 1;
        numbers.resize(count);
        return k_EResultOK;
    }
    EResult GetConnectionRealTimeStatus(HSteamNetConnection id, SteamNetConnectionRealTimeStatus_t* rt, int lanes, SteamNetConnectionRealTimeLaneStatus_t* lane) override
    {
        if (!connections.count(id) || lanes > int(connections.at(id).nextNumber.size()) || (lanes != 0) != (lane != nullptr)) return k_EResultInvalidParam;
        for (int i = 0; i < lanes; ++i)
        {
            lane[i].m_cbPendingUnreliable   = 1 + i;
            lane[i].m_cbPendingReliable     = 2 + i;
            lane[i].m_cbSentUnackedReliable = 3 + i;
            lane[i].m_usecQueueTime         = MockQueueTime + i;
        }
        rt->m_eState                    = connections.at(id).info.m_eState;
        rt->m_nPing                     = 17;
        rt->m_flConnectionQualityLocal  = 0.5f;
        rt->m_flConnectionQualityRemote = 0.75f;
        rt->m_nSendRateBytesPerSecond   = 9000;
        rt->m_cbPendingUnreliable       = 3;
        rt->m_cbPendingReliable         = 5;
        rt->m_cbSentUnackedReliable     = 7;
        rt->m_usecQueueTime             = MockQueueTime;
        return k_EResultOK;
    }
    // Queues m on the peer of connection id and numbers it on its lane. The caller still owns m on failure.
    EResult EnqueueToPeer(HSteamNetConnection id, FakeMessage* m, int64* number)
    {
        forwarded.snsFlags = m->m_nFlags;
        if (snsSendResult != k_EResultOK) return snsSendResult;
        auto& c = connections.at(id);
        if (!c.peer) return k_EResultInvalidState;
        if (m->m_idxLane >= c.nextNumber.size()) return k_EResultInvalidParam;
        m->m_conn           = c.remote;
        m->m_nMessageNumber = *number = ++c.nextNumber[m->m_idxLane];
        c.peer->messages.push_back(m);
        return k_EResultOK;
    }
    EResult SendMessageToConnection(HSteamNetConnection id, const void* data, uint32 bytes, int flags, int64* number) override
    {
        auto* m     = AllocateSNSMessage(int(bytes));
        m->m_nFlags = flags;
        if (bytes) std::memcpy(m->m_pData, data, bytes);
        const auto result = EnqueueToPeer(id, m, number);
        if (result != k_EResultOK) m->Release();
        return result;
    }
    void SendMessages(int count, SteamNetworkingMessage_t** batch, int64* numbers, bool deleteFailed) override
    {
        for (int i = 0; i < count; ++i)
        {
            auto*      m = static_cast<FakeMessage*>(batch[i]);
            int64      number{};
            const auto result = EnqueueToPeer(m->m_conn, m, &number);
            if (numbers) numbers[i] = result == k_EResultOK ? number : -int64(result);
            if (result != k_EResultOK && deleteFailed) m->Release();
            if (result == k_EResultOK && !deleteFailed) batch[i] = nullptr;
        }
    }
    int Receive(bool poll, uint32 id, SteamNetworkingMessage_t** out, int capacity)
    {
        int n = 0;
        for (auto it = messages.begin(); it != messages.end() && n < capacity;)
        {
            auto  m = *it;
            auto& c = connections.at(m->m_conn);
            if (id == (poll ? c.group : m->m_conn))
            {
                m->m_nConnUserData = c.userData;
                out[n++]           = m;
                it                 = messages.erase(it);
            }
            else
                ++it;
        }
        return n;
    }
    int  ReceiveMessagesOnConnection(HSteamNetConnection id, SteamNetworkingMessage_t** out, int capacity) override { return Receive(false, id, out, capacity); }
    int  ReceiveMessagesOnPollGroup(HSteamNetPollGroup id, SteamNetworkingMessage_t** out, int capacity) override { return Receive(true, id, out, capacity); }
    bool BeginAsyncRequestFakeIP(int ports) override
    {
        forwarded.fakeIPPorts = ports;
        return ports == 1;
    }
    void                         GetFakeIP(int, SteamNetworkingFakeIPResult_t* info) override { *info = fakeIP; }
    ISteamNetworkingFakeUDPPort* CreateFakeUDPPort(int index) override
    {
        forwarded.portIndex = index;
        ++forwarded.portsCreated;
        return new FakePort;
    }
} clientSockets, serverSockets;

// FakeIPs are 169.254.0.0/16, as Steam allocates them.
// Atomic because tests emit from other threads, as Steam does.
std::atomic<FSteamNetworkingSocketsDebugOutput> debugOutput;
// Global settings, which like Steam's belong to the process rather than to a session.
std::map<int, int32> globalInt32Config;
std::map<int, float> globalFloatConfig;
// A MOCK_SNS_CONFIG_READ_* value; MockHostSetSNSConfigReadFault sets it.
int configReadFault = MOCK_SNS_CONFIG_READ_OK;
// The fake packet percentages and jitter times are float; every other key the tests use is int32.
// The float keys mirror the float cases of the bridge's IsAllowedGlobalConfigKey; change both.
ESteamNetworkingConfigDataType ConfigType(ESteamNetworkingConfigValue key)
{
    switch (key)
    {
        case k_ESteamNetworkingConfig_FakePacketLoss_Send:
        case k_ESteamNetworkingConfig_FakePacketLoss_Recv:
        case k_ESteamNetworkingConfig_FakePacketReorder_Send:
        case k_ESteamNetworkingConfig_FakePacketReorder_Recv:
        case k_ESteamNetworkingConfig_FakePacketDup_Send:
        case k_ESteamNetworkingConfig_FakePacketDup_Recv:
        case k_ESteamNetworkingConfig_FakePacketJitter_Send_Avg:
        case k_ESteamNetworkingConfig_FakePacketJitter_Send_Max:
        case k_ESteamNetworkingConfig_FakePacketJitter_Send_Pct:
        case k_ESteamNetworkingConfig_FakePacketJitter_Recv_Avg:
        case k_ESteamNetworkingConfig_FakePacketJitter_Recv_Max:
        case k_ESteamNetworkingConfig_FakePacketJitter_Recv_Pct: return k_ESteamNetworkingConfig_Float;
        default: return k_ESteamNetworkingConfig_Int32;
    }
}
// Copies the 4-byte value of key from settings, or fallback when it is not there.
template <class T> ESteamNetworkingGetConfigValueResult ReadSetting(const std::map<int, T>& settings, int key, T fallback, void* result)
{
    const auto it    = settings.find(key);
    const T    value = it == settings.end() ? fallback : it->second;
    std::memcpy(result, &value, sizeof(value));
    return it == settings.end() ? k_ESteamNetworkingGetConfigValue_OKInherited : k_ESteamNetworkingGetConfigValue_OK;
}
// Steam keeps one relay network status for the process and reports its changes on the client
// and the game server pipe alike.
SteamRelayNetworkStatus_t InitialRelayNetworkStatus()
{
    SteamRelayNetworkStatus_t status{};
    status.m_eAvail = status.m_eAvailNetworkConfig = status.m_eAvailAnyRelay = k_ESteamNetworkingAvailability_NeverTried;
    return status;
}
SteamRelayNetworkStatus_t relayStatus = InitialRelayNetworkStatus();
void                      QueueRelayNetworkStatus()
{
    auto data = reinterpret_cast<const char*>(&relayStatus);
    for (bool gameServer : {false, true})
        if (gameServer ? serverInitialized : clientInitialized) queue.push_back({SteamRelayNetworkStatus_t::k_iCallback, gameServer, {data, data + sizeof(relayStatus)}});
}
// Callbacks of the pipe a shutdown closes, which a restarted session must not receive.
bool IsSessionCallback(const Queued& q, bool gameServer)
{
    return q.gameServer == gameServer && (q.id == SteamNetConnectionStatusChangedCallback_t::k_iCallback || q.id == SteamRelayNetworkStatus_t::k_iCallback);
}
class NetworkingUtils final : public StubNetworkingUtils
{
public:
    explicit NetworkingUtils(NetworkingSockets& owner) : sockets(owner) {}
    NetworkingSockets& sockets;

    SteamNetworkingMessage_t* AllocateMessage(int bytes) override { return snsAllocateFails ? nullptr : AllocateSNSMessage(bytes); }

    bool SetConfigValue(ESteamNetworkingConfigValue key, ESteamNetworkingConfigScope scope, intptr_t object, ESteamNetworkingConfigDataType type, const void* value) override
    {
        if (scope == k_ESteamNetworkingConfig_Global)
        {
            if (object || (type != k_ESteamNetworkingConfig_Int32 && type != k_ESteamNetworkingConfig_Float)) return false;
            forwarded.snsKey   = key;
            forwarded.snsScope = scope;
            forwarded.snsType  = type;
            if (type == k_ESteamNetworkingConfig_Float) globalFloatConfig[key] = forwarded.snsFloatValue = *static_cast<const float*>(value);
            else
                globalInt32Config[key] = forwarded.snsValue = *static_cast<const int32_t*>(value);
            return true;
        }
        if (type != k_ESteamNetworkingConfig_Int32) return false;
        if (scope == k_ESteamNetworkingConfig_Connection && !sockets.connections.count(uint32_t(object))) return false;
        if (scope == k_ESteamNetworkingConfig_ListenSocket && !sockets.listeners.count(uint32_t(object))) return false;
        forwarded.snsKey   = key;
        forwarded.snsScope = scope;
        forwarded.snsValue = *static_cast<const int32_t*>(value);
        if (scope == k_ESteamNetworkingConfig_Connection) sockets.connections.at(uint32_t(object)).config[key] = forwarded.snsValue;
        else
            sockets.listenerConfig[uint32_t(object)][key] = forwarded.snsValue;
        return true;
    }
    // Steam's contract: type may be NULL, and bytes receives the size the value needs, also when
    // result is NULL or too small. A connection inherits what it did not set from its listen
    // socket, then from the global settings, then from the defaults.
    ESteamNetworkingGetConfigValueResult GetConfigValue(ESteamNetworkingConfigValue key, ESteamNetworkingConfigScope scope, intptr_t object, ESteamNetworkingConfigDataType* type, void* result, size_t* bytes) override
    {
        if (configReadFault == MOCK_SNS_CONFIG_READ_UNKNOWN_KEY) return k_ESteamNetworkingGetConfigValue_BadValue;
        const ESteamNetworkingConfigDataType keyType = ConfigType(key);
        if (type)
        {
            const auto otherType = keyType == k_ESteamNetworkingConfig_Float ? k_ESteamNetworkingConfig_Int32 : k_ESteamNetworkingConfig_Float;
            *type                = configReadFault == MOCK_SNS_CONFIG_READ_WRONG_TYPE ? otherType : keyType;
        }
        const size_t capacity = *bytes;
        *bytes                = configReadFault == MOCK_SNS_CONFIG_READ_WRONG_SIZE ? sizeof(int16) : sizeof(int32);
        if (!result || capacity < *bytes) return k_ESteamNetworkingGetConfigValue_BufferTooSmall;
        if (scope == k_ESteamNetworkingConfig_Global)
        {
            if (object) return k_ESteamNetworkingGetConfigValue_BadScopeObj;
            return keyType == k_ESteamNetworkingConfig_Float ? ReadSetting(globalFloatConfig, key, 0.0f, result) : ReadSetting(globalInt32Config, key, int32(MOCK_SNS_DEFAULT_CONFIG_VALUE), result);
        }
        if (scope != k_ESteamNetworkingConfig_Connection || !sockets.connections.count(uint32_t(object))) return k_ESteamNetworkingGetConfigValue_BadScopeObj;
        const Endpoint& connection = sockets.connections.at(uint32_t(object));
        // Each layer overrides the one below it.
        int32 effectiveValue = MOCK_SNS_DEFAULT_CONFIG_VALUE;
        ReadSetting(globalInt32Config, key, effectiveValue, &effectiveValue);
        if (auto listener = sockets.listenerConfig.find(connection.info.m_hListenSocket); listener != sockets.listenerConfig.end())
            ReadSetting(listener->second, key, effectiveValue, &effectiveValue);
        return ReadSetting(connection.config, key, effectiveValue, result);
    }
    ESteamNetworkingAvailability GetRelayNetworkStatus(SteamRelayNetworkStatus_t* details) override
    {
        if (details) *details = relayStatus;
        return relayStatus.m_eAvail;
    }
    // InitRelayNetworkAccess calls this with a maximum age of 1e10 seconds. The first call starts
    // acquiring access, and a call after a failure retries.
    bool CheckPingDataUpToDate(float maxAge) override
    {
        ++forwarded.relayInits;
        forwarded.relayMaxAge = maxAge;
        if (relayStatus.m_eAvail == k_ESteamNetworkingAvailability_NeverTried)
        {
            relayStatus.m_eAvail = relayStatus.m_eAvailNetworkConfig = relayStatus.m_eAvailAnyRelay = k_ESteamNetworkingAvailability_Attempting;
            relayStatus.m_bPingMeasurementInProgress                                                = 1;
            QueueRelayNetworkStatus();
        }
        else if (relayStatus.m_eAvail < k_ESteamNetworkingAvailability_Retrying)
        {
            relayStatus.m_eAvail = k_ESteamNetworkingAvailability_Retrying;
            QueueRelayNetworkStatus();
        }
        return relayStatus.m_eAvail == k_ESteamNetworkingAvailability_Current;
    }
    void SetDebugOutputFunction(ESteamNetworkingSocketsDebugOutputType level, FSteamNetworkingSocketsDebugOutput function) override
    {
        forwarded.debugLevel = level;
        debugOutput          = function;
    }
    ESteamNetworkingFakeIPType GetIPv4FakeIPType(uint32 ip) override { return (ip >> 16) == 0xa9fe ? k_ESteamNetworkingFakeIPType_GlobalIPv4 : k_ESteamNetworkingFakeIPType_NotFake; }
    // IPv6 groups are printed in full, without Steam's zero compression.
    void SteamNetworkingIPAddr_ToString(const SteamNetworkingIPAddr& address, char* text, size_t size, bool withPort) override
    {
        char host[48]{};
        if (address.IsIPv4())
        {
            uint32 ip = address.GetIPv4();
            std::snprintf(host, sizeof(host), "%u.%u.%u.%u", ip >> 24, (ip >> 16) & 0xff, (ip >> 8) & 0xff, ip & 0xff);
        }
        else
        {
            const uint8* b = address.m_ipv6;
            std::snprintf(host, sizeof(host), "[%x:%x:%x:%x:%x:%x:%x:%x]", b[0] << 8 | b[1], b[2] << 8 | b[3], b[4] << 8 | b[5], b[6] << 8 | b[7], b[8] << 8 | b[9],
                          b[10] << 8 | b[11], b[12] << 8 | b[13], b[14] << 8 | b[15]);
        }
        if (withPort) std::snprintf(text, size, "%s:%u", host, unsigned(address.m_port));
        else
            std::snprintf(text, size, "%s", host);
    }
    void SteamNetworkingIdentity_ToString(const SteamNetworkingIdentity& identity, char* text, size_t size) override { std::snprintf(text, size, "steamid:%llu", static_cast<unsigned long long>(identity.GetSteamID64())); }
} utils(clientSockets), serverUtils(serverSockets);
} // namespace

extern "C"
{
    S_API ESteamAPIInitResult S_CALLTYPE SteamAPI_InitFlat(SteamErrMsg*)
    {
        clientInitialized = !failInit;
        return failInit ? k_ESteamAPIInitResult_NoSteamClient : k_ESteamAPIInitResult_OK;
    }
    S_API void S_CALLTYPE SteamAPI_Shutdown()
    {
        std::erase_if(queue, [](const Queued& q) { return IsSessionCallback(q, false); });
        clientInitialized = false;
        if (!serverInitialized) relayStatus = InitialRelayNetworkStatus();
        clientSockets.next = 0;
        clientSockets.ResetAuthentication();
        user.lastTicket = 0;
        ++shutdowns;
    }
    S_API void S_CALLTYPE SteamAPI_RunCallbacks()
    {
        auto pending = std::move(answers);
        answers.clear();
        for (auto& answer : pending)
            answer();
        htmlSurface.Complete();
        Dispatch(false);
    }
    S_API HSteamUser S_CALLTYPE SteamAPI_GetHSteamUser() { return 1; }
    S_API void* S_CALLTYPE      SteamInternal_FindOrCreateUserInterface(HSteamUser steamUser, const char* version)
    {
        if (!std::strcmp(version, STEAMHTMLSURFACE_INTERFACE_VERSION)) return htmlAvailable ? &htmlSurface : nullptr;
        if (!std::strcmp(version, STEAMUSER_INTERFACE_VERSION)) return &user;
        if (!std::strcmp(version, STEAMAPPS_INTERFACE_VERSION)) return appsAvailable ? &apps : nullptr;
        if (!std::strcmp(version, STEAMFRIENDS_INTERFACE_VERSION)) return friendsAvailable ? &friends : nullptr;
        if (!std::strcmp(version, STEAMMATCHMAKING_INTERFACE_VERSION)) return &matchmaking;
        if (!std::strcmp(version, "SteamMatchMakingServers003"))
        {
            ++forwarded.serverLookups003;
            return serverInterfaces == MOCK_SERVERS_BOTH ? &servers003 : nullptr;
        }
        if (!std::strcmp(version, "SteamMatchMakingServers002"))
        {
            ++forwarded.serverLookups002;
            return serverInterfaces == MOCK_SERVERS_NONE ? nullptr : &servers002;
        }
        if (!std::strcmp(version, STEAMNETWORKINGSOCKETS_INTERFACE_VERSION)) return steamUser == 1 && snsInterfaces[0].sockets ? &clientSockets : nullptr;
        if (!std::strcmp(version, STEAMNETWORKING_INTERFACE_VERSION)) return steamUser == 1 ? &networking : nullptr;
        // The global utilities (user 0) exist once the client is initialized.
        if (!std::strcmp(version, STEAMNETWORKINGUTILS_INTERFACE_VERSION)) return clientInitialized && !steamUser && snsInterfaces[0].utils ? &utils : nullptr;
        if (!std::strcmp(version, STEAMUTILS_INTERFACE_VERSION)) return clientInitialized && !steamUser ? &steamUtils : nullptr;
        return nullptr;
    }
    S_API ESteamAPIInitResult S_CALLTYPE SteamInternal_GameServer_Init_V2(uint32, uint16, uint16, EServerMode mode, const char*, const char* versions, SteamErrMsg*)
    {
        forwarded.mode = mode;
        // The bridge must pass the interface list that SteamGameServer_InitEx would pass.
        if (!versions || std::strcmp(versions, STEAMUTILS_INTERFACE_VERSION)) return k_ESteamAPIInitResult_VersionMismatch;
        serverInitialized = true;
        return k_ESteamAPIInitResult_OK;
    }
    S_API void S_CALLTYPE SteamGameServer_Shutdown()
    {
        std::erase_if(queue, [](const Queued& q) { return IsSessionCallback(q, true); });
        serverInitialized = false;
        if (!clientInitialized) relayStatus = InitialRelayNetworkStatus();
        serverSockets.next = 0;
        serverSockets.ResetAuthentication();
        server.authSessions.clear();
        ++serverShutdowns;
    }
    S_API void S_CALLTYPE       SteamGameServer_RunCallbacks() { Dispatch(true); }
    S_API HSteamUser S_CALLTYPE SteamGameServer_GetHSteamUser() { return 2; }
    S_API void* S_CALLTYPE      SteamInternal_FindOrCreateGameServerInterface(HSteamUser steamUser, const char* version)
    {
        if (!serverInitialized) return nullptr;
        if (!std::strcmp(version, STEAMGAMESERVER_INTERFACE_VERSION)) return &server;
        if (!std::strcmp(version, STEAMNETWORKINGSOCKETS_INTERFACE_VERSION)) return steamUser == 2 && snsInterfaces[1].sockets ? &serverSockets : nullptr;
        if (!std::strcmp(version, STEAMNETWORKINGUTILS_INTERFACE_VERSION)) return !steamUser && snsInterfaces[1].utils ? &serverUtils : nullptr;
        return nullptr;
    }
    S_API void S_CALLTYPE MockHostSetHTMLSurface(int available, int initFailure)
    {
        htmlAvailable   = available != 0;
        htmlInitFailure = initFailure != 0;
    }
    // Nonzero when the surface is shut down and has no pending creation or live browser.
    S_API int S_CALLTYPE MockHostIsHTMLIdle() { return !htmlSurface.active && htmlSurface.results.empty() && htmlSurface.live.empty(); }
    S_API int S_CALLTYPE MockHostHTMLBrowserCount() { return int(htmlSurface.live.size()); }
    // Queues HTML_BrowserRestarted_t, which replaces browser with a new handle.
    S_API void S_CALLTYPE MockHostRestartHTMLBrowser(uint32_t browser)
    {
        HTML_BrowserRestarted_t event{};
        event.unOldBrowserHandle = browser;
        event.unBrowserHandle    = ++htmlSurface.lastBrowser;
        htmlSurface.live.erase(browser);
        htmlSurface.live.insert(event.unBrowserHandle);
        htmlSurface.Queue(event);
    }
    S_API void S_CALLTYPE SteamAPI_RegisterCallResult(CCallbackBase* callback, SteamAPICall_t id) { htmlSurface.results[id] = callback; }
    S_API void S_CALLTYPE SteamAPI_UnregisterCallResult(CCallbackBase*, SteamAPICall_t id) { htmlSurface.results.erase(id); }
    S_API void S_CALLTYPE SteamAPI_RegisterCallback(CCallbackBase* callback, int) { callbacks.push_back(callback); }
    S_API void S_CALLTYPE SteamAPI_UnregisterCallback(CCallbackBase* callback)
    {
        if (callback->GetICallback() == SteamNetConnectionStatusChangedCallback_t::k_iCallback)
        {
            const auto& sockets              = Peek::GameServer(callback) ? serverSockets : clientSockets;
            forwarded.handlesAtSNSUnregister = int(sockets.connections.size() + sockets.listeners.size() + sockets.groups.size());
        }
        std::erase(callbacks, callback);
    }
    S_API void S_CALLTYPE SteamAPI_UseBreakpadCrashHandler(const char* version, const char* date, const char* time, bool fullMemoryDumps, void*, PFNPreMinidumpCallback)
    {
        ++forwarded.breakpadCalls;
        std::snprintf(forwarded.breakpadVersion, sizeof(forwarded.breakpadVersion), "%s", version);
        std::snprintf(forwarded.breakpadDate, sizeof(forwarded.breakpadDate), "%s", date);
        std::snprintf(forwarded.breakpadTime, sizeof(forwarded.breakpadTime), "%s", time);
        forwarded.breakpadFullMemoryDumps = fullMemoryDumps;
    }
    S_API void S_CALLTYPE SteamAPI_SetBreakpadAppID(uint32 appID) { forwarded.breakpadAppID = appID; }

    // Fixture control.
    S_API void S_CALLTYPE MockHostSetSNSSendResult(int result) { snsSendResult = EResult(result); }
    // Whether SteamNetworkingUtils::AllocateMessage returns NULL.
    S_API void S_CALLTYPE MockHostSetSNSAllocateFails(int fails) { snsAllocateFails = fails != 0; }
    // Whether the next initialization of the client (gameServer 0) or the game server (1) gets its
    // SteamNetworkingSockets and SteamNetworkingUtils.
    S_API void S_CALLTYPE MockHostSetSNSInterfaces(int gameServer, int sockets, int utils)
    {
        auto& interfaces   = snsInterfaces[gameServer ? 1 : 0];
        interfaces.sockets = sockets != 0;
        interfaces.utils   = utils != 0;
    }
    // route is a MOCK_SNS_ROUTE_* value, and flags are the k_nSteamNetworkConnectionInfoFlags_* bits to
    // report besides the path's own. Both apply to the P2P connections that exist and to later ones.
    S_API void S_CALLTYPE MockHostSetSNSRoute(int route, int flags)
    {
        snsRoute      = route;
        snsRouteFlags = flags;
        for (auto* sockets : {&clientSockets, &serverSockets})
            for (auto& [id, connection] : sockets->connections)
                if (connection.p2p) ApplyRoute(connection.info);
    }
    // Changes the relay network status, which may fill Steam's diagnostics buffer, and reports it on
    // every initialized pipe.
    S_API void S_CALLTYPE MockHostSetSNSRelayNetwork(int availability, int networkConfig, int anyRelay, int pingInProgress, const char* debug)
    {
        relayStatus.m_eAvail                     = ESteamNetworkingAvailability(availability);
        relayStatus.m_eAvailNetworkConfig        = ESteamNetworkingAvailability(networkConfig);
        relayStatus.m_eAvailAnyRelay             = ESteamNetworkingAvailability(anyRelay);
        relayStatus.m_bPingMeasurementInProgress = pingInProgress;
        // Like Steam's own buffer, text that fills it is not NUL-terminated.
        std::memset(relayStatus.m_debugMsg, 0, sizeof(relayStatus.m_debugMsg));
        std::string(debug ? debug : "").copy(relayStatus.m_debugMsg, sizeof(relayStatus.m_debugMsg));
        QueueRelayNetworkStatus();
    }
    // fault is a MOCK_SNS_CONFIG_READ_* value that applies to every configuration read.
    S_API void S_CALLTYPE MockHostSetSNSConfigReadFault(int fault) { configReadFault = fault; }
    // Sets the session's authentication status and diagnostics, which may fill Steam's buffer.
    S_API void S_CALLTYPE MockHostSetSNSAuthentication(int gameServer, int availability, const char* debug)
    {
        auto& sockets               = gameServer ? serverSockets : clientSockets;
        sockets.authentication      = ESteamNetworkingAvailability(availability);
        sockets.authenticationDebug = debug ? debug : "";
    }
    S_API void S_CALLTYPE MockHostSetFailInit(int value) { failInit = value; }
    S_API void S_CALLTYPE MockHostSetVoiceResult(int value) { voiceResult = value; }
    // mode is a MOCK_AUTH_TICKET_* value for the following GetAuthSessionTicket calls.
    S_API void S_CALLTYPE MockHostSetAuthTicket(int mode) { authTicketMode = mode; }
    // The EBeginAuthSessionResult of the following BeginAuthSession calls that are not duplicates.
    S_API void S_CALLTYPE MockHostSetBeginAuthSession(int result) { beginAuthSessionResult = EBeginAuthSessionResult(result); }
    // Applies to the next client initialization. A NULL language makes SteamApps return NULL.
    S_API void S_CALLTYPE MockHostSetApps(int available, const char* language, int lowViolence, int vacBanned)
    {
        appsAvailable   = available != 0;
        appsHasLanguage = language != nullptr;
        appsLowViolence = lowViolence != 0;
        appsVACBanned   = vacBanned != 0;
        std::snprintf(appsLanguage, sizeof(appsLanguage), "%s", language ? language : "");
    }
    S_API void S_CALLTYPE MockHostSetLaunchCommandLine(const char* commandLine)
    {
        std::snprintf(appsLaunchCommandLine, sizeof(appsLaunchCommandLine), "%s", commandLine ? commandLine : "");
    }
    S_API void S_CALLTYPE MockHostSetFriends(int available) { friendsAvailable = available != 0; }
    S_API void S_CALLTYPE MockHostSetServerInterfaces(int interfaces)
    {
        serverInterfaces           = interfaces;
        forwarded.serverLookups003 = forwarded.serverLookups002 = 0;
        forwarded.listsReleased = forwarded.listCancels = forwarded.listRefreshes = forwarded.queriesCancelled = 0;
    }
    // Sets the details of server 0 in every list.
    S_API void S_CALLTYPE MockHostSetServerDetails(const char* name, const char* map, int players)
    {
        WithMockServers([&](auto& servers) {
            auto& details = servers.details;
            details       = {};
            details.m_NetAdr.Init(0x0a000001, 27016, 27015);
            if constexpr (requires { details.SetName(name); })
                details.SetName(name);
            else
                std::snprintf(details.m_szServerName, sizeof(details.m_szServerName), "%s", name);
            std::snprintf(details.m_szMap, sizeof(details.m_szMap), "%s", map);
            std::snprintf(details.m_szGameDir, sizeof(details.m_szGameDir), "valve");
            details.m_nAppID      = 70;
            details.m_nPlayers    = players;
            details.m_nMaxPlayers = 32;
            details.m_bSecure     = true;
            details.m_steamID     = CSteamID(uint64(MockGameServerSteamID));
        });
    }
    // Queues an answer (MOCK_LIST_*) of the last server list request; value is the server index or
    // the EMatchMakingServerResponse.
    S_API void S_CALLTYPE MockHostServerListAnswer(int answer, int value)
    {
        WithMockServers([&](auto& servers) {
            auto response = servers.lastList;
            auto request  = servers.lastRequest;
            answers.push_back([=] {
                if (!*static_cast<int*>(request)) return;
                if (answer == MOCK_LIST_RESPONDED) response->ServerResponded(request, value);
                else if (answer == MOCK_LIST_FAILED)
                    response->ServerFailedToRespond(request, value);
                else
                    response->RefreshComplete(request, EMatchMakingServerResponse(value));
            });
        });
    }
    // Queues the answer of the last ping query: the server 0 details, or a failure.
    S_API void S_CALLTYPE MockHostPingAnswer(int responded)
    {
        WithMockServers([&](auto& servers) {
            auto response = servers.lastPing;
            auto query    = servers.lastQuery;
            answers.push_back([=, &servers] {
                if (!servers.Answers(query)) return;
                if (responded) response->ServerResponded(servers.details);
                else
                    response->ServerFailedToRespond();
            });
        });
    }
    // Queues an answer (MOCK_PLAYERS_*) of the last player query.
    S_API void S_CALLTYPE MockHostPlayersAnswer(int answer)
    {
        WithMockServers([&](auto& servers) {
            auto response = servers.lastPlayers;
            auto query    = servers.lastQuery;
            answers.push_back([=, &servers] {
                if (!servers.Answers(query)) return;
                if (answer == MOCK_PLAYERS_PLAYER) response->AddPlayerToList("player", 3, 1.5f);
                else if (answer == MOCK_PLAYERS_FAILED)
                    response->PlayersFailedToRespond();
                else
                    response->PlayersRefreshComplete();
            });
        });
    }
    S_API int S_CALLTYPE MockHostStat(int which)
    {
        switch (which)
        {
            case MOCK_HOST_SHUTDOWNS: return shutdowns;
            case MOCK_HOST_SERVER_SHUTDOWNS: return serverShutdowns;
            case MOCK_HOST_CALLBACKS: return int(callbacks.size());
            case MOCK_SNS_MESSAGES: return snsMessages;
            case MOCK_SNS_HANDLES:
                return int(clientSockets.connections.size() + clientSockets.listeners.size() + clientSockets.groups.size() +
                           serverSockets.connections.size() + serverSockets.listeners.size() + serverSockets.groups.size());
            default: return int(queue.size());
        }
    }
    S_API const void* S_CALLTYPE MockHostForwarded() { return &forwarded; }
    S_API void S_CALLTYPE        MockHostQueue(int id, int gameServer, const void* payload, int bytes)
    {
        auto data = static_cast<const char*>(payload);
        queue.push_back({id, gameServer != 0, data && bytes > 0 ? std::vector<char>(data, data + bytes) : std::vector<char>()});
    }
    // Queues a FakeIP datagram of bytes bytes, from an IP address or a SteamID (MOCK_FAKE_FROM_*).
    S_API void S_CALLTYPE MockHostQueueFakeMessage(int from, uint32_t ip, uint16_t port, int bytes)
    {
        auto message = new FakeMessage;
        message->bytes.assign(size_t(bytes), 'f');
        message->m_pData      = message->bytes.data();
        message->m_cbSize     = bytes;
        message->m_pfnRelease = ReleaseFakeMessage;
        if (from == MOCK_FAKE_FROM_IP) message->m_identityPeer.SetIPv4Addr(ip, port);
        else
            message->m_identityPeer.SetSteamID64(76561198000000004);
        fakeMessages.push_back(message);
    }
    // Queues a legacy P2P packet of bytes bytes from a user on a channel.
    S_API void S_CALLTYPE MockHostQueueP2PPacket(uint64_t sender, int channel, int bytes)
    {
        p2pPackets.push_back({sender, channel, std::vector<char>(size_t(bytes), 'p')});
    }
    S_API void S_CALLTYPE MockHostSetFakeIP(int result, uint32_t ip, uint16_t port)
    {
        fakeIP              = {};
        fakeIP.m_eResult    = EResult(result);
        fakeIP.m_unIP       = ip;
        fakeIP.m_unPorts[0] = port;
    }
    // The debug output function the bridge installed. Steam may still call one it read before it was removed.
    S_API FSteamNetworkingSocketsDebugOutput S_CALLTYPE MockHostGetDebugOutput() { return debugOutput; }
    // Calls the debug output function the bridge installed; returns zero when none is.
    S_API int S_CALLTYPE MockHostEmitDebug(int level, const char* text)
    {
        auto function = debugOutput.load();
        if (!function) return 0;
        function(ESteamNetworkingSocketsDebugOutputType(level), text);
        return 1;
    }
}
