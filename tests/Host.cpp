#include "Platform.h"
#include "MockHost.h"
#include <SteamAPIBridge.h>
#include <steam/steam_api.h>
#include <steam/steam_gameserver.h>
#include <steam/steamnetworkingfakeip.h>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstring>
#include <initializer_list>
#include <thread>

using SetIntFn     = void(S_CALLTYPE*)(int);
using StatFn       = int(S_CALLTYPE*)(int);
using ForwardedFn  = const void*(S_CALLTYPE*)();
using QueueFn      = void(S_CALLTYPE*)(int, int, const void*, int);
using QueueFakeFn  = void(S_CALLTYPE*)(int, uint32_t, uint16_t, int);
using QueueP2PFn   = void(S_CALLTYPE*)(uint64_t, int, int);
using SetFakeIPFn  = void(S_CALLTYPE*)(int, uint32_t, uint16_t);
using EmitDebugFn  = int(S_CALLTYPE*)(int, const char*);
using SetAppsFn    = void(S_CALLTYPE*)(int, const char*, int, int);
using SetTextFn    = void(S_CALLTYPE*)(const char*);
using SetDetailsFn = void(S_CALLTYPE*)(const char*, const char*, int);
using AnswerFn     = void(S_CALLTYPE*)(int, int);
namespace mock
{
SetIntFn     failInit, voiceResult, setAuthTicket, setBeginAuthSession;
StatFn       stat;
ForwardedFn  getForwarded;
QueueFn      queue;
QueueFakeFn  queueFake;
QueueP2PFn   queueP2P;
SetFakeIPFn  setFakeIP;
EmitDebugFn  emitDebug;
SetAppsFn    setApps;
SetTextFn    setLaunchCommandLine;
SetIntFn     setFriends, setServerInterfaces, pingAnswer, playersAnswer;
SetDetailsFn setServerDetails;
AnswerFn     listAnswer;

// getForwarded matches the MockHostForwarded export, which returns const void*. Resolving it with a
// typed return would be an indirect call through an incompatible function type, which UBSan reports.
const MockHostForwardedData* forwarded()
{
    return static_cast<const MockHostForwardedData*>(getForwarded());
}
} // namespace mock
using namespace mock;

struct ClientEvents
{
    int                    count{};
    SteamBridgeClientEvent last{};
    bool                   shutdown{};
};
struct ServerEvents
{
    int                    count{};
    SteamBridgeServerEvent last{};
    bool                   shutdown{};
};
void STEAMBRIDGE_CALL OnClient(void* user, const SteamBridgeClientEvent* event)
{
    auto& e = *static_cast<ClientEvents*>(user);
    ++e.count;
    e.last = *event;
    if (e.shutdown)
    {
        SteamBridge_HostShutdown();
        // The bridge defers the shutdown until the dispatcher returns.
        assert(SteamBridge_HostIsActive());
    }
}
void STEAMBRIDGE_CALL OnServer(void* user, const SteamBridgeServerEvent* event)
{
    auto& e = *static_cast<ServerEvents*>(user);
    ++e.count;
    e.last = *event;
    if (e.shutdown) SteamBridge_ServerShutdown();
}
struct DebugOutput
{
    int  level{};
    char text[16]{};
} debugOutput;
void STEAMBRIDGE_CALL OnDebug(int32_t level, const char* message)
{
    debugOutput.level = level;
    std::strncpy(debugOutput.text, message, sizeof(debugOutput.text) - 1);
}
struct ServersEvents
{
    int                     count{};
    SteamBridgeServersEvent last{}, player{};
    // Released or cancelled from the callback, with the fixture's count at that moment.
    bool     release{};
    uint32_t cancel{};
    int      releasedInside{}, cancelledInside{};
};
void STEAMBRIDGE_CALL OnServers(void* user, const SteamBridgeServersEvent* event)
{
    auto& e = *static_cast<ServersEvents*>(user);
    ++e.count;
    e.last = *event;
    if (SB_SERVERS_PLAYER == event->kind) e.player = *event;
    if (e.release)
    {
        SteamBridge_ServersReleaseRequest(event->request);
        e.releasedInside = forwarded()->listsReleased;
    }
    if (e.cancel)
    {
        SteamBridge_ServersCancelServerQuery(e.cancel);
        e.cancelledInside = forwarded()->queriesCancelled;
    }
}
struct MatchmakingEvents
{
    int                         count{};
    SteamBridgeMatchmakingEvent first{}, last{};
};
void STEAMBRIDGE_CALL OnMatchmaking(void* user, const SteamBridgeMatchmakingEvent* event)
{
    auto& e = *static_cast<MatchmakingEvents*>(user);
    if (!e.count++) e.first = *event;
    e.last = *event;
}
template <class T> void Queue(const T& payload, bool gameServer) { queue(T::k_iCallback, gameServer, &payload, int(sizeof(T))); }

constexpr uint64_t P2PUser = 76561198000000004;

// Legacy P2P packets and session events of the client session.
void LegacyP2P(const ClientEvents& events)
{
    assert(SteamBridge_P2PIsAvailable());
    char data[SB_P2P_MAX_UNRELIABLE_BYTES + 1]{};
    assert(SB_OK == SteamBridge_P2PSend(P2PUser, data, SB_P2P_MAX_UNRELIABLE_BYTES, SB_P2P_SEND_UNRELIABLE, 1));
    assert(P2PUser == forwarded()->p2pSendSteamID && SB_P2P_MAX_UNRELIABLE_BYTES == forwarded()->p2pSendBytes);
    assert(k_EP2PSendUnreliable == forwarded()->p2pSendType && 1 == forwarded()->p2pSendChannel);
    assert(SB_FAILED == SteamBridge_P2PSend(P2PUser, data, sizeof(data), SB_P2P_SEND_UNRELIABLE, 0));
    assert(SB_OK == SteamBridge_P2PSend(P2PUser, data, sizeof(data), SB_P2P_SEND_RELIABLE, 0));
    assert(k_EP2PSendReliable == forwarded()->p2pSendType);
    assert(SB_INVALID_ARGUMENT == SteamBridge_P2PSend(0, data, 1, SB_P2P_SEND_UNRELIABLE, 0));
    assert(SB_INVALID_ARGUMENT == SteamBridge_P2PSend(P2PUser, data, 1, 1, 0));

    // Channels are separate, and a packet that does not fit is dropped without losing the next one.
    SteamBridgeP2PMessage message{};
    queueP2P(P2PUser, 1, 4);
    queueP2P(P2PUser, 0, 9);
    queueP2P(P2PUser, 0, 8);
    char received[8]{};
    assert(SB_OK == SteamBridge_P2PReceive(0, received, sizeof(received), &message));
    assert(SB_P2P_TOO_LARGE == message.kind && 9 == message.bytes && P2PUser == message.steamID && 0 == received[0]);
    assert(SB_OK == SteamBridge_P2PReceive(0, received, sizeof(received), &message));
    assert(SB_P2P_MESSAGE == message.kind && 8 == message.bytes && P2PUser == message.steamID && 'p' == received[7]);
    assert(SB_OK == SteamBridge_P2PReceive(0, received, sizeof(received), &message));
    assert(SB_P2P_NONE == message.kind && 0 == message.bytes && 0 == message.steamID);
    assert(SB_OK == SteamBridge_P2PReceive(1, received, sizeof(received), &message) && 4 == message.bytes);

    const int           before = events.count;
    P2PSessionRequest_t request{};
    request.m_steamIDRemote = CSteamID(uint64(P2PUser));
    Queue(request, false);
    SteamBridge_HostRunCallbacks();
    assert(before + 1 == events.count && SB_CLIENT_P2P_SESSION_REQUEST == events.last.kind && P2PUser == events.last.friendSteamID);
    // The bridge leaves the answer to the host.
    assert(0 == forwarded()->p2pAcceptedSteamID);
    assert(SB_OK == SteamBridge_P2PAcceptSession(P2PUser) && P2PUser == forwarded()->p2pAcceptedSteamID);
    P2PSessionConnectFail_t fail{};
    fail.m_steamIDRemote    = CSteamID(uint64(P2PUser));
    fail.m_eP2PSessionError = k_EP2PSessionErrorTimeout;
    Queue(fail, false);
    SteamBridge_HostRunCallbacks();
    assert(before + 2 == events.count && SB_CLIENT_P2P_SESSION_FAIL == events.last.kind);
    assert(P2PUser == events.last.friendSteamID && k_EP2PSessionErrorTimeout == events.last.result);
    assert(SB_OK == SteamBridge_P2PCloseSession(P2PUser) && P2PUser == forwarded()->p2pClosedSteamID);
    assert(SB_INVALID_ARGUMENT == SteamBridge_P2PAcceptSession(0) && SB_INVALID_ARGUMENT == SteamBridge_P2PCloseSession(0));
}

