// Loader and authentication smoke check against a real Steam client. Not run by CTest:
// it needs a running, logged-in Steam client and steam_appid.txt in the working directory.
// Usage: SteamBridgeHostSmoke <steam_api runtime> [seconds] [session]
// By default the client authenticates with the legacy ticket. "session" uses a session ticket
// bound to the game server instead, then checks that Steam refuses a ticket bound to another server.
#include <SteamAPIBridge.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <thread>
#include <utility>

// Values of Steam's EAuthSessionResponse; the check builds with the bridge header alone.
constexpr int32_t AuthSessionResponseOK                     = 0;  // k_EAuthSessionResponseOK
constexpr int32_t AuthSessionResponseNetworkIdentityFailure = 10; // k_EAuthSessionResponseAuthTicketNetworkIdentityFailure
// InitiateGameConnection_DEPRECATED asks for at least 2048 bytes.
constexpr uint32_t LegacyTicketBytes = 2048;
// The game server's port, and 127.0.0.1 in host order for the client, network order for the server.
constexpr uint16_t ServerPort           = 27115;
constexpr uint32_t LoopbackHostOrder    = 0x7f000001;
constexpr uint32_t LoopbackNetworkOrder = 0x0100007f;
// Flipping the lowest bit of a game server's account ID names another valid game server.
constexpr uint64_t OtherServerAccountBit = 1;
constexpr auto     Tick                  = std::chrono::milliseconds(100);

enum class Step
{
    WaitForLogon,
    WaitForApproval,     // Legacy: GSClientApprove or GSClientDeny.
    WaitForOwnVerdict,   // Session: the verdict on a ticket bound to this server.
    BeginOtherTicket,    // Session: begin again once a dispatch dropped the first session's verdicts.
    WaitForOtherVerdict, // Session: the verdict on a ticket bound to another server.
    Done
};

static bool                   approved, denied, loggedOn;
static std::optional<int32_t> verdict;
static void STEAMBRIDGE_CALL  OnServer(void*, const SteamBridgeServerEvent* event)
{
    std::printf("server event %u result %d secure %u reason %u steamID %llu %s\n", event->kind, event->result, event->secure, event->reason, (unsigned long long)event->steamID, event->text);
    loggedOn |= event->kind == SB_SERVER_LOGON_SUCCESS;
    approved |= event->kind == SB_SERVER_CLIENT_APPROVE;
    denied |= event->kind == SB_SERVER_CLIENT_DENY;
    if (event->kind == SB_SERVER_AUTH_SESSION_RESPONSE) verdict = event->result;
}
static void STEAMBRIDGE_CALL OnClient(void*, const SteamBridgeClientEvent* event)
{
    if (event->kind == SB_CLIENT_AUTH_TICKET_RESPONSE) std::printf("ticket %u registered with result %d\n", event->authTicket, event->result);
}

// Authenticates the client with the legacy, IPv4-bound ticket.
static void BeginLegacyAuthentication(uint64_t serverID)
{
    char              ticket[LegacyTicketBytes];
    uint32_t          size{};
    SteamBridgeStatus initiate = SteamBridge_UserInitiateGameConnection(ticket, sizeof(ticket), serverID, LoopbackHostOrder, ServerPort, SteamBridge_ServerIsSecure(), &size);
    uint64_t          user{};
    SteamBridgeStatus connect = SteamBridge_ServerSendUserConnectAndAuthenticate(LoopbackNetworkOrder, ticket, size, &user);
    std::printf("server steamID %llu ticket %u bytes (%d), connect %d user %llu\n", (unsigned long long)serverID, size, initiate, connect, (unsigned long long)user);
}
// Issues a session ticket bound to boundServerID and begins the client's session with it. False
// when Steam issued no ticket or did not open the session. The ticket stays held until shutdown,
// so its cancellation cannot answer for a later session of the same player.
static bool BeginSessionAuthentication(uint64_t boundServerID, uint64_t clientID)
{
    char                        ticket[SB_AUTH_TICKET_BYTES];
    uint32_t                    size{};
    SteamBridgeAuthTicketHandle handle{};
    if (SteamBridgeStatus issue = SteamBridge_UserGetAuthSessionTicket(boundServerID, ticket, sizeof(ticket), &size, &handle))
    {
        std::printf("no ticket bound to %llu (%d)\n", (unsigned long long)boundServerID, issue);
        return false;
    }
    int32_t           result{};
    SteamBridgeStatus begin = SteamBridge_ServerBeginAuthSession(clientID, ticket, size, &result);
    std::printf("ticket %u bound to %llu: %u bytes, begin %d result %d\n", handle, (unsigned long long)boundServerID, size, begin, result);
    return begin == SB_OK;
}

