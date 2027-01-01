#pragma once
#include <stdint.h>

// Arguments that MockHost.cpp records from the bridge.
struct MockHostForwardedData
{
    uint64_t serverSteamID;
    uint32_t ip;
    uint16_t port;
    bool     secure;
    uint32_t terminated;
    char     product[64];
    char     key[64];
    char     value[64];
    uint32_t authIP;
    uint32_t authBytes;
    uint32_t pcmRate;
    int      mode;
    uint32_t pcmRequested;
    // FakeIP ports and the datagrams sent through them.
    int      portIndex;
    int      portsCreated;
    int      portsDestroyed;
    uint32_t sendIP;
    uint16_t sendPort;
    uint32_t sendBytes;
    int      sendFlags;
    uint32_t cleanupIP;
    uint16_t cleanupPort;
    int      messagesReleased;
    int      fakeIPPorts;
    // Legacy P2P packets and sessions.
    uint64_t p2pSendSteamID;
    uint32_t p2pSendBytes;
    int      p2pSendType;
    int      p2pSendChannel;
    uint64_t p2pAcceptedSteamID;
    uint64_t p2pClosedSteamID;
    int      debugLevel;
    int      snsFlags, snsKey, snsValue, snsScope, snsType;
    float    snsFloatValue;
    int      connectionsAtListenerClose, listenersAtGroupDestroy, handlesAtSNSUnregister;
    bool     snsLinger;
    // InitAuthentication calls of the client [0] and the game server [1].
    int snsAuthenticationInits[2];
    // Session tickets: the server the last ticket was bound to, the native handle of the last
    // ticket issued and cancelled, and the authentication sessions the game server began and ended.
    uint64_t ticketServerSteamID;
    uint32_t issuedTicket;
    uint32_t cancelledTicket;
    int      ticketsCancelled;
    uint64_t beganSteamID;
    uint32_t beganBytes;
    uint64_t endedSteamID;
    int      sessionsEnded;
    // Server list requests (the SB_SERVER_LIST_* kind), their first filter and the calls made on them.
    int      serverLookups003, serverLookups002;
    int      listKind;
    uint32_t listAppID;
    uint32_t listFilters;
    char     listFilterKey[64];
    char     listFilterValue[64];
    int      listsReleased;
    int      listCancels;
    int      listRefreshes;
    int      refreshedServer;
    // Ping and player queries.
    uint32_t queryIP;
    uint16_t queryPort;
    int      queriesCancelled;
    // The favorite entry added or removed last.
    uint32_t favoriteAppID;
    uint32_t favoriteIP;
    uint16_t favoriteConnectionPort;
    uint16_t favoriteQueryPort;
    uint32_t favoriteFlags;
    uint32_t favoriteLastPlayed;
    // Breakpad registration.
    int      breakpadCalls;
    char     breakpadVersion[16];
    char     breakpadDate[16];
    char     breakpadTime[16];
    bool     breakpadFullMemoryDumps;
    uint32_t breakpadAppID;
    // P2P listen and connect arguments, and the relay network initializations with their maximum age.
    int      p2pListenPort;
    int      p2pConnectPort;
    uint64_t p2pRemoteSteamID;
    int      relayInits;
    float    relayMaxAge;
    // The priority and weight of the last lane in the latest ConfigureConnectionLanes.
    int snsLastPriority, snsLastWeight;
};
// The connection-wide queue time GetConnectionRealTimeStatus reports, in microseconds. Lane i
// reports MockQueueTime + i.
constexpr int64_t MockQueueTime = INT64_C(5000000000);
// The SteamIDs of the fixture's client and game server.
constexpr uint64_t MockClientSteamID     = 76561198000000001;
constexpr uint64_t MockGameServerSteamID = 90000000000000042;
// The path MockHostSetSNSRoute gives P2P connections. By default, as in Steam, a connection to a
// session of the process is a local pipe; the other paths simulate the game server as a remote
// peer reached through an SDR relay, through a TURN relay, or directly.
enum
{
    MOCK_SNS_ROUTE_LOCAL_PIPE = 0,
    MOCK_SNS_ROUTE_SDR        = 1,
    MOCK_SNS_ROUTE_TURN       = 2,
    MOCK_SNS_ROUTE_DIRECT     = 3
};
// The SteamNetworkingPOPIDs of an SDR path, "fra" for the relay and "sea" for the peer, and the
// peer's address on a direct path (198.51.100.7:27015).
constexpr uint32_t MockRelayPOP       = 0x667261;
constexpr uint32_t MockRemotePOP      = 0x736561;
constexpr uint32_t MockDirectPeerIPv4 = 0xc6336407;
constexpr uint16_t MockDirectPeerPort = 27015;
// Server browser interfaces offered to the next host session.
enum
{
    MOCK_SERVERS_BOTH,
    MOCK_SERVERS_ONLY_002,
    MOCK_SERVERS_NONE
};
// Answers MockHostServerListAnswer, MockHostPingAnswer and MockHostPlayersAnswer queue for the next
// client dispatch, as Steam answers ISteamMatchmakingServers requests in SteamAPI_RunCallbacks.
enum
{
    MOCK_LIST_RESPONDED = 0,
    MOCK_LIST_FAILED    = 1,
    MOCK_LIST_COMPLETE  = 2
};
enum
{
    MOCK_PLAYERS_PLAYER   = 0,
    MOCK_PLAYERS_FAILED   = 1,
    MOCK_PLAYERS_COMPLETE = 2
};
// Kinds of message MockHostQueueFakeMessage puts on a FakeIP port.
enum
{
    MOCK_FAKE_FROM_IP    = 0,
    MOCK_FAKE_FROM_STEAM = 1
};
// What MockHostSetAuthTicket makes GetAuthSessionTicket do: issue a ticket, issue none, or issue a
// handle with an empty ticket.
enum
{
    MOCK_AUTH_TICKET_ISSUE  = 0,
    MOCK_AUTH_TICKET_REFUSE = 1,
    MOCK_AUTH_TICKET_EMPTY  = 2
};
// The ticket the fixture issues; its NUL is not part of the ticket.
constexpr char MockAuthTicket[] = "sess";
enum
{
    MOCK_AUTH_TICKET_BYTES = sizeof(MockAuthTicket) - 1
};
enum
{
    MOCK_HOST_SHUTDOWNS        = 0,
    MOCK_HOST_SERVER_SHUTDOWNS = 1,
    MOCK_HOST_CALLBACKS        = 2,
    MOCK_HOST_QUEUED           = 3,
    MOCK_SNS_MESSAGES,
    MOCK_SNS_HANDLES
};
// The mock's own default for an int32 SteamNetworkingSockets setting that nobody set.
enum
{
    MOCK_SNS_DEFAULT_CONFIG_VALUE = 1024
};
// What MockHostSetSNSConfigReadFault makes GetConfigValue do: answer normally, not know the key,
// or succeed with a value of the wrong type or size.
enum
{
    MOCK_SNS_CONFIG_READ_OK          = 0,
    MOCK_SNS_CONFIG_READ_UNKNOWN_KEY = 1,
    MOCK_SNS_CONFIG_READ_WRONG_TYPE  = 2,
    MOCK_SNS_CONFIG_READ_WRONG_SIZE  = 3
};