void Unavailable(const char* missing)
{
    assert(SB_UNAVAILABLE == SteamBridge_HostInit(missing, 1));
    assert(!SteamBridge_HostIsActive());
    uint32_t size = 9;
    char     ticket[8];
    assert(SB_UNAVAILABLE == SteamBridge_UserInitiateGameConnection(ticket, sizeof(ticket), 1, 2, 3, 0, &size));
    assert(0 == size);
    assert(SB_UNAVAILABLE == SteamBridge_ServerInit(0, 27015, 27015, SB_SERVER_MODE_SECURE, "1.0"));
    assert(0 == SteamBridge_VoiceGetOptimalSampleRate());
    char language[8] = "x";
    assert(SB_UNAVAILABLE == SteamBridge_UserGetCurrentGameLanguage(language, sizeof(language)));
    assert(0 == language[0]);
    uint32_t lowViolence = 1;
    assert(SB_UNAVAILABLE == SteamBridge_UserIsLowViolence(&lowViolence));
    assert(0 == lowViolence);
    char     launch[8]   = "x";
    uint32_t launchBytes = 9;
    assert(SB_UNAVAILABLE == SteamBridge_UserGetLaunchCommandLine(launch, sizeof(launch), &launchBytes));
    assert(0 == launch[0] && 0 == launchBytes);
    assert(SB_UNAVAILABLE == SteamBridge_HostUseBreakpadCrashHandler(missing, "1", "Oct  7 2024", "19:00:27", 0));
    assert(SB_UNAVAILABLE == SteamBridge_HostSetBreakpadAppID(70));
    SteamBridgeP2PMessage message{};
    assert(!SteamBridge_P2PIsAvailable());
    assert(SB_UNAVAILABLE == SteamBridge_P2PSend(P2PUser, "data", 4, SB_P2P_SEND_UNRELIABLE, 0));
    assert(SB_UNAVAILABLE == SteamBridge_P2PReceive(0, ticket, sizeof(ticket), &message));
    assert(SB_UNAVAILABLE == SteamBridge_P2PAcceptSession(P2PUser) && SB_UNAVAILABLE == SteamBridge_P2PCloseSession(P2PUser));
    SteamBridge_HostRunCallbacks();
    SteamBridge_HostShutdown();
}
// True while address is inside a loaded module.
bool IsLoaded(const void* address)
{
#if defined(_WIN32)
    HMODULE module{};
    return GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCSTR>(address), &module) != 0;
#else
    Dl_info info{};
    return dladdr(address, &info) != 0;