int main(int argc, char** argv)
{
    if (argc < 2) return 2;
    const int  seconds = argc > 2 ? std::atoi(argv[2]) : 20;
    const bool session = argc > 3 && !std::strcmp(argv[3], "session");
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
    if (SteamBridge_ServerInit(0, ServerPort, ServerPort, SB_SERVER_MODE_AUTHENTICATION, "1.0.0.0") || SteamBridge_ServerSetProduct("valve") || SteamBridge_ServerSetModDir("valve") || SteamBridge_ServerSetGameDescription("Half-Life") || SteamBridge_ServerLogOnAnonymous())
    {
        std::printf("game server initialization failed\n");
        SteamBridge_HostShutdown();
        return 1;
    }
    Step        step     = Step::WaitForLogon;
    bool        accepted = false, otherRefused = false;
    const char* otherOutcome = "inconclusive: no verdict before the timeout";
    const auto  deadline     = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    while (step != Step::Done && std::chrono::steady_clock::now() < deadline)
    {
        SteamBridge_HostRunCallbacks();
        SteamBridge_ServerRunCallbacks();
        const uint64_t               serverID = SteamBridge_ServerGetSteamID();
        const std::optional<int32_t> answer   = std::exchange(verdict, std::nullopt);
        switch (step)
        {
            case Step::WaitForLogon:
                if (!loggedOn) break;
                if (!session)
                {
                    BeginLegacyAuthentication(serverID);
                    step = Step::WaitForApproval;
                }
                else
                {
                    step = BeginSessionAuthentication(serverID, id) ? Step::WaitForOwnVerdict : Step::Done;
                }
                break;
            case Step::WaitForApproval:
                if (approved || denied) step = Step::Done;
                break;
            case Step::WaitForOwnVerdict:
                if (!answer) break;
                accepted = *answer == AuthSessionResponseOK;
                SteamBridge_ServerEndAuthSession(id);
                step = accepted ? Step::BeginOtherTicket : Step::Done;
                break;
            case Step::BeginOtherTicket:
                if (BeginSessionAuthentication(serverID ^ OtherServerAccountBit, id))
                {
                    step = Step::WaitForOtherVerdict;
                }
                else
                {
                    otherOutcome = "inconclusive: Steam did not take the ticket";
                    step         = Step::Done;
                }
                break;
            case Step::WaitForOtherVerdict:
                // Other verdicts say nothing about the binding.
                if (answer == AuthSessionResponseNetworkIdentityFailure)
                {
                    otherRefused = true;
                    otherOutcome = "refused by Steam's identity check";
                    step         = Step::Done;
                }
                else if (answer == AuthSessionResponseOK)
                {
                    otherOutcome = "accepted, so Steam did not enforce the binding";
                    step         = Step::Done;
                }
                break;
            case Step::Done:
                break;
        }
        std::this_thread::sleep_for(Tick);
    }
    std::printf("logged on %d approved %d denied %d\n", loggedOn, approved, denied);
    if (session) std::printf("session ticket accepted %d, ticket for another server %s\n", accepted, otherOutcome);
    SteamBridge_HostShutdown();
    return (session ? accepted && otherRefused : approved) ? 0 : 1;
}
