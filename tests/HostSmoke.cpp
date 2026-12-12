// Loader and authentication smoke check against a real Steam client. Not run by CTest:
// it needs a running, logged-in Steam client and steam_appid.txt in the working directory.
// Usage: SteamBridgeHostSmoke <steam_api runtime> [seconds] [session]
// By default the client authenticates with the legacy ticket. "session" uses a session ticket
// bound to the game server instead, then checks that a ticket bound to another server is refused.
#include <SteamAPIBridge.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

// Values of Steam's EAuthSessionResponse; the check builds with the bridge header alone.
constexpr int32_t AuthSessionResponseOK                     = 0;  // k_EAuthSessionResponseOK
constexpr int32_t AuthSessionResponseNetworkIdentityFailure = 10; // k_EAuthSessionResponseAuthTicketNetworkIdentityFailure

static bool                  approved, denied, loggedOn;
static int                   verdicts;
static int32_t               lastVerdict = -1;
static void STEAMBRIDGE_CALL OnServer(void*, const SteamBridgeServerEvent* event)
{
    std::printf("server event %u result %d secure %u reason %u steamID %llu %s\n", event->kind, event->result, event->secure, event->reason, (unsigned long long)event->steamID, event->text);
    loggedOn |= event->kind == SB_SERVER_LOGON_SUCCESS;
    approved |= event->kind == SB_SERVER_CLIENT_APPROVE;
    denied |= event->kind == SB_SERVER_CLIENT_DENY;
    if (event->kind == SB_SERVER_AUTH_SESSION_RESPONSE)
    {
        lastVerdict = event->result;
        ++verdicts;
    }
}
static void STEAMBRIDGE_CALL OnClient(void*, const SteamBridgeClientEvent* event)
{
    if (event->kind == SB_CLIENT_AUTH_TICKET_RESPONSE) std::printf("ticket %u registered with result %d\n", event->authTicket, event->result);
}

// Authenticates the client with the legacy, IPv4-bound ticket.
static void BeginLegacyAuthentication(uint64_t serverID)
{
    char     ticket[SB_AUTH_TICKET_BYTES];
    uint32_t size{};
    // 127.0.0.1 in host order for the client, network order for the server.
    SteamBridgeStatus initiate = SteamBridge_UserInitiateGameConnection(ticket, sizeof(ticket), serverID, 0x7f000001, 27115, SteamBridge_ServerIsSecure(), &size);
    uint64_t          user{};
    SteamBridgeStatus connect = SteamBridge_ServerSendUserConnectAndAuthenticate(0x0100007f, ticket, size, &user);
    std::printf("server steamID %llu ticket %u bytes (%d), connect %d user %llu\n", (unsigned long long)serverID, size, initiate, connect, (unsigned long long)user);
}
// Issues a session ticket bound to boundServerID and begins the client's session with it.
// Returns the ticket handle; *begun tells whether Steam opened the session.
static SteamBridgeAuthTicketHandle BeginSessionAuthentication(uint64_t boundServerID, uint64_t clientID, bool* begun)
{
    char                        ticket[SB_AUTH_TICKET_BYTES];
    uint32_t                    size{};
    SteamBridgeAuthTicketHandle handle{};
    SteamBridgeStatus           issue = SteamBridge_UserGetAuthSessionTicket(boundServerID, ticket, sizeof(ticket), &size, &handle);
    int32_t                     result{};
    SteamBridgeStatus           begin = SteamBridge_ServerBeginAuthSession(clientID, ticket, size, &result);
    std::printf("ticket %u bound to %llu: %u bytes (%d), begin %d result %d\n", handle, (unsigned long long)boundServerID, size, issue, begin, result);
    *begun = begin == SB_OK;
    return handle;
}

int main(int argc, char** argv)
{
    if (argc < 2) return 2;
    int  seconds = argc > 2 ? std::atoi(argv[2]) : 20;
    bool session = argc > 3 && !std::strcmp(argv[3], "session");
    if (SteamBridgeStatus status = SteamBridge_HostInit(argv[1], 1))
    {
        std::printf("SteamBridge_HostInit failed: %d\n", status);
        return 1;
    }
    uint64_t id{};
    char     name[64]{};
    SteamBridge_UserGetSteamID(&id);
    SteamBridge_UserGetPersonaName(name, sizeof(name));
    std::printf("client steamID %llu persona %s optimal voice rate %u\n", (unsigned long long)id, name, SteamBridge_VoiceGetOptimalSampleRate());
    SteamBridge_HostSetClientCallback(OnClient, nullptr);
    SteamBridge_ServerSetCallback(OnServer, nullptr);
    if (SteamBridge_ServerInit(0, 27115, 27115, SB_SERVER_MODE_AUTHENTICATION, "1.0.0.0") || SteamBridge_ServerSetProduct("valve") || SteamBridge_ServerSetModDir("valve") || SteamBridge_ServerSetGameDescription("Half-Life") || SteamBridge_ServerLogOnAnonymous())
    {
        std::printf("game server initialization failed\n");
        SteamBridge_HostShutdown();
        return 1;
    }
    // Session steps: 0 waits for logon, 1 waits for the verdict on a ticket bound to this server,
    // 2 for the verdict on a ticket bound to another server, 3 is done.
    int                         step     = 0;
    bool                        accepted = false, refused = false, begun = false;
    SteamBridgeAuthTicketHandle ticket{};
    for (int tick = 0; tick < seconds * 10 && !approved && !denied && step < 3; ++tick)
    {
        SteamBridge_HostRunCallbacks();
        SteamBridge_ServerRunCallbacks();
        uint64_t serverID = SteamBridge_ServerGetSteamID();
        if (loggedOn && step == 0)
        {
            step = session ? 1 : 3;
            if (session) ticket = BeginSessionAuthentication(serverID, id, &begun);
            else
                BeginLegacyAuthentication(serverID);
        }
        // A verdict, or a session Steam did not open, ends the current step.
        bool answered = verdicts > 0 || (step && step < 3 && !begun);
        if (step == 1 && answered)
        {
            accepted = begun && lastVerdict == AuthSessionResponseOK;
            SteamBridge_ServerEndAuthSession(id);
            SteamBridge_UserCancelAuthTicket(ticket);
            verdicts = 0;
            // Another valid game server SteamID: the account ID's lowest bit differs.
            ticket = BeginSessionAuthentication(serverID ^ 1, id, &begun);
            step   = 2;
        }
        else if (step == 2 && answered)
        {
            // Only Steam's identity check counts: the first ticket's cancellation may still answer
            // for the same player.
            refused = !begun || lastVerdict == AuthSessionResponseNetworkIdentityFailure;
            SteamBridge_ServerEndAuthSession(id);
            SteamBridge_UserCancelAuthTicket(ticket);
            step = 3;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    std::printf("logged on %d approved %d denied %d\n", loggedOn, approved, denied);
    if (session) std::printf("session ticket accepted %d, ticket for another server refused %d (verdict %d)\n", accepted, refused, lastVerdict);
    SteamBridge_HostShutdown();
    return (session ? accepted && refused : approved) ? 0 : 1;
}