#endif
}
// Runs last: the handler keeps the runtime loaded for the rest of the process.
void Breakpad(const char* mock)
{
    assert(SB_INVALID_ARGUMENT == SteamBridge_HostUseBreakpadCrashHandler(mock, nullptr, "Oct  7 2024", "19:00:27", 0));
    assert(SB_OK == SteamBridge_HostInit(mock, 0));
    // The handler must be installed before the host initializes Steam.
    assert(SB_INVALID_ARGUMENT == SteamBridge_HostUseBreakpadCrashHandler(mock, "1", "Oct  7 2024", "19:00:27", 0));
    SteamBridge_HostShutdown();
    assert(0 == forwarded()->breakpadCalls);

    assert(SB_OK == SteamBridge_HostUseBreakpadCrashHandler(mock, "10257", "Oct  7 2024", "19:00:27", 1));
    assert(1 == forwarded()->breakpadCalls && forwarded()->breakpadFullMemoryDumps);
    assert(!std::strcmp("10257", forwarded()->breakpadVersion) && !std::strcmp("Oct  7 2024", forwarded()->breakpadDate) && !std::strcmp("19:00:27", forwarded()->breakpadTime));
    assert(SB_INVALID_ARGUMENT == SteamBridge_HostUseBreakpadCrashHandler(mock, "10257", "Oct  7 2024", "19:00:27", 1));
    assert(1 == forwarded()->breakpadCalls);
    assert(SB_OK == SteamBridge_HostSetBreakpadAppID(70));
    assert(70 == forwarded()->breakpadAppID);

    // A host session over the pinned runtime still loads and unloads its own reference.
    assert(SB_OK == SteamBridge_HostInit(mock, 1));
    SteamBridge_HostShutdown();
    assert(SB_OK == SteamBridge_HostSetBreakpadAppID(10));
    assert(10 == forwarded()->breakpadAppID);
}
void Client(const char* mock)
{
    failInit(1);
    assert(SB_FAILED == SteamBridge_HostInit(mock, 1));
    assert(!SteamBridge_HostIsActive());
    failInit(0);
    ClientEvents events;
    SteamBridge_HostSetClientCallback(OnClient, &events);
    assert(SB_OK == SteamBridge_HostInit(mock, 1));
    assert(SB_INVALID_ARGUMENT == SteamBridge_HostInit(mock, 1));
    assert(SteamBridge_HostIsActive() && SteamBridge_HostIsClientActive());
    assert(12 == mock::stat(MOCK_HOST_CALLBACKS));

    char     ticket[8]{};
    uint32_t size{};
    assert(SB_OK == SteamBridge_UserInitiateGameConnection(ticket, sizeof(ticket), 90000000000000042, 0x7f000001, 27015, 1, &size));
    assert(4 == size && !std::memcmp(ticket, "tick", 4));
    assert(90000000000000042 == forwarded()->serverSteamID && 0x7f000001 == forwarded()->ip && 27015 == forwarded()->port && forwarded()->secure);
    assert(SB_FAILED == SteamBridge_UserInitiateGameConnection(ticket, 2, 1, 2, 3, 0, &size));
    assert(0 == size);
    assert(SB_OK == SteamBridge_UserTerminateGameConnection(0x0a000001, 27015));
    assert(0x0a000001 == forwarded()->terminated);
    uint64_t id{};
    assert(SB_OK == SteamBridge_UserGetSteamID(&id));
    assert(76561198000000001 == id);
    // The fixture exposes no SteamFriends, nor SteamApps until Apps enables it; those calls
    // report unavailability.
    char name[4] = "x";
    assert(SB_UNAVAILABLE == SteamBridge_UserGetPersonaName(name, sizeof(name)));
    assert(0 == name[0]);
    SteamBridgeImageId image        = 1;
    int32_t            relationship = 1;
    assert(SB_UNAVAILABLE == SteamBridge_FriendsGetAvatar(76561198000000005, SB_AVATAR_SMALL, &image) && SB_IMAGE_NONE == image);
    assert(SB_UNAVAILABLE == SteamBridge_FriendsGetRelationship(76561198000000005, &relationship) && SB_FRIEND_RELATIONSHIP_NONE == relationship);
    uint32_t subscribed = 1;
    assert(SB_UNAVAILABLE == SteamBridge_UserIsSubscribedApp(70, &subscribed));
    assert(0 == subscribed);
    char language[8] = "x";
    assert(SB_UNAVAILABLE == SteamBridge_UserGetCurrentGameLanguage(language, sizeof(language)));
    assert(0 == language[0]);
    uint32_t lowViolence = 1;
    assert(SB_UNAVAILABLE == SteamBridge_UserIsLowViolence(&lowViolence));
    assert(0 == lowViolence);
    char     launch[8]   = "x";
    uint32_t launchBytes = 9;
    assert(SB_UNAVAILABLE == SteamBridge_UserGetLaunchCommandLine(launch, sizeof(launch), &launchBytes));
    assert(0 == launch[0] && 0 == launchBytes);

    assert(SB_OK == SteamBridge_VoiceStartRecording());
    uint32_t available{};
    assert(SB_OK == SteamBridge_VoiceGetAvailable(&available));
    assert(3 == available);
    char     voice[8]{}, pcm[8]{};
    uint32_t voiceBytes{}, pcmBytes{};
    assert(SB_OK == SteamBridge_VoiceGet(voice, sizeof(voice), &voiceBytes, nullptr, 0, &pcmBytes, 0));
    assert(3 == voiceBytes && 0 == pcmBytes && !forwarded()->pcmRequested);
    assert(SB_OK == SteamBridge_VoiceGet(voice, sizeof(voice), &voiceBytes, pcm, sizeof(pcm), &pcmBytes, 11025));
    assert(3 == voiceBytes && 2 == pcmBytes && forwarded()->pcmRequested && 11025 == forwarded()->pcmRate);
    short decoded[8]{};
    assert(SB_OK == SteamBridge_VoiceDecompress(voice, 3, decoded, sizeof(decoded), &pcmBytes, 11025));
    assert(6 == pcmBytes);
    voiceResult(k_EVoiceResultNoData);
    assert(SB_FAILED == SteamBridge_VoiceGet(voice, sizeof(voice), &voiceBytes, pcm, sizeof(pcm), &pcmBytes, 11025));
    assert(0 == voiceBytes && 0 == pcmBytes);
    assert(SB_FAILED == SteamBridge_VoiceGetAvailable(&available));
    voiceResult(k_EVoiceResultOK);
    assert(24000 == SteamBridge_VoiceGetOptimalSampleRate());
    assert(SB_OK == SteamBridge_VoiceStopRecording());

    // A client FakeIP port sends to FakeIPs and receives their datagrams.
    SteamBridgeFakeUDPPortHandle port{};
    assert(SB_UNAVAILABLE == SteamBridge_FakeUDPPortCreate(1, 0, &port) && !port);
    assert(SB_INVALID_ARGUMENT == SteamBridge_FakeUDPPortCreate(0, -2, &port));
    assert(SB_OK == SteamBridge_FakeUDPPortCreate(0, -1, &port) && port);
    assert(-1 == forwarded()->portIndex && 1 == forwarded()->portsCreated);
    assert(SteamBridge_IsFakeIPv4(0xa9fe0102) && !SteamBridge_IsFakeIPv4(0x0a000001));
    int32_t result{};
    assert(SB_OK == SteamBridge_FakeUDPPortSend(port, 0xa9fe0102, 27015, "data", 4, k_nSteamNetworkingSend_NoNagle, &result));
    assert(k_EResultOK == result && 0xa9fe0102 == forwarded()->sendIP && 27015 == forwarded()->sendPort);
    assert(4 == forwarded()->sendBytes && k_nSteamNetworkingSend_NoNagle == forwarded()->sendFlags);
    assert(SB_FAILED == SteamBridge_FakeUDPPortSend(port, 0, 27015, "data", 4, 0, &result) && k_EResultInvalidParam == result);
    char                      datagram[8]{};
    SteamBridgeFakeUDPMessage message{};
    assert(SB_OK == SteamBridge_FakeUDPPortReceive(port, datagram, sizeof(datagram), &message) && SB_FAKE_UDP_NONE == message.kind);
    queueFake(MOCK_FAKE_FROM_IP, 0xa9fe0102, 27015, 8);
    queueFake(MOCK_FAKE_FROM_IP, 0xa9fe0102, 27015, 9);
    queueFake(MOCK_FAKE_FROM_STEAM, 0, 0, 2);
    assert(SB_OK == SteamBridge_FakeUDPPortReceive(port, datagram, sizeof(datagram), &message));
    assert(SB_FAKE_UDP_MESSAGE == message.kind && 8 == message.bytes && 0xa9fe0102 == message.ip && 27015 == message.port && 'f' == datagram[7]);
    // A datagram that does not fit, or that does not come from an IP address, is dropped and described.
    assert(SB_OK == SteamBridge_FakeUDPPortReceive(port, datagram, sizeof(datagram), &message));
    assert(SB_FAKE_UDP_TOO_LARGE == message.kind && 9 == message.bytes && 0 == message.ip && !std::strcmp("169.254.1.2:27015", message.peer));
    assert(SB_OK == SteamBridge_FakeUDPPortReceive(port, datagram, sizeof(datagram), &message));
    assert(SB_FAKE_UDP_NOT_IP == message.kind && !std::strcmp("steamid:76561198000000004", message.peer));
    assert(3 == forwarded()->messagesReleased);
    assert(SB_OK == SteamBridge_FakeUDPPortScheduleCleanup(port, 0xa9fe0102, 27016));
    assert(0xa9fe0102 == forwarded()->cleanupIP && 27016 == forwarded()->cleanupPort);
    assert(SB_INVALID_ARGUMENT == SteamBridge_NetworkingSetDebugOutput(k_ESteamNetworkingSocketsDebugOutputType_Everything + 1, OnDebug));
    assert(SB_OK == SteamBridge_NetworkingSetDebugOutput(k_ESteamNetworkingSocketsDebugOutputType_Msg, OnDebug));
    assert(k_ESteamNetworkingSocketsDebugOutputType_Msg == forwarded()->debugLevel);
    assert(emitDebug(k_ESteamNetworkingSocketsDebugOutputType_Warning, "relay"));
    assert(k_ESteamNetworkingSocketsDebugOutputType_Warning == debugOutput.level && !std::strcmp("relay", debugOutput.text));
    assert(SB_OK == SteamBridge_NetworkingSetDebugOutput(k_ESteamNetworkingSocketsDebugOutputType_None, nullptr));
    assert(k_ESteamNetworkingSocketsDebugOutputType_None == forwarded()->debugLevel && !emitDebug(1, "off"));
    SteamBridge_FakeUDPPortDestroy(port);
    assert(1 == forwarded()->portsDestroyed);
    // A port left open is destroyed with the client session.
    assert(SB_OK == SteamBridge_FakeUDPPortCreate(0, -1, &port));

    LegacyP2P(events);
    events.count = 0;

    ClientGameServerDeny_t deny{};
    deny.m_unGameServerIP   = 0x7f000001;
    deny.m_usGameServerPort = 27015;
    deny.m_bSecure          = 1;
    deny.m_uReason          = 4;
    Queue(deny, false);
    GameServerChangeRequested_t change{};
    std::strcpy(change.m_rgchServer, "10.0.0.1:27015");
    std::strcpy(change.m_rgchPassword, "secret");
    Queue(change, false);
    // Game server payloads are not dispatched by the client dispatcher.
    Queue(GSPolicyResponse_t{1}, true);
    SteamBridge_HostRunCallbacks();
    assert(2 == events.count && SB_CLIENT_GAMESERVER_CHANGE == events.last.kind);
    assert(!std::strcmp("10.0.0.1:27015", events.last.server) && !std::strcmp("secret", events.last.password));
    assert(1 == mock::stat(MOCK_HOST_QUEUED));

    // NewUrlLaunchParameters_t has no fields; Steam may deliver a NULL payload.
    queue(NewUrlLaunchParameters_t::k_iCallback, false, nullptr, 0);
    SteamBridge_HostRunCallbacks();
    assert(3 == events.count && SB_CLIENT_NEW_URL_LAUNCH_PARAMETERS == events.last.kind);

    GameRichPresenceJoinRequested_t join{};
    join.m_steamIDFriend = CSteamID(uint64(76561198000000005));
    std::strcpy(join.m_rgchConnect, "+connect 10.0.0.1:27015");
    Queue(join, false);
    SteamBridge_HostRunCallbacks();
    assert(4 == events.count && SB_CLIENT_RICH_PRESENCE_JOIN == events.last.kind);
    assert(76561198000000005 == events.last.friendSteamID && !std::strcmp("+connect 10.0.0.1:27015", events.last.connect));

    GameOverlayActivated_t overlay{};
    overlay.m_bActive = 1;
    Queue(overlay, false);
    events.shutdown = true;
    SteamBridge_HostRunCallbacks();
    assert(5 == events.count && SB_CLIENT_OVERLAY == events.last.kind && events.last.active);
    assert(!SteamBridge_HostIsActive());
    assert(0 == mock::stat(MOCK_HOST_CALLBACKS) && 1 == mock::stat(MOCK_HOST_SHUTDOWNS));
    assert(2 == forwarded()->portsDestroyed && !SteamBridge_IsFakeIPv4(0xa9fe0102));
    assert(SB_UNAVAILABLE == SteamBridge_UserGetSteamID(&id));
    SteamBridge_HostSetClientCallback(nullptr, nullptr);
}
void Apps(const char* mock)
{
    setApps(1, "schinese", 1, 0);
    assert(SB_OK == SteamBridge_HostInit(mock, 1));
    uint32_t subscribed{};
    assert(SB_OK == SteamBridge_UserIsSubscribedApp(70, &subscribed));
    assert(1 == subscribed);
    assert(SB_OK == SteamBridge_UserIsSubscribedApp(10, &subscribed));
    assert(0 == subscribed);
    char language[16]{};
    assert(SB_OK == SteamBridge_UserGetCurrentGameLanguage(language, sizeof(language)));
    assert(!std::strcmp("schinese", language));
    char truncated[4]{};
    assert(SB_OK == SteamBridge_UserGetCurrentGameLanguage(truncated, sizeof(truncated)));
    assert(!std::strcmp("sch", truncated));
    assert(SB_INVALID_ARGUMENT == SteamBridge_UserGetCurrentGameLanguage(nullptr, sizeof(language)));
    assert(SB_INVALID_ARGUMENT == SteamBridge_UserGetCurrentGameLanguage(language, 0));
    uint32_t lowViolence{};
    assert(SB_OK == SteamBridge_UserIsLowViolence(&lowViolence));
    assert(1 == lowViolence);
    assert(SB_INVALID_ARGUMENT == SteamBridge_UserIsLowViolence(nullptr));
    setLaunchCommandLine("");
    char     launch[64]  = "x";
    uint32_t launchBytes = 9;
    assert(SB_OK == SteamBridge_UserGetLaunchCommandLine(nullptr, 0, &launchBytes) && 0 == launchBytes);
    assert(SB_OK == SteamBridge_UserGetLaunchCommandLine(launch, sizeof(launch), &launchBytes) && 0 == launchBytes && 0 == launch[0]);
    setLaunchCommandLine("+connect 10.0.0.1:27015");
    assert(SB_OK == SteamBridge_UserGetLaunchCommandLine(nullptr, 0, &launchBytes) && 24 == launchBytes);
    assert(SB_OK == SteamBridge_UserGetLaunchCommandLine(launch, launchBytes, &launchBytes) && 24 == launchBytes);
    assert(!std::strcmp("+connect 10.0.0.1:27015", launch));
    char smallLaunch[9]{};
    assert(SB_OK == SteamBridge_UserGetLaunchCommandLine(smallLaunch, sizeof(smallLaunch), &launchBytes) && 9 == launchBytes);
    assert(!std::strcmp("+connect", smallLaunch));
    assert(SB_INVALID_ARGUMENT == SteamBridge_UserGetLaunchCommandLine(launch, sizeof(launch), nullptr));
    assert(SB_INVALID_ARGUMENT == SteamBridge_UserGetLaunchCommandLine(nullptr, 4, &launchBytes) && 0 == launchBytes);
    assert(SB_INVALID_ARGUMENT == SteamBridge_UserGetLaunchCommandLine(launch, uint32_t(INT32_MAX) + 1, &launchBytes) && 0 == launchBytes);
    setLaunchCommandLine("");
    SteamBridge_HostShutdown();

    // SteamApps without a language fails the query and still answers the others.
    setApps(1, nullptr, 0, 0);
    assert(SB_OK == SteamBridge_HostInit(mock, 1));
    std::strcpy(language, "x");
    assert(SB_FAILED == SteamBridge_UserGetCurrentGameLanguage(language, sizeof(language)));
    assert(0 == language[0]);
    lowViolence = 1;
    assert(SB_OK == SteamBridge_UserIsLowViolence(&lowViolence));
    assert(0 == lowViolence);
    SteamBridge_HostShutdown();
    setApps(0, nullptr, 0, 0);
    assert(!SteamBridge_HostIsActive());
}
void ServersUnavailable(const char* mock)
{
    setServerInterfaces(MOCK_SERVERS_NONE);
    assert(SB_OK == SteamBridge_HostInit(mock, 1));
    assert(SteamBridge_HostIsClientActive());
    assert(1 == forwarded()->serverLookups003 && 1 == forwarded()->serverLookups002);
    ServersEvents               events;
    SteamBridgeServerListHandle request{};
    uint32_t                    query = 1;
    assert(SB_UNAVAILABLE == SteamBridge_ServersRequestList(SB_SERVER_LIST_FAVORITES, 70, nullptr, 0, OnServers, &events, &request) && !request);
    assert(SB_UNAVAILABLE == SteamBridge_ServersPing(0x0a000001, 27016, OnServers, &events, &query) && !query);
    assert(SB_OK == SteamBridge_MatchmakingAddFavorite(70, 0x0a000001, 27015, 27016, k_unFavoriteFlagFavorite, 1234));
    SteamBridge_HostShutdown();
}

