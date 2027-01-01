#pragma once
#include <cstddef>

// Windows x86 ABI declarations, derived from Valve SDK v1.22/v1.23:
// https://github.com/rlabrecque/SteamworksSDK/tree/8cfe062785c4568840eb2679a7076f309bafb05f/public/steam
// https://github.com/rlabrecque/SteamworksSDK/tree/b74ea091c52a341a7cf6c1349c625a61f1eb3e3b/public/steam
// Only the used User016 prefix is declared. Never cast it to modern ISteamUser.
namespace legacy
{
class User016
{
public:
    virtual HSteamUser GetHSteamUser() = 0;
    virtual bool       BLoggedOn()     = 0;
    virtual CSteamID   GetSteamID()    = 0;
};
class Screenshots001
{
public:
    virtual ScreenshotHandle WriteScreenshot(void*, uint32, int, int)                   = 0;
    virtual ScreenshotHandle AddScreenshotToLibrary(const char*, const char*, int, int) = 0;
    virtual void             TriggerScreenshot()                                        = 0;
    virtual void             HookScreenshots(bool)                                      = 0;
    virtual bool             SetLocation(ScreenshotHandle, const char*)                 = 0;
    virtual bool             TagUser(ScreenshotHandle, CSteamID)                        = 0;
};
class Client012
{
public:
    virtual HSteamPipe CreateSteamPipe()                                                = 0;
    virtual bool       BReleaseSteamPipe(HSteamPipe)                                    = 0;
    virtual HSteamUser ConnectToGlobalUser(HSteamPipe)                                  = 0;
    virtual HSteamUser CreateLocalUser(HSteamPipe*, EAccountType)                       = 0;
    virtual void       ReleaseUser(HSteamPipe, HSteamUser)                              = 0;
    virtual void*      GetISteamUser(HSteamUser, HSteamPipe, const char*)               = 0;
    virtual void*      GetISteamGameServer(HSteamUser, HSteamPipe, const char*)         = 0;
    virtual void       SetLocalIPBinding(uint32, uint16)                                = 0;
    virtual void*      GetISteamFriends(HSteamUser, HSteamPipe, const char*)            = 0;
    virtual void*      GetISteamUtils(HSteamPipe, const char*)                          = 0;
    virtual void*      GetISteamMatchmaking(HSteamUser, HSteamPipe, const char*)        = 0;
    virtual void*      GetISteamMatchmakingServers(HSteamUser, HSteamPipe, const char*) = 0;
    virtual void*      GetISteamGenericInterface(HSteamUser, HSteamPipe, const char*)   = 0;
    virtual void*      GetISteamUserStats(HSteamUser, HSteamPipe, const char*)          = 0;
    virtual void*      GetISteamGameServerStats(HSteamUser, HSteamPipe, const char*)    = 0;
    virtual void*      GetISteamApps(HSteamUser, HSteamPipe, const char*)               = 0;
    virtual void*      GetISteamNetworking(HSteamUser, HSteamPipe, const char*)         = 0;
    virtual void*      GetISteamRemoteStorage(HSteamUser, HSteamPipe, const char*)      = 0;
    virtual void*      GetISteamScreenshots(HSteamUser, HSteamPipe, const char*)        = 0;
    virtual void       RunFrame()                                                       = 0;
    virtual uint32     GetIPCCallCount()                                                = 0;
    virtual void       SetWarningMessageHook(SteamAPIWarningMessageHook_t)              = 0;
    virtual bool       BShutdownIfAllPipesClosed()                                      = 0;
    // GetISteamPS3OverlayRender is PS3-only; it has no slot in the Windows ABI.
    virtual void* GetISteamHTTP(HSteamUser, HSteamPipe, const char*) = 0;
};

// Host mode, all platforms. Valve's isteammatchmaking.h and matchmakingtypes.h at
// https://github.com/MetaHookSv/SteamSDK/tree/3c1abaf6277f9f99fd16ef40557d6852820b848f/steam
// 002 ends at the SteamID. Both GetServerDetails and the ping callback borrow this shorter record.
struct ServerItem002
{
    servernetadr_t m_NetAdr;
    int            m_nPing;
    bool           m_bHadSuccessfulResponse, m_bDoNotRefresh;
    char           m_szGameDir[k_cbMaxGameServerGameDir];
    char           m_szMap[k_cbMaxGameServerMapName];
    char           m_szGameDescription[k_cbMaxGameServerGameDescription];
    uint32         m_nAppID;
    int            m_nPlayers, m_nMaxPlayers, m_nBotPlayers;
    bool           m_bPassword, m_bSecure;
    uint32         m_ulTimeLastPlayed;
    int            m_nServerVersion;
    char           m_szServerName[k_cbMaxGameServerName];
    char           m_szGameTags[k_cbMaxGameServerTags];
    CSteamID       m_steamID;

    const char* GetName() const { return m_szServerName[0] ? m_szServerName : m_NetAdr.GetConnectionAddressString(); }
};
static_assert(sizeof(ServerItem002) == 372 && offsetof(ServerItem002, m_steamID) == 364);

class PingResponse002
{
public:
    virtual void ServerResponded(ServerItem002& server) = 0;
    virtual void ServerFailedToRespond()                = 0;
};

// List, player and rules callbacks are unchanged. 003 inserted ServerFriends before CancelServerQuery.
class MatchmakingServers002
{
public:
    virtual HServerListRequest RequestInternetServerList(AppId_t, MatchMakingKeyValuePair_t**, uint32, ISteamMatchmakingServerListResponse*)  = 0;
    virtual HServerListRequest RequestLANServerList(AppId_t, ISteamMatchmakingServerListResponse*)                                            = 0;
    virtual HServerListRequest RequestFriendsServerList(AppId_t, MatchMakingKeyValuePair_t**, uint32, ISteamMatchmakingServerListResponse*)   = 0;
    virtual HServerListRequest RequestFavoritesServerList(AppId_t, MatchMakingKeyValuePair_t**, uint32, ISteamMatchmakingServerListResponse*) = 0;
    virtual HServerListRequest RequestHistoryServerList(AppId_t, MatchMakingKeyValuePair_t**, uint32, ISteamMatchmakingServerListResponse*)   = 0;
    virtual HServerListRequest RequestSpectatorServerList(AppId_t, MatchMakingKeyValuePair_t**, uint32, ISteamMatchmakingServerListResponse*) = 0;
    virtual void               ReleaseRequest(HServerListRequest)                                                                             = 0;
    virtual ServerItem002*     GetServerDetails(HServerListRequest, int)                                                                      = 0;
    virtual void               CancelQuery(HServerListRequest)                                                                                = 0;
    virtual void               RefreshQuery(HServerListRequest)                                                                               = 0;
    virtual bool               IsRefreshing(HServerListRequest)                                                                               = 0;
    virtual int                GetServerCount(HServerListRequest)                                                                             = 0;
    virtual void               RefreshServer(HServerListRequest, int)                                                                         = 0;
    virtual HServerQuery       PingServer(uint32, uint16, PingResponse002*)                                                                   = 0;
    virtual HServerQuery       PlayerDetails(uint32, uint16, ISteamMatchmakingPlayersResponse*)                                               = 0;
    virtual HServerQuery       ServerRules(uint32, uint16, ISteamMatchmakingRulesResponse*)                                                   = 0;
    virtual void               CancelServerQuery(HServerQuery)                                                                                = 0;
};
} // namespace legacy