void Servers(const char* mock, int interfaces)
{
    setServerInterfaces(interfaces);
    // Without a client there is no server browsing.
    ServersEvents               events;
    SteamBridgeServerListHandle request{};
    uint32_t                    query = 1, count = 1;
    assert(SB_UNAVAILABLE == SteamBridge_ServersRequestList(SB_SERVER_LIST_INTERNET, 70, nullptr, 0, OnServers, &events, &request) && !request);
    assert(SB_UNAVAILABLE == SteamBridge_ServersPing(0x0a000001, 27016, OnServers, &events, &query) && 0 == query);
    assert(SB_UNAVAILABLE == SteamBridge_MatchmakingGetFavoriteCount(&count) && 0 == count);

    setFriends(1);
    setApps(1, "english", 0, 1);
    setServerDetails("Crossfire server", "crossfire", 5);
    MatchmakingEvents matchmakingEvents;
    ClientEvents      clientEvents;
    SteamBridge_HostSetMatchmakingCallback(OnMatchmaking, &matchmakingEvents);
    SteamBridge_HostSetClientCallback(OnClient, &clientEvents);
    assert(SB_OK == SteamBridge_HostInit(mock, 1));

    assert(1 == forwarded()->serverLookups003);
    assert((interfaces == MOCK_SERVERS_ONLY_002 ? 1 : 0) == forwarded()->serverLookups002);
    SteamBridgeServerFilter filters[] = {{"gamedir", "valve"}, {"secure", "1"}};
    SteamBridgeServerFilter missing[] = {{"gamedir", nullptr}};
    assert(SB_INVALID_ARGUMENT == SteamBridge_ServersRequestList(-1, 70, nullptr, 0, OnServers, &events, &request));
    assert(SB_INVALID_ARGUMENT == SteamBridge_ServersRequestList(SB_SERVER_LIST_SPECTATOR + 1, 70, nullptr, 0, OnServers, &events, &request));
    assert(SB_INVALID_ARGUMENT == SteamBridge_ServersRequestList(SB_SERVER_LIST_INTERNET, 70, nullptr, 0, nullptr, &events, &request));
    assert(SB_INVALID_ARGUMENT == SteamBridge_ServersRequestList(SB_SERVER_LIST_INTERNET, 70, nullptr, 1, OnServers, &events, &request));
    assert(SB_INVALID_ARGUMENT == SteamBridge_ServersRequestList(SB_SERVER_LIST_INTERNET, 70, missing, 1, OnServers, &events, &request));
    assert(SB_INVALID_ARGUMENT == SteamBridge_ServersRequestList(SB_SERVER_LIST_INTERNET, 70, nullptr, 0, OnServers, &events, nullptr));
    // The fixture lists no servers for app 0.
    assert(SB_FAILED == SteamBridge_ServersRequestList(SB_SERVER_LIST_INTERNET, 0, nullptr, 0, OnServers, &events, &request) && !request);
    SteamBridgeServerListHandle lan{};
    assert(SB_OK == SteamBridge_ServersRequestList(SB_SERVER_LIST_LAN, 70, filters, 2, OnServers, &events, &lan) && lan);
    assert(SB_SERVER_LIST_LAN == forwarded()->listKind && 0 == forwarded()->listFilters);
    SteamBridge_ServersReleaseRequest(lan);
    assert(1 == forwarded()->listsReleased);
    // A released handle is rejected, and releasing it again does nothing.
    assert(SB_INVALID_ARGUMENT == SteamBridge_ServersRefreshQuery(lan));
    SteamBridge_ServersReleaseRequest(lan);
    assert(1 == forwarded()->listsReleased);

    // The fixture answers the last request.
    assert(SB_OK == SteamBridge_ServersRequestList(SB_SERVER_LIST_INTERNET, 70, filters, 2, OnServers, &events, &request) && request);
    assert(SB_SERVER_LIST_INTERNET == forwarded()->listKind && 70 == forwarded()->listAppID && 2 == forwarded()->listFilters);
    assert(!std::strcmp("gamedir", forwarded()->listFilterKey) && !std::strcmp("1", forwarded()->listFilterValue));
    SteamBridgeServerItem item{};
    assert(SB_OK == SteamBridge_ServersGetDetails(request, 0, &item));
    assert(0x0a000001 == item.ip && 27016 == item.queryPort && 27015 == item.connectionPort && 70 == item.appID);
    assert(5 == item.players && 32 == item.maxPlayers && item.secure && !item.password && 90000000000000042 == item.steamID);
    assert(!std::strcmp("Crossfire server", item.name) && !std::strcmp("crossfire", item.map) && !std::strcmp("valve", item.gameDir));
    assert(SB_FAILED == SteamBridge_ServersGetDetails(request, 1, &item) && 0 == item.ip && 0 == item.name[0]);
    uint32_t refreshing{};
    assert(SB_OK == SteamBridge_ServersIsRefreshing(request, &refreshing) && refreshing);
    assert(SB_OK == SteamBridge_ServersRefreshServer(request, 4) && 4 == forwarded()->refreshedServer);
    assert(SB_OK == SteamBridge_ServersRefreshQuery(request) && 1 == forwarded()->listRefreshes);
    assert(SB_OK == SteamBridge_ServersCancelQuery(request) && 1 == forwarded()->listCancels);

    // Steam answers during the client dispatch.
    listAnswer(MOCK_LIST_RESPONDED, 0);
    listAnswer(MOCK_LIST_FAILED, 1);
    listAnswer(MOCK_LIST_COMPLETE, eServerResponded);
    assert(0 == events.count);
    SteamBridge_HostRunCallbacks();
    assert(3 == events.count && SB_SERVERS_LIST_COMPLETE == events.last.kind && request == events.last.request);
    assert(eServerResponded == events.last.response && 0 == events.last.query);
    // A request released from its callback answers no more, and Steam releases it after the dispatcher returns.
    listAnswer(MOCK_LIST_RESPONDED, 0);
    listAnswer(MOCK_LIST_RESPONDED, 0);
    events.release = true;
    SteamBridge_HostRunCallbacks();
    assert(4 == events.count && SB_SERVERS_LIST_RESPONDED == events.last.kind && 0 == events.last.index);
    assert(1 == events.releasedInside && 2 == forwarded()->listsReleased);
    events.release = false;

    // The fixture cannot query port 0.
    assert(SB_FAILED == SteamBridge_ServersPing(0x0a000001, 0, OnServers, &events, &query) && 0 == query);
    assert(SB_INVALID_ARGUMENT == SteamBridge_ServersPing(0x0a000001, 27016, nullptr, &events, &query));
    assert(SB_OK == SteamBridge_ServersPing(0x0a000001, 27016, OnServers, &events, &query) && query);
    assert(0x0a000001 == forwarded()->queryIP && 27016 == forwarded()->queryPort);
    pingAnswer(1);
    SteamBridge_HostRunCallbacks();
    assert(5 == events.count && SB_SERVERS_PING_RESPONDED == events.last.kind && query == events.last.query && !events.last.request);
    assert(!std::strcmp("crossfire", events.last.server.map) && 27015 == events.last.server.connectionPort);
    // Steam forgets an answered query, so it is not cancelled.
    SteamBridge_ServersCancelServerQuery(query);
    assert(0 == forwarded()->queriesCancelled);
    uint32_t players{};
    assert(SB_OK == SteamBridge_ServersPlayerDetails(0x0a000001, 27016, OnServers, &events, &players) && players && players != query);
    playersAnswer(MOCK_PLAYERS_PLAYER);
    playersAnswer(MOCK_PLAYERS_COMPLETE);
    SteamBridge_HostRunCallbacks();
    assert(7 == events.count && SB_SERVERS_PLAYERS_COMPLETE == events.last.kind && players == events.last.query);
    assert(!std::strcmp("player", events.player.player) && 3 == events.player.score && 1.5f == events.player.seconds);
    // A cancelled query answers no more.
    assert(SB_OK == SteamBridge_ServersPing(0x0a000001, 27016, OnServers, &events, &query));
    pingAnswer(0);
    SteamBridge_ServersCancelServerQuery(query);
    assert(1 == forwarded()->queriesCancelled);
    SteamBridge_HostRunCallbacks();
    assert(7 == events.count);
    // Cancelled from its own callback, Steam cancels the query after the dispatcher returns.
    assert(SB_OK == SteamBridge_ServersPlayerDetails(0x0a000001, 27016, OnServers, &events, &players));
    playersAnswer(MOCK_PLAYERS_PLAYER);
    playersAnswer(MOCK_PLAYERS_PLAYER);
    events.cancel = players;
    SteamBridge_HostRunCallbacks();
    assert(8 == events.count && 1 == events.cancelledInside && 2 == forwarded()->queriesCancelled);
    events.cancel = 0;

    assert(SB_OK == SteamBridge_MatchmakingGetFavoriteCount(&count) && 2 == count);
    assert(SB_OK == SteamBridge_MatchmakingAddFavorite(70, 0x0a000001, 27015, 27016, k_unFavoriteFlagFavorite, 1234));
    assert(70 == forwarded()->favoriteAppID && 0x0a000001 == forwarded()->favoriteIP && 27015 == forwarded()->favoriteConnectionPort);
    assert(27016 == forwarded()->favoriteQueryPort && k_unFavoriteFlagFavorite == forwarded()->favoriteFlags && 1234 == forwarded()->favoriteLastPlayed);
    assert(SB_OK == SteamBridge_MatchmakingRemoveFavorite(70, 0x0a000001, 27015, 27016, k_unFavoriteFlagHistory));
    assert(k_unFavoriteFlagHistory == forwarded()->favoriteFlags);
    // The fixture has no entry for address 0.
    assert(SB_FAILED == SteamBridge_MatchmakingRemoveFavorite(70, 0, 27015, 27016, k_unFavoriteFlagHistory));

    // Favorites and persona changes reach the matchmaking callback, not the client callback.
    FavoritesListChanged_t changed{};
    changed.m_nIP         = 0x0a000001;
    changed.m_nQueryPort  = 27016;
    changed.m_nConnPort   = 27015;
    changed.m_nAppID      = 70;
    changed.m_nFlags      = k_unFavoriteFlagFavorite;
    changed.m_bAdd        = true;
    changed.m_unAccountId = 5;
    Queue(changed, false);
    PersonaStateChange_t persona{};
    persona.m_ulSteamID    = 76561198000000005;
    persona.m_nChangeFlags = k_EPersonaChangeName;
    Queue(persona, false);
    SteamBridge_HostRunCallbacks();
    assert(2 == matchmakingEvents.count && 0 == clientEvents.count);
    const SteamBridgeMatchmakingEvent& favorite = matchmakingEvents.first;
    assert(SB_MATCHMAKING_FAVORITES_CHANGED == favorite.kind && 0x0a000001 == favorite.ip && 27016 == favorite.queryPort && 27015 == favorite.connectionPort);
    assert(70 == favorite.appID && k_unFavoriteFlagFavorite == favorite.flags && favorite.add && 5 == favorite.accountID);
    assert(SB_MATCHMAKING_PERSONA_CHANGE == matchmakingEvents.last.kind && 76561198000000005 == matchmakingEvents.last.steamID);
    assert(k_EPersonaChangeName == matchmakingEvents.last.changeFlags);

    char name[4] = "x";
    assert(SB_OK == SteamBridge_FriendsGetPersonaName(76561198000000005, name, sizeof(name)) && !std::strcmp("fri", name));
    assert(SB_FAILED == SteamBridge_FriendsGetPersonaName(1, name, sizeof(name)) && 0 == name[0]);
    assert(SB_INVALID_ARGUMENT == SteamBridge_FriendsGetPersonaName(1, name, 0));
    SteamBridgeFriendGame game{};
    assert(SB_OK == SteamBridge_FriendsGetGamePlayed(76561198000000005, &game));
    assert(70 == game.gameID && 0x0a000002 == game.ip && 27015 == game.gamePort && 27016 == game.queryPort && 76561198000000006 == game.lobbySteamID);
    assert(SB_FAILED == SteamBridge_FriendsGetGamePlayed(1, &game) && 0 == game.gameID && 0 == game.ip);
    int32_t relationship = -1;
    assert(SB_OK == SteamBridge_FriendsGetRelationship(76561198000000005, &relationship) && SB_FRIEND_RELATIONSHIP_IGNORED_FRIEND == relationship);
    assert(SB_OK == SteamBridge_FriendsGetRelationship(1, &relationship) && SB_FRIEND_RELATIONSHIP_NONE == relationship);
    assert(SB_INVALID_ARGUMENT == SteamBridge_FriendsGetRelationship(1, nullptr));
    SteamBridgeImageId image = 1;
    assert(SB_OK == SteamBridge_FriendsGetAvatar(76561198000000005, SB_AVATAR_SMALL, &image) && 7 == image);
    assert(SB_OK == SteamBridge_FriendsGetAvatar(76561198000000005, SB_AVATAR_MEDIUM, &image) && SB_IMAGE_LOADING == image);
    assert(SB_OK == SteamBridge_FriendsGetAvatar(76561198000000005, SB_AVATAR_LARGE, &image) && SB_IMAGE_NONE == image);
    image = 1;
    assert(SB_INVALID_ARGUMENT == SteamBridge_FriendsGetAvatar(76561198000000005, 0, &image) && SB_IMAGE_NONE == image);
    uint32_t pending = 0;
    assert(SB_OK == SteamBridge_FriendsRequestUserInformation(76561198000000005, 0, &pending) && pending);
    assert(SB_OK == SteamBridge_FriendsRequestUserInformation(76561198000000005, 1, &pending) && !pending);
    pending = 1;
    assert(SB_OK == SteamBridge_FriendsRequestUserInformation(1, 0, &pending) && !pending);
    assert(SB_INVALID_ARGUMENT == SteamBridge_FriendsRequestUserInformation(76561198000000005, 0, nullptr));
    uint32_t width = 9, height = 9;
    assert(SB_OK == SteamBridge_UtilsGetImageSize(7, &width, &height) && 2 == width && 1 == height);
    assert(SB_FAILED == SteamBridge_UtilsGetImageSize(8, &width, &height) && 0 == width && 0 == height);
    assert(SB_INVALID_ARGUMENT == SteamBridge_UtilsGetImageSize(7, nullptr, &height));
    uint8_t rgba[8]{};
    assert(SB_OK == SteamBridge_UtilsGetImageRGBA(7, rgba, sizeof(rgba)) && 0x11 == rgba[0] && 0x88 == rgba[7]);
    assert(SB_FAILED == SteamBridge_UtilsGetImageRGBA(7, rgba, sizeof(rgba) - 1));
    assert(SB_INVALID_ARGUMENT == SteamBridge_UtilsGetImageRGBA(7, rgba, 0));
    uint32_t banned{};
    assert(SB_OK == SteamBridge_AppsIsVACBanned(&banned) && banned);
    assert(SB_INVALID_ARGUMENT == SteamBridge_AppsIsVACBanned(nullptr));

    // A nameless server uses its address. The last field of the shorter 002 record is the SteamID.
    setServerDetails("", "boot_camp", 1);
    assert(SB_OK == SteamBridge_ServersPing(0x0a000001, 27016, OnServers, &events, &query));
    pingAnswer(1);
    SteamBridge_HostRunCallbacks();
    assert(SB_SERVERS_PING_RESPONDED == events.last.kind && query == events.last.query);
    assert(!std::strcmp("10.0.0.1:27015", events.last.server.name) && MockGameServerSteamID == events.last.server.steamID);
    assert(SB_OK == SteamBridge_ServersPing(0x0a000001, 27016, OnServers, &events, &query));
    pingAnswer(0);
    SteamBridge_HostRunCallbacks();
    assert(SB_SERVERS_PING_FAILED == events.last.kind && query == events.last.query);

    for (int kind : {SB_SERVER_LIST_FAVORITES, SB_SERVER_LIST_FRIENDS, SB_SERVER_LIST_SPECTATOR})
    {
        assert(SB_OK == SteamBridge_ServersRequestList(kind, 70, filters, 2, OnServers, &events, &request));
        assert(kind == forwarded()->listKind && 2 == forwarded()->listFilters);
        SteamBridge_ServersReleaseRequest(request);
    }

    // Host shutdown releases the remaining requests and cancels the running queries.
    int released = forwarded()->listsReleased, cancelled = forwarded()->queriesCancelled;
    assert(SB_OK == SteamBridge_ServersRequestList(SB_SERVER_LIST_HISTORY, 70, nullptr, 0, OnServers, &events, &request));
    assert(SB_SERVER_LIST_HISTORY == forwarded()->listKind);
    assert(SB_OK == SteamBridge_ServersPing(0x0a000001, 27016, OnServers, &events, &query));
    SteamBridge_HostShutdown();
    assert(released + 1 == forwarded()->listsReleased && cancelled + 1 == forwarded()->queriesCancelled);
    assert(SB_INVALID_ARGUMENT == SteamBridge_ServersRefreshQuery(request));
    assert(SB_UNAVAILABLE == SteamBridge_AppsIsVACBanned(&banned) && 0 == banned);
    assert(SB_UNAVAILABLE == SteamBridge_FriendsGetAvatar(76561198000000005, SB_AVATAR_SMALL, &image) && SB_IMAGE_NONE == image);
    pending = 1;
    assert(SB_UNAVAILABLE == SteamBridge_FriendsRequestUserInformation(76561198000000005, 0, &pending) && !pending);
    assert(SB_UNAVAILABLE == SteamBridge_UtilsGetImageSize(7, &width, &height) && 0 == width && 0 == height);
    assert(SB_UNAVAILABLE == SteamBridge_UtilsGetImageRGBA(7, rgba, sizeof(rgba)));
    SteamBridge_HostSetMatchmakingCallback(nullptr, nullptr);
    SteamBridge_HostSetClientCallback(nullptr, nullptr);
    setFriends(0);
    setApps(0, nullptr, 0, 0);
}
void DedicatedServer(const char* mock)
{
    int shutdowns = mock::stat(MOCK_HOST_SHUTDOWNS);
    assert(SB_OK == SteamBridge_HostInit(mock, 0));
    assert(SteamBridge_HostIsActive() && !SteamBridge_HostIsClientActive());
    uint64_t id{};
    assert(SB_UNAVAILABLE == SteamBridge_UserGetSteamID(&id));
    assert(SB_UNAVAILABLE == SteamBridge_ServerSetProduct("valve"));
    assert(SB_INVALID_ARGUMENT == SteamBridge_ServerInit(0, 27015, 27015, 0, "1.0"));
    assert(SB_OK == SteamBridge_ServerInit(0, 27015, 27015, SB_SERVER_MODE_SECURE, "1.0"));
    assert(SB_SERVER_MODE_SECURE == forwarded()->mode);
    assert(SB_INVALID_ARGUMENT == SteamBridge_ServerInit(0, 27015, 27015, SB_SERVER_MODE_SECURE, "1.0"));
    assert(SteamBridge_ServerIsActive() && 10 == mock::stat(MOCK_HOST_CALLBACKS));

    // Without a client, the networking utilities come from the game server.
    assert(SteamBridge_IsFakeIPv4(0xa9fe0102));
    assert(SB_INVALID_ARGUMENT == SteamBridge_ServerBeginAsyncRequestFakeIP(0));
    assert(SB_OK == SteamBridge_ServerBeginAsyncRequestFakeIP(1) && 1 == forwarded()->fakeIPPorts);
    assert(SB_FAILED == SteamBridge_ServerBeginAsyncRequestFakeIP(2));
    int32_t  fakeResult = 1;
    uint32_t fakeIP     = 1;
    uint16_t fakePorts[2]{1, 1};
    setFakeIP(k_EResultBusy, 0xa9fe0102, 27015);
    assert(SB_OK == SteamBridge_ServerGetFakeIP(0, &fakeResult, &fakeIP, fakePorts, 2));
    assert(k_EResultBusy == fakeResult && 0 == fakeIP && 0 == fakePorts[0]);
    setFakeIP(k_EResultOK, 0xa9fe0102, 27015);
    assert(SB_OK == SteamBridge_ServerGetFakeIP(0, &fakeResult, &fakeIP, fakePorts, 2));
    assert(k_EResultOK == fakeResult && 0xa9fe0102 == fakeIP && 27015 == fakePorts[0] && 0 == fakePorts[1]);
    SteamBridgeFakeUDPPortHandle serverPort{};
    int                          destroyed = forwarded()->portsDestroyed;
    assert(SB_UNAVAILABLE == SteamBridge_FakeUDPPortCreate(0, -1, &serverPort));
    assert(SB_OK == SteamBridge_FakeUDPPortCreate(1, 0, &serverPort) && 0 == forwarded()->portIndex);
    assert(SB_OK == SteamBridge_ServerSetProduct("valve"));
    assert(!std::strcmp("valve", forwarded()->product));
    assert(SB_OK == SteamBridge_ServerSetKeyValue("protocol", "48"));
    assert(!std::strcmp("protocol", forwarded()->key) && !std::strcmp("48", forwarded()->value));
    assert(SteamBridge_ServerIsSecure());
    assert(90000000000000042 == SteamBridge_ServerGetSteamID());
    char ticket[4] = "abc";
    assert(SB_OK == SteamBridge_ServerSendUserConnectAndAuthenticate(0x0100007f, ticket, 3, &id));
    assert(76561198000000002 == id && 0x0100007f == forwarded()->authIP && 3 == forwarded()->authBytes);
    assert(SB_FAILED == SteamBridge_ServerSendUserConnectAndAuthenticate(0x0100007f, ticket, 1, &id));
    char     packet[4]{};
    uint32_t ip{};
    uint16_t port{};
    assert(2 == SteamBridge_ServerGetNextOutgoingPacket(packet, sizeof(packet), &ip, &port));
    assert(!std::memcmp(packet, "mp", 2) && 0x7f000001 == ip && 27010 == port);
    assert(0 == SteamBridge_ServerGetNextOutgoingPacket(packet, 1, &ip, &port));

    ServerEvents events;
    SteamBridge_ServerSetCallback(OnServer, &events);
    SteamServerConnectFailure_t failure{};
    failure.m_eResult = k_EResultNoConnection;
    Queue(failure, true);
    Queue(GSPolicyResponse_t{1}, true);
    GSClientApprove_t approve{};
    approve.m_SteamID      = CSteamID(uint64(76561198000000002));
    approve.m_OwnerSteamID = CSteamID(uint64(76561198000000003));
    Queue(approve, true);
    GSClientDeny_t deny{};
    deny.m_SteamID     = CSteamID(uint64(76561198000000002));
    deny.m_eDenyReason = k_EDenyNotLoggedOn;
    std::strcpy(deny.m_rgchOptionalText, "denied");
    Queue(deny, true);
    SteamBridge_ServerRunCallbacks();
    // The policy payload that the client dispatcher left queued arrives here too.
    assert(5 == events.count && SB_SERVER_CLIENT_DENY == events.last.kind && 0 == mock::stat(MOCK_HOST_QUEUED));
    assert(76561198000000002 == events.last.steamID && k_EDenyNotLoggedOn == int(events.last.reason) && !std::strcmp("denied", events.last.text));
    SteamNetworkingFakeIPResult_t allocated{};
    allocated.m_eResult = k_EResultOK;
    Queue(allocated, true);
    SteamBridge_ServerRunCallbacks();
    assert(6 == events.count && SB_SERVER_FAKE_IP_RESULT == events.last.kind && k_EResultOK == events.last.result);

    GSClientKick_t kick{};
    kick.m_SteamID     = CSteamID(uint64(76561198000000002));
    kick.m_eDenyReason = k_EDenyCheater;
    Queue(kick, true);
    events.shutdown = true;
    SteamBridge_ServerRunCallbacks();
    assert(7 == events.count && SB_SERVER_CLIENT_KICK == events.last.kind && k_EDenyCheater == int(events.last.reason));
    assert(!SteamBridge_ServerIsActive() && 0 == mock::stat(MOCK_HOST_CALLBACKS) && 1 == mock::stat(MOCK_HOST_SERVER_SHUTDOWNS));
    // The server port is destroyed with the game server, and its utilities go with it.
    assert(destroyed + 1 == forwarded()->portsDestroyed && !SteamBridge_IsFakeIPv4(0xa9fe0102));
    assert(SB_UNAVAILABLE == SteamBridge_ServerBeginAsyncRequestFakeIP(1));
    assert(SteamBridge_HostIsActive());
    SteamBridge_ServerSetCallback(nullptr, nullptr);

    // Host shutdown also shuts down an active game server; no client was initialized.
    assert(SB_OK == SteamBridge_ServerInit(0, 27015, 27015, SB_SERVER_MODE_AUTHENTICATION, "1.0"));
    SteamBridge_HostShutdown();
    assert(!SteamBridge_HostIsActive() && !SteamBridge_ServerIsActive());
    assert(2 == mock::stat(MOCK_HOST_SERVER_SHUTDOWNS) && shutdowns == mock::stat(MOCK_HOST_SHUTDOWNS) && 0 == mock::stat(MOCK_HOST_CALLBACKS));
}

// The fixture's game server, a player and the owner of the game the player borrowed.
constexpr uint64_t GameServerSteamID = 90000000000000042;
constexpr uint64_t PlayerSteamID     = 76561198000000002;
constexpr uint64_t OwnerSteamID      = 76561198000000003;

// Issues a ticket for the fixture's game server and returns its handle.
SteamBridgeAuthTicketHandle IssueAuthTicket()
{
    char                        ticket[SB_AUTH_TICKET_BYTES]{};
    uint32_t                    bytes{};
    SteamBridgeAuthTicketHandle handle{};
    assert(SB_OK == SteamBridge_UserGetAuthSessionTicket(GameServerSteamID, ticket, sizeof(ticket), &bytes, &handle));
    assert(MOCK_AUTH_TICKET_BYTES == bytes && !std::memcmp(ticket, MockAuthTicket, bytes));
    assert(SB_AUTH_TICKET_INVALID != handle && GameServerSteamID == forwarded()->ticketServerSteamID);
    return handle;
}
// Checks that issuing a ticket fails and leaves both outputs cleared.
void CheckNoAuthTicket(SteamBridgeStatus expectedResult, uint64_t serverSteamID, uint32_t capacity)
{
    char                        ticket[SB_AUTH_TICKET_BYTES]{};
    uint32_t                    bytes  = 1;
    SteamBridgeAuthTicketHandle handle = 1;
    assert(expectedResult == SteamBridge_UserGetAuthSessionTicket(serverSteamID, ticket, capacity, &bytes, &handle));
    assert(0 == bytes && SB_AUTH_TICKET_INVALID == handle);
}
void QueueAuthTicketResponse(HAuthTicket native, EResult result)
{
    GetAuthSessionTicketResponse_t response{};
    response.m_hAuthTicket = native;
    response.m_eResult     = result;
    Queue(response, false);
}
void CheckAuthTicketResponse(const ClientEvents& events, int expectedCount, SteamBridgeAuthTicketHandle expectedTicket, EResult expectedResult)
{
    assert(expectedCount == events.count && SB_CLIENT_AUTH_TICKET_RESPONSE == events.last.kind);
    assert(expectedTicket == events.last.authTicket && expectedResult == events.last.result);
}

// The client issues tickets bound to a game server and reports Steam's answer for each. A
// cancelled ticket answers no more, and a later session cannot cancel it by a reused native handle.
void ClientSessionTickets(const char* mock)
{
    CheckNoAuthTicket(SB_UNAVAILABLE, GameServerSteamID, SB_AUTH_TICKET_BYTES);
    ClientEvents events;
    SteamBridge_HostSetClientCallback(OnClient, &events);
    assert(SB_OK == SteamBridge_HostInit(mock, 1));
    char                        ticket[SB_AUTH_TICKET_BYTES]{};
    uint32_t                    bytes  = 1;
    SteamBridgeAuthTicketHandle handle = 1;
    assert(SB_INVALID_ARGUMENT == SteamBridge_UserGetAuthSessionTicket(GameServerSteamID, nullptr, sizeof(ticket), &bytes, &handle));
    assert(0 == bytes && SB_AUTH_TICKET_INVALID == handle);
    // A missing output still clears the other one.
    handle = 1;
    assert(SB_INVALID_ARGUMENT == SteamBridge_UserGetAuthSessionTicket(GameServerSteamID, ticket, sizeof(ticket), nullptr, &handle));
    assert(SB_AUTH_TICKET_INVALID == handle);
    bytes = 1;
    assert(SB_INVALID_ARGUMENT == SteamBridge_UserGetAuthSessionTicket(GameServerSteamID, ticket, sizeof(ticket), &bytes, nullptr));
    assert(0 == bytes);
    CheckNoAuthTicket(SB_INVALID_ARGUMENT, GameServerSteamID, 0);
    // Every ticket is bound to a game server.
    CheckNoAuthTicket(SB_INVALID_ARGUMENT, 0, SB_AUTH_TICKET_BYTES);

    const SteamBridgeAuthTicketHandle first        = IssueAuthTicket();
    const HAuthTicket                 firstNative  = forwarded()->issuedTicket;
    const SteamBridgeAuthTicketHandle second       = IssueAuthTicket();
    const HAuthTicket                 secondNative = forwarded()->issuedTicket;
    assert(second != first && secondNative != firstNative);
    // Steam registers the first ticket and cannot register the second.
    QueueAuthTicketResponse(firstNative, k_EResultOK);
    SteamBridge_HostRunCallbacks();
    CheckAuthTicketResponse(events, 1, first, k_EResultOK);
    QueueAuthTicketResponse(secondNative, k_EResultNoConnection);
    SteamBridge_HostRunCallbacks();
    CheckAuthTicketResponse(events, 2, second, k_EResultNoConnection);

    // A cancelled ticket answers no more, and cancelling it again does not reach Steam.
    const int cancelled = forwarded()->ticketsCancelled;
    assert(SB_OK == SteamBridge_UserCancelAuthTicket(first));
    assert(cancelled + 1 == forwarded()->ticketsCancelled && firstNative == forwarded()->cancelledTicket);
    assert(SB_OK == SteamBridge_UserCancelAuthTicket(first));
    assert(cancelled + 1 == forwarded()->ticketsCancelled);
    QueueAuthTicketResponse(firstNative, k_EResultOK);
    SteamBridge_HostRunCallbacks();
    assert(2 == events.count);
    assert(SB_INVALID_ARGUMENT == SteamBridge_UserCancelAuthTicket(SB_AUTH_TICKET_INVALID));
    assert(SB_INVALID_ARGUMENT == SteamBridge_UserCancelAuthTicket(second + 1));

    // No ticket when Steam issues none or the buffer is too small for it. A handle Steam issued
    // with an empty ticket is cancelled at once.
    mock::setAuthTicket(MOCK_AUTH_TICKET_REFUSE);
    CheckNoAuthTicket(SB_FAILED, GameServerSteamID, SB_AUTH_TICKET_BYTES);
    mock::setAuthTicket(MOCK_AUTH_TICKET_ISSUE);
    CheckNoAuthTicket(SB_FAILED, GameServerSteamID, MOCK_AUTH_TICKET_BYTES - 1);
    mock::setAuthTicket(MOCK_AUTH_TICKET_EMPTY);
    CheckNoAuthTicket(SB_FAILED, GameServerSteamID, SB_AUTH_TICKET_BYTES);
    assert(cancelled + 2 == forwarded()->ticketsCancelled && forwarded()->issuedTicket == forwarded()->cancelledTicket);
    mock::setAuthTicket(MOCK_AUTH_TICKET_ISSUE);

    // The client's shutdown cancels the ticket it still holds.
    SteamBridge_HostShutdown();
    assert(cancelled + 3 == forwarded()->ticketsCancelled && secondNative == forwarded()->cancelledTicket);
    assert(SB_OK == SteamBridge_UserCancelAuthTicket(second));
    assert(cancelled + 3 == forwarded()->ticketsCancelled);
    // The next session reuses native handles but never bridge handles.
    assert(SB_OK == SteamBridge_HostInit(mock, 1));
    const SteamBridgeAuthTicketHandle third = IssueAuthTicket();
    assert(third > second && firstNative == forwarded()->issuedTicket);
    assert(SB_OK == SteamBridge_UserCancelAuthTicket(first));
    assert(cancelled + 3 == forwarded()->ticketsCancelled);
    assert(SB_OK == SteamBridge_UserCancelAuthTicket(third));
    assert(cancelled + 4 == forwarded()->ticketsCancelled && firstNative == forwarded()->cancelledTicket);
    SteamBridge_HostShutdown();
    assert(cancelled + 4 == forwarded()->ticketsCancelled);
    SteamBridge_HostSetClientCallback(nullptr, nullptr);
}

void QueueAuthSessionResponse(EAuthSessionResponse response)
{
    ValidateAuthTicketResponse_t validated{};
    validated.m_SteamID              = CSteamID(uint64(PlayerSteamID));
    validated.m_eAuthSessionResponse = response;
    validated.m_OwnerSteamID         = CSteamID(uint64(OwnerSteamID));
    Queue(validated, true);
}
void CheckAuthSessionResponse(const ServerEvents& events, int expectedCount, EAuthSessionResponse expectedResponse)
{
    assert(expectedCount == events.count && SB_SERVER_AUTH_SESSION_RESPONSE == events.last.kind);
    assert(PlayerSteamID == events.last.steamID && OwnerSteamID == events.last.ownerSteamID && expectedResponse == events.last.result);
}
SteamBridgeStatus BeginAuthSession(int32_t& result) { return SteamBridge_ServerBeginAuthSession(PlayerSteamID, MockAuthTicket, MOCK_AUTH_TICKET_BYTES, &result); }

// The game server begins and ends authentication sessions and reports every verdict Steam gives
// while a session is open. A verdict for a session that ended, also by the game server's
// shutdown, is dropped, and the player begins again only after the dispatch that drops it.
void ServerAuthSessions(const char* mock)
{
    assert(SB_OK == SteamBridge_HostInit(mock, 0));
    // A dedicated server has no client to issue tickets, and no game server yet.
    CheckNoAuthTicket(SB_UNAVAILABLE, GameServerSteamID, SB_AUTH_TICKET_BYTES);
    int32_t result = k_EBeginAuthSessionResultOK;
    assert(SB_UNAVAILABLE == BeginAuthSession(result) && SB_AUTH_SESSION_NOT_ASKED == result);
    assert(SB_OK == SteamBridge_ServerInit(0, 27015, 27015, SB_SERVER_MODE_SECURE, "1.0"));
    ServerEvents events;
    SteamBridge_ServerSetCallback(OnServer, &events);
    assert(SB_INVALID_ARGUMENT == SteamBridge_ServerBeginAuthSession(PlayerSteamID, MockAuthTicket, MOCK_AUTH_TICKET_BYTES, nullptr));
    assert(SB_INVALID_ARGUMENT == SteamBridge_ServerBeginAuthSession(0, MockAuthTicket, MOCK_AUTH_TICKET_BYTES, &result));
    assert(SB_AUTH_SESSION_NOT_ASKED == result);
    assert(SB_INVALID_ARGUMENT == SteamBridge_ServerBeginAuthSession(PlayerSteamID, nullptr, MOCK_AUTH_TICKET_BYTES, &result));
    assert(SB_INVALID_ARGUMENT == SteamBridge_ServerBeginAuthSession(PlayerSteamID, MockAuthTicket, 0, &result));

    // Steam rejects a malformed ticket at once and opens no session, so its verdict is dropped.
    // The fixture accepts only its own ticket, so the bytes reach Steam unchanged.
    constexpr char OtherTicket[] = "nope";
    static_assert(sizeof(OtherTicket) == sizeof(MockAuthTicket));
    assert(SB_FAILED == SteamBridge_ServerBeginAuthSession(PlayerSteamID, OtherTicket, MOCK_AUTH_TICKET_BYTES, &result));
    assert(k_EBeginAuthSessionResultInvalidTicket == result);
    mock::setBeginAuthSession(k_EBeginAuthSessionResultInvalidTicket);
    assert(SB_FAILED == BeginAuthSession(result) && k_EBeginAuthSessionResultInvalidTicket == result);
    QueueAuthSessionResponse(k_EAuthSessionResponseAuthTicketInvalid);
    SteamBridge_ServerRunCallbacks();
    assert(0 == events.count);
    mock::setBeginAuthSession(k_EBeginAuthSessionResultOK);

    // OK only opens the session. Steam's verdict follows, and again whenever it changes.
    assert(SB_OK == BeginAuthSession(result) && k_EBeginAuthSessionResultOK == result);
    assert(PlayerSteamID == forwarded()->beganSteamID && MOCK_AUTH_TICKET_BYTES == forwarded()->beganBytes);
    QueueAuthSessionResponse(k_EAuthSessionResponseOK);
    SteamBridge_ServerRunCallbacks();
    CheckAuthSessionResponse(events, 1, k_EAuthSessionResponseOK);
    QueueAuthSessionResponse(k_EAuthSessionResponseVACBanned);
    SteamBridge_ServerRunCallbacks();
    CheckAuthSessionResponse(events, 2, k_EAuthSessionResponseVACBanned);
    // A second ticket for an open session is a duplicate and leaves the session open.
    assert(SB_FAILED == BeginAuthSession(result) && k_EBeginAuthSessionResultDuplicateRequest == result);
    QueueAuthSessionResponse(k_EAuthSessionResponseLoggedInElseWhere);
    SteamBridge_ServerRunCallbacks();
    CheckAuthSessionResponse(events, 3, k_EAuthSessionResponseLoggedInElseWhere);

    // Ending the session drops its late verdicts, also one Steam queued before the end, and ending
    // it again does not reach Steam. The player cannot begin again before the next dispatch has
    // dropped them, or the new session would receive them.
    const int ended = forwarded()->sessionsEnded;
    QueueAuthSessionResponse(k_EAuthSessionResponseOK);
    assert(SB_OK == SteamBridge_ServerEndAuthSession(PlayerSteamID));
    assert(ended + 1 == forwarded()->sessionsEnded && PlayerSteamID == forwarded()->endedSteamID);
    assert(SB_OK == SteamBridge_ServerEndAuthSession(PlayerSteamID));
    assert(ended + 1 == forwarded()->sessionsEnded);
    assert(SB_FAILED == BeginAuthSession(result) && SB_AUTH_SESSION_NOT_ASKED == result);
    QueueAuthSessionResponse(k_EAuthSessionResponseAuthTicketCanceled);
    SteamBridge_ServerRunCallbacks();
    assert(3 == events.count);
    // After that dispatch the player begins again and receives the new session's verdict.
    assert(SB_OK == BeginAuthSession(result) && k_EBeginAuthSessionResultOK == result);
    QueueAuthSessionResponse(k_EAuthSessionResponseOK);
    SteamBridge_ServerRunCallbacks();
    CheckAuthSessionResponse(events, 4, k_EAuthSessionResponseOK);

    // The game server's shutdown ends the sessions it holds; a verdict still queued then is
    // dropped by the next game server, before whose first dispatch the player cannot begin again.
    QueueAuthSessionResponse(k_EAuthSessionResponseOK);
    SteamBridge_ServerShutdown();
    assert(ended + 2 == forwarded()->sessionsEnded && PlayerSteamID == forwarded()->endedSteamID);
    assert(SB_OK == SteamBridge_ServerEndAuthSession(PlayerSteamID));
    assert(ended + 2 == forwarded()->sessionsEnded);
    assert(SB_UNAVAILABLE == BeginAuthSession(result) && SB_AUTH_SESSION_NOT_ASKED == result);
    assert(SB_OK == SteamBridge_ServerInit(0, 27015, 27015, SB_SERVER_MODE_SECURE, "1.0"));
    assert(SB_FAILED == BeginAuthSession(result) && SB_AUTH_SESSION_NOT_ASKED == result);
    SteamBridge_ServerRunCallbacks();
    assert(4 == events.count && 0 == mock::stat(MOCK_HOST_QUEUED));
    assert(SB_OK == BeginAuthSession(result) && k_EBeginAuthSessionResultOK == result);
    SteamBridge_ServerSetCallback(nullptr, nullptr);
    SteamBridge_HostShutdown();
    assert(ended + 3 == forwarded()->sessionsEnded);
}

constexpr auto        SlowDebugCallbackTime = std::chrono::milliseconds(100);
std::atomic<bool>     slowDebugEntered, slowDebugStopping, slowDebugFinished;
void STEAMBRIDGE_CALL OnSlowDebug(int32_t, const char*)
{
    slowDebugEntered = true;
    // Stay inside the callback until the test is about to stop it.
    while (!slowDebugStopping)
        std::this_thread::yield();
    std::this_thread::sleep_for(SlowDebugCallbackTime);
    slowDebugFinished = true;
}
// Runs stop while another thread is inside the diagnostics callback; stop has to wait for it.
template <class F> void CheckWaitsForDebugCallback(F&& stop)
{
    slowDebugEntered  = false;
    slowDebugStopping = false;
    slowDebugFinished = false;
    assert(SB_OK == SteamBridge_NetworkingSetDebugOutput(k_ESteamNetworkingSocketsDebugOutputType_Msg, OnSlowDebug));
    std::thread steam([] { emitDebug(k_ESteamNetworkingSocketsDebugOutputType_Msg, "slow"); });
    while (!slowDebugEntered)
        std::this_thread::yield();
    slowDebugStopping = true;
    stop();
    assert(slowDebugFinished);
    steam.join();
}
std::atomic<bool>                          debugCallbackRegistered[2];
std::atomic<int>                           debugCallbackCalls;
template <int Index> void STEAMBRIDGE_CALL OnRegisteredDebug(int32_t, const char*)
{
    assert(debugCallbackRegistered[Index]);
    std::this_thread::yield();
    assert(debugCallbackRegistered[Index]);
    ++debugCallbackCalls;
}
// Replaces and removes callbacks while other threads emit; none may run after it was replaced or removed.
void DebugCallbackChanges()
{
    constexpr int     Rounds   = 2000;
    constexpr int     MinCalls = 100;
    std::atomic<bool> stopEmitting{};
    auto              emit = [&] {
        while (!stopEmitting)
            emitDebug(k_ESteamNetworkingSocketsDebugOutputType_Msg, "busy");
    };
    std::thread emitters[]{std::thread(emit), std::thread(emit), std::thread(emit)};
    for (int round = 0; round < Rounds || debugCallbackCalls < MinCalls; ++round)
    {
        debugCallbackRegistered[0] = true;
        assert(SB_OK == SteamBridge_NetworkingSetDebugOutput(k_ESteamNetworkingSocketsDebugOutputType_Msg, OnRegisteredDebug<0>));
        std::this_thread::yield();
        debugCallbackRegistered[1] = true;
        assert(SB_OK == SteamBridge_NetworkingSetDebugOutput(k_ESteamNetworkingSocketsDebugOutputType_Msg, OnRegisteredDebug<1>));
        debugCallbackRegistered[0] = false;
        std::this_thread::yield();
        assert(SB_OK == SteamBridge_NetworkingSetDebugOutput(k_ESteamNetworkingSocketsDebugOutputType_None, nullptr));
        debugCallbackRegistered[1] = false;
    }
    stopEmitting = true;
    for (auto& emitter : emitters)
        emitter.join();
}
void NetworkingDebugCallback(const char* fixture)
{
    // Without a session nothing can be forwarded, but removing the callback still succeeds.
    assert(SB_UNAVAILABLE == SteamBridge_NetworkingSetDebugOutput(k_ESteamNetworkingSocketsDebugOutputType_Msg, OnDebug));
    assert(SB_OK == SteamBridge_NetworkingSetDebugOutput(k_ESteamNetworkingSocketsDebugOutputType_None, nullptr));

    assert(SB_OK == SteamBridge_HostInit(fixture, 1));
    CheckWaitsForDebugCallback([] { assert(SB_OK == SteamBridge_NetworkingSetDebugOutput(k_ESteamNetworkingSocketsDebugOutputType_None, nullptr)); });
    CheckWaitsForDebugCallback([] { assert(SB_OK == SteamBridge_NetworkingSetDebugOutput(k_ESteamNetworkingSocketsDebugOutputType_Msg, OnDebug)); });
    // A failed replacement keeps the callback; removing it ignores the level.
    assert(SB_INVALID_ARGUMENT == SteamBridge_NetworkingSetDebugOutput(k_ESteamNetworkingSocketsDebugOutputType_None - 1, OnSlowDebug));
    assert(emitDebug(k_ESteamNetworkingSocketsDebugOutputType_Msg, "kept") && !std::strcmp("kept", debugOutput.text));
    assert(SB_OK == SteamBridge_NetworkingSetDebugOutput(k_ESteamNetworkingSocketsDebugOutputType_None - 1, nullptr));
    assert(!emitDebug(k_ESteamNetworkingSocketsDebugOutputType_Msg, "off"));
    DebugCallbackChanges();
    // The client's session forwards the diagnostics, so the game server's shutdown keeps them.
    assert(SB_OK == SteamBridge_ServerInit(0, 27015, 27015, SB_SERVER_MODE_SECURE, "1.0"));
    assert(SB_OK == SteamBridge_NetworkingSetDebugOutput(k_ESteamNetworkingSocketsDebugOutputType_Msg, OnDebug));
    SteamBridge_ServerShutdown();
    assert(emitDebug(k_ESteamNetworkingSocketsDebugOutputType_Msg, "client") && !std::strcmp("client", debugOutput.text));
    CheckWaitsForDebugCallback(SteamBridge_HostShutdown);
    assert(!emitDebug(k_ESteamNetworkingSocketsDebugOutputType_Msg, "off"));

    // Without a client the game server's session forwards them.
    assert(SB_OK == SteamBridge_HostInit(fixture, 0));
    assert(SB_OK == SteamBridge_ServerInit(0, 27015, 27015, SB_SERVER_MODE_SECURE, "1.0"));
    CheckWaitsForDebugCallback(SteamBridge_ServerShutdown);
    assert(!emitDebug(k_ESteamNetworkingSocketsDebugOutputType_Msg, "off"));
    assert(SB_OK == SteamBridge_NetworkingSetDebugOutput(k_ESteamNetworkingSocketsDebugOutputType_None, nullptr));
    SteamBridge_HostShutdown();
}

int main(int argc, char** argv)
{
    assert(argc == 3);
    // Hold a fixture reference so its counters persist across bridge sessions.
    auto module = platform::LoadRuntime(argv[1]);
    assert(module);
    mock::failInit             = platform::Resolve<SetIntFn>(module, "MockHostSetFailInit");
    mock::voiceResult          = platform::Resolve<SetIntFn>(module, "MockHostSetVoiceResult");
    mock::stat                 = platform::Resolve<StatFn>(module, "MockHostStat");
    mock::getForwarded         = platform::Resolve<ForwardedFn>(module, "MockHostForwarded");
    mock::queue                = platform::Resolve<QueueFn>(module, "MockHostQueue");
    mock::queueFake            = platform::Resolve<QueueFakeFn>(module, "MockHostQueueFakeMessage");
    mock::queueP2P             = platform::Resolve<QueueP2PFn>(module, "MockHostQueueP2PPacket");
    mock::setFakeIP            = platform::Resolve<SetFakeIPFn>(module, "MockHostSetFakeIP");
    mock::emitDebug            = platform::Resolve<EmitDebugFn>(module, "MockHostEmitDebug");
    mock::setApps              = platform::Resolve<SetAppsFn>(module, "MockHostSetApps");
    mock::setLaunchCommandLine = platform::Resolve<SetTextFn>(module, "MockHostSetLaunchCommandLine");
    mock::setFriends           = platform::Resolve<SetIntFn>(module, "MockHostSetFriends");
    mock::setServerInterfaces  = platform::Resolve<SetIntFn>(module, "MockHostSetServerInterfaces");
    mock::setServerDetails     = platform::Resolve<SetDetailsFn>(module, "MockHostSetServerDetails");
    mock::listAnswer           = platform::Resolve<AnswerFn>(module, "MockHostServerListAnswer");
    mock::pingAnswer           = platform::Resolve<SetIntFn>(module, "MockHostPingAnswer");
    mock::playersAnswer        = platform::Resolve<SetIntFn>(module, "MockHostPlayersAnswer");
    mock::setAuthTicket        = platform::Resolve<SetIntFn>(module, "MockHostSetAuthTicket");
    mock::setBeginAuthSession  = platform::Resolve<SetIntFn>(module, "MockHostSetBeginAuthSession");
    assert(mock::failInit && mock::voiceResult && mock::stat && mock::getForwarded && mock::queue);
    assert(mock::queueFake && mock::setFakeIP && mock::emitDebug && mock::setApps && mock::setLaunchCommandLine);
    assert(mock::setFriends && mock::setServerInterfaces && mock::setServerDetails && mock::listAnswer && mock::pingAnswer && mock::playersAnswer);
    assert(mock::setAuthTicket && mock::setBeginAuthSession);
    Unavailable(argv[2]);
    Client(argv[1]);
    Apps(argv[1]);
    Servers(argv[1], MOCK_SERVERS_BOTH);
    Servers(argv[1], MOCK_SERVERS_ONLY_002);
    ServersUnavailable(argv[1]);
    DedicatedServer(argv[1]);
    ClientSessionTickets(argv[1]);
    ServerAuthSessions(argv[1]);
    NetworkingDebugCallback(argv[1]);
    Breakpad(argv[1]);
    platform::UnloadRuntime(module);
    assert(IsLoaded(reinterpret_cast<const void*>(mock::stat)));
}
