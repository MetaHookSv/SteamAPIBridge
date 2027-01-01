#pragma once
#include <stdint.h>

#if defined(_WIN32)
#    ifdef STEAMAPIBRIDGE_EXPORTS
#        define STEAMBRIDGE_API __declspec(dllexport)
#    else
#        define STEAMBRIDGE_API __declspec(dllimport)
#    endif
#    define STEAMBRIDGE_CALL __cdecl
#else
#    define STEAMBRIDGE_API __attribute__((visibility("default")))
#    define STEAMBRIDGE_CALL
#endif
#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct SteamBridgeContext* SteamBridgeContextHandle;
    typedef int32_t                    SteamBridgeStatus;
    enum
    {
        SB_OK               = 0,
        SB_UNAVAILABLE      = 1,
        SB_INVALID_ARGUMENT = 2,
        SB_FAILED           = 3
    };
    enum
    {
        SB_CAP_USER        = 1,
        SB_CAP_SCREENSHOTS = 2,
        SB_CAP_HTTP        = 4
    };
    enum
    {
        SB_HTTP_HEADERS  = 1,
        SB_HTTP_DATA     = 2,
        SB_HTTP_COMPLETE = 3
    };
    enum
    {
        SB_HTTP_GET    = 1,
        SB_HTTP_HEAD   = 2,
        SB_HTTP_POST   = 3,
        SB_HTTP_PUT    = 4,
        SB_HTTP_DELETE = 5
    };
    enum
    {
        SB_STEAM_RESULT_OK         = 1,
        SB_STEAM_RESULT_IO_FAILURE = 37
    };

    typedef struct SteamBridgeHTTPEvent
    {
        uint32_t kind;
        uint32_t request;
        uint32_t offset;
        uint32_t bytes;
        int32_t  statusCode;
        uint32_t successful;
        uint32_t ioFailure;
    } SteamBridgeHTTPEvent;
    typedef void(STEAMBRIDGE_CALL* SteamBridgeHTTPCallback)(void*, const SteamBridgeHTTPEvent*);
    typedef void(STEAMBRIDGE_CALL* SteamBridgeScreenshotCallback)(void*, uint32_t screenshot, int32_t result);

    // Callbacks execute on the host Steam callback thread. Event pointers are borrowed
    // for the duration of the call. Destroying a context from its callback is supported.
    // The host owns Steam initialization and callback pumping. Destroy contexts before
    // shutting Steam down; do not use a context concurrently with its destruction.
    STEAMBRIDGE_API SteamBridgeContextHandle STEAMBRIDGE_CALL SteamBridge_CreateContext(void);
    STEAMBRIDGE_API void STEAMBRIDGE_CALL                     SteamBridge_DestroyContext(SteamBridgeContextHandle context);
    STEAMBRIDGE_API uint32_t STEAMBRIDGE_CALL                 SteamBridge_GetCapabilities(SteamBridgeContextHandle context);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL        SteamBridge_GetSteamID(SteamBridgeContextHandle context, uint64_t* id);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL        SteamBridge_SubscribeScreenshots(SteamBridgeContextHandle context, SteamBridgeScreenshotCallback callback, void* user);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL        SteamBridge_WriteScreenshot(SteamBridgeContextHandle context, const void* rgb, uint32_t size, int32_t width, int32_t height, uint32_t* screenshot);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL        SteamBridge_AddScreenshot(SteamBridgeContextHandle context, const char* file, const char* thumbnail, int32_t width, int32_t height, uint32_t* screenshot);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL        SteamBridge_SetScreenshotLocation(SteamBridgeContextHandle context, uint32_t screenshot, const char* location);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL        SteamBridge_TagScreenshotUser(SteamBridgeContextHandle context, uint32_t screenshot, uint64_t id);

    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTTPCreate(SteamBridgeContextHandle context, int32_t method, const char* url, uint32_t* request);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTTPRelease(SteamBridgeContextHandle context, uint32_t request);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTTPSend(SteamBridgeContextHandle context, uint32_t request, uint32_t stream, SteamBridgeHTTPCallback callback, void* user);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTTPSetTimeout(SteamBridgeContextHandle context, uint32_t request, uint32_t seconds);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTTPSetHeader(SteamBridgeContextHandle context, uint32_t request, const char* name, const char* value);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTTPSetBody(SteamBridgeContextHandle context, uint32_t request, const char* contentType, const void* data, uint32_t size);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTTPSetCertificateVerification(SteamBridgeContextHandle context, uint32_t request, uint32_t required);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTTPGetHeaderSize(SteamBridgeContextHandle context, uint32_t request, const char* name, uint32_t* size);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTTPGetHeader(SteamBridgeContextHandle context, uint32_t request, const char* name, void* data, uint32_t size);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTTPGetBodySize(SteamBridgeContextHandle context, uint32_t request, uint32_t* size);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTTPGetBody(SteamBridgeContextHandle context, uint32_t request, void* data, uint32_t size);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTTPGetStreamData(SteamBridgeContextHandle context, uint32_t request, uint32_t offset, void* data, uint32_t size);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTTPCreateCookies(SteamBridgeContextHandle context, uint32_t allowModification, uint32_t* cookies);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTTPReleaseCookies(SteamBridgeContextHandle context, uint32_t cookies);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTTPSetCookies(SteamBridgeContextHandle context, uint32_t request, uint32_t cookies);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTTPSetCookie(SteamBridgeContextHandle context, uint32_t cookies, const char* host, const char* url, const char* cookie);

    // Host session. A host that has no Steam session of its own (a game engine) asks the
    // bridge to load the runtime and own SteamAPI/SteamGameServer initialization. Consumers
    // of a game that initializes Steam itself must not call these functions.
    // runtimePath names the steam_api runtime file; NULL loads the platform runtime
    // (steam_api.dll, steam_api64.dll or libsteam_api.so) from the bridge's directory.
    // IP addresses and ports are passed to Steam unchanged. Host functions are not
    // thread-safe; call them from the host's main thread.
    enum
    {
        SB_CLIENT_GAMESERVER_DENY           = 1,
        SB_CLIENT_GAMESERVER_CHANGE         = 2,
        SB_CLIENT_OVERLAY                   = 3,
        SB_CLIENT_NEW_URL_LAUNCH_PARAMETERS = 4,
        SB_CLIENT_RICH_PRESENCE_JOIN        = 5,
        SB_CLIENT_AUTH_TICKET_RESPONSE      = 6,
        SB_CLIENT_P2P_SESSION_REQUEST       = 7,
        SB_CLIENT_P2P_SESSION_FAIL          = 8
    };
    enum
    {
        SB_SERVER_LOGON_SUCCESS         = 1,
        SB_SERVER_LOGON_FAILURE         = 2,
        SB_SERVER_POLICY                = 3,
        SB_SERVER_CLIENT_APPROVE        = 4,
        SB_SERVER_CLIENT_DENY           = 5,
        SB_SERVER_CLIENT_KICK           = 6,
        SB_SERVER_FAKE_IP_RESULT        = 7,
        SB_SERVER_AUTH_SESSION_RESPONSE = 8
    };
    // Values of Steamworks EServerMode.
    enum
    {
        SB_SERVER_MODE_NO_AUTHENTICATION = 1,
        SB_SERVER_MODE_AUTHENTICATION    = 2,
        SB_SERVER_MODE_SECURE            = 3
    };
    enum
    {
        SB_SERVER_TEXT_BYTES    = 128,
        SB_CLIENT_SERVER_BYTES  = 64,
        SB_CLIENT_CONNECT_BYTES = 256
    };

    // serverIP/serverPort are copied from Steam's ClientGameServerDeny_t unchanged.
    // friendSteamID and connect are copied from GameRichPresenceJoinRequested_t.
    // SB_CLIENT_AUTH_TICKET_RESPONSE sets authTicket, the SteamBridge_UserGetAuthSessionTicket
    // handle it answers, and result, the Steam EResult of GetAuthSessionTicketResponse_t.
    // SB_CLIENT_P2P_SESSION_REQUEST and SB_CLIENT_P2P_SESSION_FAIL set friendSteamID to the remote
    // user, who need not be a friend; the failure also sets result, the Steam EP2PSessionError.
    typedef struct SteamBridgeClientEvent
    {
        uint32_t kind;
        uint32_t serverIP;
        uint32_t serverPort;
        uint32_t secure;
        uint32_t reason;
        uint32_t active;
        char     server[SB_CLIENT_SERVER_BYTES];
        char     password[SB_CLIENT_SERVER_BYTES];
        uint64_t friendSteamID;
        char     connect[SB_CLIENT_CONNECT_BYTES];
        uint32_t authTicket;
        int32_t  result;
    } SteamBridgeClientEvent;
    // result is the Steam EResult of a logon failure or a FakeIP request, or the
    // EAuthSessionResponse of an authentication session; reason is the EDenyReason of a deny or
    // kick. SB_SERVER_AUTH_SESSION_RESPONSE copies ValidateAuthTicketResponse_t into steamID,
    // ownerSteamID (different when the game is borrowed) and result.
    typedef struct SteamBridgeServerEvent
    {
        uint32_t kind;
        int32_t  result;
        uint32_t secure;
        uint32_t reason;
        uint64_t steamID;
        uint64_t ownerSteamID;
        char     text[SB_SERVER_TEXT_BYTES];
    } SteamBridgeServerEvent;
    typedef void(STEAMBRIDGE_CALL* SteamBridgeClientCallback)(void*, const SteamBridgeClientEvent*);
    typedef void(STEAMBRIDGE_CALL* SteamBridgeServerCallback)(void*, const SteamBridgeServerEvent*);

    // Loads the runtime and, when initializeClient is nonzero, initializes the Steam client.
    // A dedicated server passes zero and only uses the game server functions.
    // SB_UNAVAILABLE: the runtime or a required export is missing; SB_FAILED: SteamAPI
    // initialization failed (Steam is not running or the user does not own the application);
    // SB_INVALID_ARGUMENT: the host session is already active.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HostInit(const char* runtimePath, uint32_t initializeClient);
    // Shuts down the game server (if active) and the client, then unloads the runtime.
    // Called from a host callback, the shutdown runs after the dispatcher returns.
    STEAMBRIDGE_API void STEAMBRIDGE_CALL     SteamBridge_HostShutdown(void);
    STEAMBRIDGE_API uint32_t STEAMBRIDGE_CALL SteamBridge_HostIsActive(void);
    STEAMBRIDGE_API uint32_t STEAMBRIDGE_CALL SteamBridge_HostIsClientActive(void);
    // Dispatches client callbacks; events reach the client callback synchronously.
    STEAMBRIDGE_API void STEAMBRIDGE_CALL SteamBridge_HostRunCallbacks(void);
    STEAMBRIDGE_API void STEAMBRIDGE_CALL SteamBridge_HostSetClientCallback(SteamBridgeClientCallback callback, void* user);

    // Installs Steam's Breakpad crash handler (SteamAPI_UseBreakpadCrashHandler). Call it once per
    // process before SteamBridge_HostInit; runtimePath is as for SteamBridge_HostInit. The handler
    // lives in the runtime, so the bridge keeps the runtime loaded for the rest of the process,
    // even after this bridge is unloaded. date is "Mmm dd yyyy" and time "hh:mm:ss" (__DATE__ and
    // __TIME__). SB_INVALID_ARGUMENT: a string is NULL, the handler is already installed or the
    // host session is active; SB_UNAVAILABLE: the runtime or the export is missing.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HostUseBreakpadCrashHandler(const char* runtimePath, const char* version, const char* date, const char* time, uint32_t fullMemoryDumps);
    // Sets the application ID that Breakpad reports crashes under. It uses the loaded runtime and
    // does not load one; SB_UNAVAILABLE: no runtime is loaded or the export is missing.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HostSetBreakpadAppID(uint32_t appID);

    // Writes the client's connection ticket for a game server; *size receives its length.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_UserInitiateGameConnection(void* ticket, uint32_t capacity, uint64_t serverSteamID, uint32_t serverIP, uint16_t serverPort, uint32_t secure, uint32_t* size);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_UserTerminateGameConnection(uint32_t serverIP, uint16_t serverPort);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_UserAdvertiseGame(uint64_t serverSteamID, uint32_t serverIP, uint16_t serverPort);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_UserGetSteamID(uint64_t* id);
    // Copies the persona name, truncated and NUL-terminated.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_UserGetPersonaName(char* name, uint32_t capacity);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_UserIsSubscribedApp(uint32_t appID, uint32_t* subscribed);
    // Copies the running application's language ("english", "schinese", ...), truncated and
    // NUL-terminated.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_UserGetCurrentGameLanguage(char* language, uint32_t capacity);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_UserIsLowViolence(uint32_t* lowViolence);
    // Copies the Steam URL launch command line, NUL-terminated. Pass NULL and capacity 0 to
    // query only the required size (including NUL) in *bytes; *bytes receives zero when none is set.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_UserGetLaunchCommandLine(char* commandLine, uint32_t capacity, uint32_t* bytes);

    // Voice. Get and Decompress succeed only for Steam's k_EVoiceResultOK; any other
    // voice result returns SB_FAILED with zero lengths.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_VoiceStartRecording(void);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_VoiceStopRecording(void);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_VoiceGetAvailable(uint32_t* compressedBytes);
    // pcm may be NULL. Otherwise Steam also writes uncompressed PCM at pcmSampleRate.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_VoiceGet(void* compressed, uint32_t capacity, uint32_t* compressedBytes, void* pcm, uint32_t pcmCapacity, uint32_t* pcmBytes, uint32_t pcmSampleRate);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_VoiceDecompress(const void* compressed, uint32_t bytes, void* pcm, uint32_t pcmCapacity, uint32_t* pcmBytes, uint32_t sampleRate);
    STEAMBRIDGE_API uint32_t STEAMBRIDGE_CALL          SteamBridge_VoiceGetOptimalSampleRate(void);

    // Game server. mode is an SB_SERVER_MODE_* value.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerInit(uint32_t serverIP, uint16_t gamePort, uint16_t queryPort, int32_t mode, const char* version);
    // Called from a host callback, the shutdown runs after the dispatcher returns.
    STEAMBRIDGE_API void STEAMBRIDGE_CALL     SteamBridge_ServerShutdown(void);
    STEAMBRIDGE_API uint32_t STEAMBRIDGE_CALL SteamBridge_ServerIsActive(void);
    // Dispatches game server callbacks; events reach the server callback synchronously.
    STEAMBRIDGE_API void STEAMBRIDGE_CALL              SteamBridge_ServerRunCallbacks(void);
    STEAMBRIDGE_API void STEAMBRIDGE_CALL              SteamBridge_ServerSetCallback(SteamBridgeServerCallback callback, void* user);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerSetProduct(const char* product);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerSetModDir(const char* modDir);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerSetDedicatedServer(uint32_t dedicated);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerSetGameDescription(const char* description);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerLogOnAnonymous(void);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerLogOff(void);
    STEAMBRIDGE_API uint32_t STEAMBRIDGE_CALL          SteamBridge_ServerIsLoggedOn(void);
    STEAMBRIDGE_API uint32_t STEAMBRIDGE_CALL          SteamBridge_ServerIsSecure(void);
    STEAMBRIDGE_API uint64_t STEAMBRIDGE_CALL          SteamBridge_ServerGetSteamID(void);
    STEAMBRIDGE_API uint32_t STEAMBRIDGE_CALL          SteamBridge_ServerWasRestartRequested(void);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerSetAdvertiseServerActive(uint32_t active);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerSetMaxPlayerCount(int32_t players);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerSetBotPlayerCount(int32_t bots);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerSetServerName(const char* name);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerSetMapName(const char* map);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerSetPasswordProtected(uint32_t passwordProtected);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerClearAllKeyValues(void);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerSetKeyValue(const char* key, const char* value);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerSendUserConnectAndAuthenticate(uint32_t clientIP, const void* ticket, uint32_t bytes, uint64_t* steamID);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerCreateUnauthenticatedUserConnection(uint64_t* steamID);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerSendUserDisconnect(uint64_t steamID);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerUpdateUserData(uint64_t steamID, const char* name, uint32_t score);
    // Shared-socket master server traffic.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerHandleIncomingPacket(const void* data, uint32_t bytes, uint32_t ip, uint16_t port);
    // Returns the packet length, or zero when no packet is pending.
    STEAMBRIDGE_API uint32_t STEAMBRIDGE_CALL SteamBridge_ServerGetNextOutgoingPacket(void* data, uint32_t capacity, uint32_t* ip, uint16_t* port);
    // Asks Steam for a FakeIP with ports fake ports; SB_SERVER_FAKE_IP_RESULT reports the outcome.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerBeginAsyncRequestFakeIP(int32_t ports);
    // *result receives the Steam EResult of the request (k_EResultBusy while it is pending). On
    // k_EResultOK, *ip and up to count ports from firstPort are written; otherwise they are cleared.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerGetFakeIP(int32_t firstPort, int32_t* result, uint32_t* ip, uint16_t* ports, uint32_t count);

    // Session tickets (ISteamUser::GetAuthSessionTicket, ISteamGameServer::BeginAuthSession), host
    // mode. They authenticate a player to a game server by SteamID, for routes where the IPv4-bound
    // ticket of SteamBridge_UserInitiateGameConnection does not apply. Call them on the host's main
    // thread.
    typedef uint32_t SteamBridgeAuthTicketHandle;
    enum
    {
        SB_AUTH_TICKET_INVALID = 0,
        // The ticket buffer size Steam's documentation suggests. Steam cannot report the size a
        // ticket needs; a larger buffer is accepted.
        SB_AUTH_TICKET_BYTES = 1024,
        // The *result of SteamBridge_ServerBeginAuthSession when Steam was not asked. Steam's
        // k_EBeginAuthSessionResultOK is 0, so zero cannot mean "not asked".
        SB_AUTH_SESSION_NOT_ASKED = -1
    };
    // Writes a ticket that only the game server serverSteamID accepts, and *bytes its length. Take
    // serverSteamID from a source the client trusts, not from the server's own reply. *handle
    // names the ticket in SB_CLIENT_AUTH_TICKET_RESPONSE, which reports when Steam has registered it,
    // and in SteamBridge_UserCancelAuthTicket. Handles are never reused, not even after a restart.
    // A serverSteamID that is not a valid SteamID is SB_INVALID_ARGUMENT, so every ticket is bound to
    // its server. SB_FAILED: Steam issued no ticket, or one that does not fit capacity. Failures
    // clear the outputs that are not NULL.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_UserGetAuthSessionTicket(uint64_t serverSteamID, void* ticket, uint32_t capacity, uint32_t* bytes, SteamBridgeAuthTicketHandle* handle);
    // Cancels a ticket when the game with its server ends; the server then receives
    // k_EAuthSessionResponseAuthTicketCanceled. Cancelling a ticket again, also after the client
    // session shut down and cancelled it, is harmless; a handle never issued is SB_INVALID_ARGUMENT.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_UserCancelAuthTicket(SteamBridgeAuthTicketHandle handle);
    // Starts validating the ticket of the player steamID. *result receives Steam's
    // EBeginAuthSessionResult, or SB_AUTH_SESSION_NOT_ASKED, and anything but
    // k_EBeginAuthSessionResultOK returns SB_FAILED. OK only means the ticket is well formed:
    // SB_SERVER_AUTH_SESSION_RESPONSE reports Steam's verdict, and again whenever it changes until
    // the session ends (a VAC ban, a cancelled ticket). Steam's responses name only the player, so
    // after the player's session ends the next begin waits for a SteamBridge_ServerRunCallbacks that
    // drops the responses queued for the ended session: until then SB_FAILED with
    // SB_AUTH_SESSION_NOT_ASKED; retry after it.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerBeginAuthSession(uint64_t steamID, const void* ticket, uint32_t bytes, int32_t* result);
    // Ends the session begun for steamID. The responses Steam queued for it before the next
    // SteamBridge_ServerRunCallbacks returns are dropped; one Steam sends later, after the player
    // began again, cannot be told apart. Ending a session that is not open, also after the game
    // server shut down and ended it, is harmless.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServerEndAuthSession(uint64_t steamID);

    // FakeIP datagrams (ISteamNetworkingFakeUDPPort), host mode. IPv4 addresses and ports are in
    // host byte order, as in Steam's SteamNetworkingIPAddr. A client port belongs to the client
    // session and a server port to the game server session; shutting a session down destroys its
    // remaining ports and invalidates their handles. Create and destroy ports on the host's main
    // thread; Send, Receive and ScheduleCleanup may run on any thread while the port exists.
    typedef struct SteamBridgeFakeUDPPort* SteamBridgeFakeUDPPortHandle;
    enum
    {
        SB_FAKE_UDP_NONE      = 0,
        SB_FAKE_UDP_MESSAGE   = 1,
        SB_FAKE_UDP_TOO_LARGE = 2,
        SB_FAKE_UDP_NOT_IP    = 3
    };
    enum
    {
        SB_FAKE_UDP_PEER_BYTES = 128
    };
    // kind is an SB_FAKE_UDP_* value. bytes is the message size, also when it did not fit. ip
    // and port are the sender of a received message. peer is the sender as Steam prints it, for
    // a message that was dropped (SB_FAKE_UDP_TOO_LARGE or SB_FAKE_UDP_NOT_IP).
    typedef struct SteamBridgeFakeUDPMessage
    {
        uint32_t kind;
        uint32_t bytes;
        uint32_t ip;
        uint16_t port;
        char     peer[SB_FAKE_UDP_PEER_BYTES];
    } SteamBridgeFakeUDPMessage;
    typedef void(STEAMBRIDGE_CALL* SteamBridgeNetworkingDebugCallback)(int32_t level, const char* message);

    // gameServer selects the game server session. fakeServerPort is the index of a fake port the
    // game server requested, or -1 for a port that sends to FakeIPs from a local FakeIP.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_FakeUDPPortCreate(uint32_t gameServer, int32_t fakeServerPort, SteamBridgeFakeUDPPortHandle* port);
    STEAMBRIDGE_API void STEAMBRIDGE_CALL              SteamBridge_FakeUDPPortDestroy(SteamBridgeFakeUDPPortHandle port);
    // flags are Steam k_nSteamNetworkingSend_* flags; *result receives the Steam EResult, and
    // anything but k_EResultOK returns SB_FAILED.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_FakeUDPPortSend(SteamBridgeFakeUDPPortHandle port, uint32_t ip, uint16_t remotePort, const void* data, uint32_t bytes, int32_t flags, int32_t* result);
    // Takes at most one pending message. A message from an IP address that fits capacity is
    // copied into data; any other message is dropped and only described.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_FakeUDPPortReceive(SteamBridgeFakeUDPPortHandle port, void* data, uint32_t capacity, SteamBridgeFakeUDPMessage* message);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_FakeUDPPortScheduleCleanup(SteamBridgeFakeUDPPortHandle port, uint32_t ip, uint16_t remotePort);
    // Nonzero when ip is a global or local FakeIP.
    STEAMBRIDGE_API uint32_t STEAMBRIDGE_CALL SteamBridge_IsFakeIPv4(uint32_t ip);
    // Legacy peer-to-peer packets between users (ISteamNetworking), host mode, client session only.
    // Steam deprecated this interface; it is for games whose released versions speak nothing else.
    // It reaches neither FakeIPs nor SteamNetworkingSockets, but one session can use all of them.
    // Send and Receive may run on any thread while the client session exists, with at most one Receive
    // per channel at a time; finish them before shutting the session down. Without the interface every
    // call returns SB_UNAVAILABLE.
    enum
    {
        SB_P2P_NONE      = 0,
        SB_P2P_MESSAGE   = 1,
        SB_P2P_TOO_LARGE = 2
    };
    // Values of Steamworks EP2PSend. Steam refuses unreliable packets above SB_P2P_MAX_UNRELIABLE_BYTES.
    enum
    {
        SB_P2P_SEND_UNRELIABLE = 0,
        SB_P2P_SEND_RELIABLE   = 2
    };
    enum
    {
        SB_P2P_MAX_UNRELIABLE_BYTES = 1200
    };
    // kind is an SB_P2P_* value. bytes is the packet size, also when it did not fit.
    typedef struct SteamBridgeP2PMessage
    {
        uint64_t steamID;
        uint32_t kind;
        uint32_t bytes;
    } SteamBridgeP2PMessage;
    // Nonzero when the client session has the interface.
    STEAMBRIDGE_API uint32_t STEAMBRIDGE_CALL SteamBridge_P2PIsAvailable(void);
    // Sending to a user also accepts that user's session. SB_OK means Steam took the packet; a user
    // that cannot be reached is reported later by SB_CLIENT_P2P_SESSION_FAIL.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_P2PSend(uint64_t steamID, const void* data, uint32_t bytes, int32_t sendType, int32_t channel);
    // Takes at most one pending packet of channel. One that does not fit capacity is dropped and
    // only described.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_P2PReceive(int32_t channel, void* data, uint32_t capacity, SteamBridgeP2PMessage* message);
    // Accept answers SB_CLIENT_P2P_SESSION_REQUEST; ignoring the event refuses the user.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_P2PAcceptSession(uint64_t steamID);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_P2PCloseSession(uint64_t steamID);
    // Forwards SteamNetworkingSockets diagnostics up to level (ESteamNetworkingSocketsDebugOutputType
    // values). The callback may run on any thread, also while Steam holds its own locks, so it must not
    // call Steam or the bridge. NULL stops forwarding and always succeeds, whatever level is and also
    // without a session. Any other call that fails keeps the previous callback.
    // Forwarding belongs to the client session, or to the game server session when no client session
    // provides Steam's networking utilities, and ends when that session shuts down. A shutdown
    // requested by a host callback runs only after the native dispatcher returns.
    // Once this function returns SB_OK, or that shutdown has run, the previous callback no longer runs
    // and its module may be unloaded. Both wait for running callbacks, so the caller must not hold a
    // lock the callback takes. Registering a callback keeps the bridge loaded for the rest of the process.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_NetworkingSetDebugOutput(int32_t level, SteamBridgeNetworkingDebugCallback callback);

    // SteamNetworkingSockets IP and P2P transport (ISteamNetworkingSockets), host mode. Call these
    // on the host's main thread. Functions that create a listen socket, connection or poll group,
    // and the functions that set a callback, take gameServer to select the session: 0 for the
    // client, 1 for the game server. Every other function finds the session from the handle or
    // lease it is given. Handles are unique across both sessions and never reused; a handle is
    // invalid after it is closed or its session shuts down. Addresses are 16 IPv6 bytes in network
    // order (IPv4 as ::ffff:a.b.c.d) and a port in host byte order. The structures below have the
    // same layout on every supported platform; reserved fields are zero.
    typedef uint32_t SteamBridgeSNSConnectionHandle;
    typedef uint32_t SteamBridgeSNSListenSocketHandle;
    typedef uint32_t SteamBridgeSNSPollGroupHandle;
    typedef uint64_t SteamBridgeSNSLease;
    enum
    {
        SB_SNS_INVALID_HANDLE = 0,
        SB_SNS_DEBUG_BYTES    = 128,
        // The text capacity SteamBridge_SNSAddressToString requires, including the NUL.
        SB_SNS_ADDRESS_STRING_BYTES = 48
    };
    // Configuration keys are values of Steam's ESteamNetworkingConfigValue.
    typedef int32_t SteamBridgeSNSConfigKey;
    typedef int32_t SteamBridgeSNSGlobalConfigKey;
    // The int32 SteamBridgeSNSConfigKey values SteamBridge_SNSSetConnectionConfigValue and
    // SteamBridge_SNSSetListenSocketConfigValue accept.
    enum
    {
        SB_SNS_CONFIG_SEND_BUFFER_SIZE      = 9,
        SB_SNS_CONFIG_SEND_RATE_MIN         = 10,
        SB_SNS_CONFIG_SEND_RATE_MAX         = 11,
        SB_SNS_CONFIG_NAGLE_TIME            = 12,
        SB_SNS_CONFIG_TIMEOUT_INITIAL       = 24,
        SB_SNS_CONFIG_TIMEOUT_CONNECTED     = 25,
        SB_SNS_CONFIG_RECV_BUFFER_SIZE      = 47,
        SB_SNS_CONFIG_RECV_BUFFER_MESSAGES  = 48,
        SB_SNS_CONFIG_RECV_MAX_MESSAGE_SIZE = 49
    };
    // The SteamBridgeSNSGlobalConfigKey values that simulate network conditions. Steam applies
    // them to every connection of the process, and only globally. Percentages are 0 to 100,
    // times are milliseconds.
    enum
    {
        // Int32 values, for SteamBridge_SNSSetGlobalConfigValueInt32.
        SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LAG_SEND     = 4,
        SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LAG_RECV     = 5,
        SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_REORDER_TIME = 8,
        SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_DUP_TIME_MAX = 28,
        // Float values, for SteamBridge_SNSSetGlobalConfigValueFloat.
        SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LOSS_SEND       = 2,
        SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_LOSS_RECV       = 3,
        SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_REORDER_SEND    = 6,
        SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_REORDER_RECV    = 7,
        SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_DUP_SEND        = 26,
        SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_DUP_RECV        = 27,
        SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_SEND_AVG = 53,
        SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_SEND_MAX = 54,
        SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_SEND_PCT = 55,
        SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_RECV_AVG = 56,
        SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_RECV_MAX = 57,
        SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_JITTER_RECV_PCT = 58
    };
    typedef struct SteamBridgeSNSAddress
    {
        uint8_t  ipv6[16];
        uint16_t port;
    } SteamBridgeSNSAddress;
    // A snapshot of Steam's SteamNetConnectionInfo_t.
    typedef struct SteamBridgeSNSConnectionInfo
    {
        uint64_t                         peerSteamID;
        SteamBridgeSNSListenSocketHandle listenSocket;              // The listen socket an incoming connection arrived on, or 0.
        int32_t                          state;                     // ESteamNetworkingConnectionState.
        int32_t                          endReason;                 // ESteamNetConnectionEnd, or the reason the peer closed with.
        SteamBridgeSNSAddress            peer;                      // The address Steam reports, which may be zero, as for a pipe or a relay.
        char                             debug[SB_SNS_DEBUG_BYTES]; // NUL-terminated end-of-connection text.
        uint8_t                          reserved[2];
    } SteamBridgeSNSConnectionInfo;
    // A connection state change. An incoming connection is first reported in the Connecting
    // state with the handle to accept and its listen socket.
    typedef struct SteamBridgeSNSEvent
    {
        uint32_t                       gameServer;
        SteamBridgeSNSConnectionHandle connection;
        int32_t                        oldState; // ESteamNetworkingConnectionState.
        uint32_t                       reserved;
        SteamBridgeSNSConnectionInfo   info;
    } SteamBridgeSNSEvent;
    typedef void(STEAMBRIDGE_CALL* SteamBridgeSNSCallback)(void* user, const SteamBridgeSNSEvent* event);
    // A snapshot of Steam's SteamNetConnectionRealTimeStatus_t for the whole connection.
    typedef struct SteamBridgeSNSRealTimeStatus
    {
        int64_t queueTime; // Microseconds. With multiple lanes, use each lane's queueTime instead.
        int32_t state;     // ESteamNetworkingConnectionState.
        int32_t ping;      // Milliseconds.
        float   qualityLocal;
        float   qualityRemote;
        int32_t sendRate; // Bytes per second.
        int32_t pendingUnreliable;
        int32_t pendingReliable;
        int32_t sentUnackedReliable;
    } SteamBridgeSNSRealTimeStatus;
    // Status of one outbound lane, captured together with SteamBridgeSNSRealTimeStatus.
    typedef struct SteamBridgeSNSLaneStatus
    {
        int64_t  queueTime; // Microseconds.
        int32_t  pendingUnreliable;
        int32_t  pendingReliable;
        int32_t  sentUnackedReliable;
        uint32_t reserved;
    } SteamBridgeSNSLaneStatus;
    // A received message. data stays valid until its lease is released or the session shuts down.
    typedef struct SteamBridgeSNSMessage
    {
        SteamBridgeSNSLease lease;
        int64_t             userData;      // The connection's user data when the message was received.
        int64_t             messageNumber; // Independent sequence for each lane.
        // dataStorage keeps the pointer 8 bytes wide on 32-bit targets; read data.
        union
        {
            const void* data;
            uint64_t    dataStorage;
        };
        uint32_t                       bytes;
        SteamBridgeSNSConnectionHandle connection;
        int32_t                        flags; // Only k_nSteamNetworkingSend_Reliable is set.
        union
        {
            uint32_t lane;     // Incoming lane index, zero unless the sender configured more lanes.
            uint32_t reserved; // Previous name of this field.
        };
    } SteamBridgeSNSMessage;
    // Events are borrowed during synchronous host/server callback dispatch. NULL stops delivery.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetCallback(uint32_t gameServer, SteamBridgeSNSCallback callback, void* user);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSCreateListenSocketIP(uint32_t gameServer, const SteamBridgeSNSAddress* address, SteamBridgeSNSListenSocketHandle* listenSocket);
    // The highest P2P virtual port Steam accepts. Steam suggests port 0 for a single listen socket and
    // small numbers for several.
    enum
    {
        SB_SNS_MAX_VIRTUAL_PORT = 0xffff
    };
    // Listens for P2P connections (ConnectP2P) to the session's SteamID on virtualPort, 0 to
    // SB_SNS_MAX_VIRTUAL_PORT. Steam reaches the session through the relay network (SDR) or, when it
    // may, directly. A P2P listen socket has no address: SteamBridge_SNSGetListenSocketAddress
    // returns SB_FAILED for it. Incoming connections arrive as for an IP listen socket.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSCreateListenSocketP2P(uint32_t gameServer, int32_t virtualPort, SteamBridgeSNSListenSocketHandle* listenSocket);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetListenSocketAddress(SteamBridgeSNSListenSocketHandle listenSocket, SteamBridgeSNSAddress* address);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSCloseListenSocket(SteamBridgeSNSListenSocketHandle listenSocket);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSCreatePollGroup(uint32_t gameServer, SteamBridgeSNSPollGroupHandle* group);
    // The group must belong to the connection's session. Use group 0 to remove a connection from its poll group.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetConnectionPollGroup(SteamBridgeSNSConnectionHandle connection, SteamBridgeSNSPollGroupHandle group);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSDestroyPollGroup(SteamBridgeSNSPollGroupHandle group);
    // Outgoing IP connections require gameServer = 0.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSConnectByIPAddress(uint32_t gameServer, const SteamBridgeSNSAddress* address, SteamBridgeSNSConnectionHandle* connection);
    // Connects to the P2P listen socket on virtualPort of the host or game server remoteSteamID.
    // Outgoing P2P connections require gameServer = 0. Steam connects to a session of this process
    // through a local pipe, and refuses at once (SB_FAILED) when that session does not listen on
    // virtualPort. A remote peer Steam cannot reach is reported later, as a connection state change.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSConnectP2P(uint32_t gameServer, uint64_t remoteSteamID, int32_t virtualPort, SteamBridgeSNSConnectionHandle* connection);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSAcceptConnection(SteamBridgeSNSConnectionHandle connection);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSCloseConnection(SteamBridgeSNSConnectionHandle connection, int32_t reason, const char* debug, uint32_t linger);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetConnectionInfo(SteamBridgeSNSConnectionHandle connection, SteamBridgeSNSConnectionInfo* info);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetConnectionUserData(SteamBridgeSNSConnectionHandle connection, int64_t userData);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetConnectionUserData(SteamBridgeSNSConnectionHandle connection, int64_t* userData);
    // The most lanes Steam accepts on one connection. The Steamworks headers do not publish the
    // limit; it is STEAMNETWORKINGSOCKETS_MAX_LANES in Valve's GameNetworkingSockets.
    enum
    {
        SB_SNS_MAX_LANES = 255
    };
    // Configures 1 to SB_SNS_MAX_LANES outbound lanes. The count starts at one and cannot decrease.
    // Each array has laneCount entries or is NULL for equal priorities or weights. Lower priority
    // numbers send first. Positive weights share bandwidth among lanes of the same priority.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSConfigureConnectionLanes(SteamBridgeSNSConnectionHandle connection, int32_t laneCount, const int32_t* priorities, const uint16_t* weights);
    // Pass Steam send flags unchanged. An SDK rejection returns SB_FAILED and its numeric EResult.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSendMessageToConnection(SteamBridgeSNSConnectionHandle connection, const void* data, uint32_t bytes, int32_t flags, int32_t* result, int64_t* messageNumber);
    // Copies the payload to a configured outbound lane. Lane zero forwards to
    // SteamBridge_SNSSendMessageToConnection and works without SB_SNS_CAP_LANES.
    // Other lanes require SB_SNS_CAP_LANES and reject oversized messages with
    // SB_FAILED and k_EResultInvalidParam. Only read messageNumber on success.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSendMessageOnLane(SteamBridgeSNSConnectionHandle connection, uint32_t lane, const void* data, uint32_t bytes, int32_t flags, int32_t* result, int64_t* messageNumber);
    // Receives up to capacity descriptors. Only the reliable bit is preserved in flags.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSReceiveMessagesOnConnection(SteamBridgeSNSConnectionHandle connection, SteamBridgeSNSMessage* messages, int32_t capacity, int32_t* count);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSReceiveMessagesOnPollGroup(SteamBridgeSNSPollGroupHandle group, SteamBridgeSNSMessage* messages, int32_t capacity, int32_t* count);
    // Releases each borrowed payload by lease; leases of both sessions may be mixed. Releasing
    // a lease again is harmless, including after its session shut down.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSReleaseMessages(const SteamBridgeSNSLease* leases, int32_t count);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetConnectionRealTimeStatus(SteamBridgeSNSConnectionHandle connection, SteamBridgeSNSRealTimeStatus* status);
    // Reads the connection totals and the first laneCount outbound lanes in one snapshot.
    // laneCount ranges from zero to the configured lane count; lanes may be NULL when it is zero.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetConnectionRealTimeStatusWithLanes(SteamBridgeSNSConnectionHandle connection, SteamBridgeSNSRealTimeStatus* status, int32_t laneCount, SteamBridgeSNSLaneStatus* lanes);
    // Only the SB_SNS_CONFIG_* keys are accepted.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetConnectionConfigValue(SteamBridgeSNSConnectionHandle connection, SteamBridgeSNSConfigKey key, int32_t value);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetListenSocketConfigValue(SteamBridgeSNSListenSocketHandle listenSocket, SteamBridgeSNSConfigKey key, int32_t value);
    // Reads the value of an SB_SNS_CONFIG_* key that is in effect on the connection. *inherited is
    // nonzero when the connection did not set the key itself and the value comes from above it:
    // the listen socket an incoming connection arrived on, then the SteamNetworkingSockets
    // interface, the global configuration and Steam's default.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetConnectionConfigValue(SteamBridgeSNSConnectionHandle connection, SteamBridgeSNSConfigKey key, int32_t* value, uint32_t* inherited);
    // Only the SB_SNS_GLOBAL_CONFIG_* keys of the function's value type are accepted. They need a
    // running client or game server session. A session restart may reset them, so set them again
    // after SteamBridge_HostInit or SteamBridge_ServerInit.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetGlobalConfigValueInt32(SteamBridgeSNSGlobalConfigKey key, int32_t value);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetGlobalConfigValueFloat(SteamBridgeSNSGlobalConfigKey key, float value);
    // Read the global value in effect, which is Steam's default until it is set. The keys and the
    // session requirement are the setters'.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetGlobalConfigValueInt32(SteamBridgeSNSGlobalConfigKey key, int32_t* value);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetGlobalConfigValueFloat(SteamBridgeSNSGlobalConfigKey key, float* value);
    // Copies Steam's multi-line connection statistics, NUL-terminated. Pass NULL and capacity 0
    // to query only the required size (including NUL) in *bytes; text that does not fit is
    // truncated and *bytes still receives the required size.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetDetailedConnectionStatus(SteamBridgeSNSConnectionHandle connection, char* text, uint32_t capacity, uint32_t* bytes);
    // Names the connection in Steam's diagnostics.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetConnectionName(SteamBridgeSNSConnectionHandle connection, const char* name);
    // Formats an address for logs, as [ipv6]:port or a.b.c.d:port for IPv4-mapped addresses.
    // capacity must be at least SB_SNS_ADDRESS_STRING_BYTES. Needs a running session.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSAddressToString(const SteamBridgeSNSAddress* address, uint32_t withPort, char* text, uint32_t capacity);
    // Parses an IP literal: a.b.c.d or a.b.c.d:port (stored as ::ffff:a.b.c.d), a bare IPv6
    // address, [ipv6] or [ipv6]:port. *hasPort is nonzero when the text names a port; otherwise the
    // port is 0. A bare IPv6 address is always the whole address, so a port needs brackets. Host
    // names, scope IDs, spaces, IPv4 octets with leading zeros and ports above 65535 are
    // SB_INVALID_ARGUMENT, and the outputs are then zero. Needs no session.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSAddressFromString(const char* text, SteamBridgeSNSAddress* address, uint32_t* hasPort);
    // Creates two connected endpoints in one session for local testing.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSCreateSocketPair(uint32_t gameServer, SteamBridgeSNSConnectionHandle* first, SteamBridgeSNSConnectionHandle* second);

    // How the bridge created a connection; an incoming connection has its listen socket's transport.
    enum
    {
        SB_SNS_TRANSPORT_IP          = 1,
        SB_SNS_TRANSPORT_P2P         = 2,
        SB_SNS_TRANSPORT_SOCKET_PAIR = 3
    };
    // The path a connection's packets take. Only a connected connection has a known path, and the
    // path may change while it stays connected, for example from a relay to a direct path.
    enum
    {
        SB_SNS_ROUTE_UNKNOWN = 0,
        // Not relayed, including a local pipe, which has SB_SNS_CONNECTION_FLAG_LOOPBACK_BUFFERS.
        SB_SNS_ROUTE_DIRECT = 1,
        // Through a relay: Steam's relay network (SDR) or a TURN server.
        SB_SNS_ROUTE_RELAYED = 2
    };
    // Steam's k_nSteamNetworkConnectionInfoFlags_* bits of a connection.
    enum
    {
        SB_SNS_CONNECTION_FLAG_UNAUTHENTICATED  = 0x1, // Steam has no certificate for the peer: its SteamID is not authenticated.
        SB_SNS_CONNECTION_FLAG_UNENCRYPTED      = 0x2,
        SB_SNS_CONNECTION_FLAG_LOOPBACK_BUFFERS = 0x4,
        SB_SNS_CONNECTION_FLAG_FAST             = 0x8,
        SB_SNS_CONNECTION_FLAG_RELAYED          = 0x10,
        SB_SNS_CONNECTION_FLAG_DUAL_WIFI        = 0x20
    };
    // Where a connection's packets go, from Steam's SteamNetConnectionInfo_t.
    typedef struct SteamBridgeSNSRouteInfo
    {
        uint32_t transport; // SB_SNS_TRANSPORT_*.
        uint32_t route;     // SB_SNS_ROUTE_*; SB_SNS_ROUTE_UNKNOWN unless the connection is connected.
        int32_t  flags;     // SB_SNS_CONNECTION_FLAG_* bits as Steam reports them, other bits included.
        // Steam's SteamNetworkingPOPID of the relay data center, or 0 without one: direct, or a TURN
        // relay.
        uint32_t relayPOP;
        uint32_t remotePOP; // The data center of the peer, or 0 when Steam does not know it.
    } SteamBridgeSNSRouteInfo;
    // Reads the connection's current route. Poll it; Steam reports no event when the path changes.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetConnectionRouteInfo(SteamBridgeSNSConnectionHandle connection, SteamBridgeSNSRouteInfo* info);

    // The features SteamBridge_SNSGetCapabilities reports. A bit only states that the bridge and the
    // running session provide the functions; whether a route can be offered still depends on the
    // listen socket and the authentication status. Bits not listed here are reserved and clear.
    enum
    {
        SB_SNS_CAP_IP_CONNECT               = 0x1,  // SteamBridge_SNSConnectByIPAddress; the client only.
        SB_SNS_CAP_IP_LISTEN                = 0x2,  // SteamBridge_SNSCreateListenSocketIP.
        SB_SNS_CAP_IPV6                     = 0x4,  // IPv6 addresses, besides IPv4-mapped ones.
        SB_SNS_CAP_REAL_TIME_STATUS         = 0x8,  // SteamBridge_SNSGetConnectionRealTimeStatus.
        SB_SNS_CAP_FAKE_NETWORK             = 0x10, // The SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_* keys.
        SB_SNS_CAP_TRANSPORT_AUTHENTICATION = 0x20, // SteamBridge_SNSInitAuthentication and SteamBridge_SNSGetAuthenticationStatus.
        // SteamBridge_SNSCreateListenSocketP2P, and SteamBridge_SNSConnectP2P on the client.
        SB_SNS_CAP_P2P = 0x40,
        // The relay network: SteamBridge_SNSInitRelayNetworkAccess, SteamBridge_SNSGetRelayNetworkStatus
        // and SteamBridge_SNSSetRelayNetworkCallback. Needs the session's own networking utilities.
        SB_SNS_CAP_SDR = 0x80,
        // The session's half of session tickets: SteamBridge_UserGetAuthSessionTicket and
        // SteamBridge_UserCancelAuthTicket for the client, SteamBridge_ServerBeginAuthSession and
        // SteamBridge_ServerEndAuthSession for the game server.
        SB_SNS_CAP_SESSION_TICKET = 0x100,
        // Outbound lanes and per-lane status. Sending uses the session's own networking utilities.
        SB_SNS_CAP_LANES = 0x200
    };
    // Writes the SB_SNS_CAP_* bits of the session gameServer selects. SB_UNAVAILABLE, with
    // *capabilities zero: the session is not running or Steam has no SteamNetworkingSockets for it.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetCapabilities(uint32_t gameServer, uint64_t* capabilities);

    // Values of Steam's ESteamNetworkingAvailability. Negative values report a problem.
    enum
    {
        SB_SNS_AVAILABILITY_CANNOT_TRY  = -102,
        SB_SNS_AVAILABILITY_FAILED      = -101,
        SB_SNS_AVAILABILITY_PREVIOUSLY  = -100,
        SB_SNS_AVAILABILITY_RETRYING    = -10,
        SB_SNS_AVAILABILITY_UNKNOWN     = 0,
        SB_SNS_AVAILABILITY_NEVER_TRIED = 1,
        SB_SNS_AVAILABILITY_WAITING     = 2,
        SB_SNS_AVAILABILITY_ATTEMPTING  = 3,
        SB_SNS_AVAILABILITY_CURRENT     = 100
    };
    // The size of SteamBridgeSNSAuthenticationStatus::debug, as of Steam's m_debugMsg.
    enum
    {
        SB_SNS_AUTHENTICATION_DEBUG_BYTES = 256
    };
    // A copy of Steam's SteamNetAuthenticationStatus_t.
    typedef struct SteamBridgeSNSAuthenticationStatus
    {
        int32_t availability;                             // An SB_SNS_AVAILABILITY_* value.
        char    debug[SB_SNS_AUTHENTICATION_DEBUG_BYTES]; // Steam's English diagnostics, NUL-terminated.
    } SteamBridgeSNSAuthenticationStatus;
    // Transport authentication: the certificates the session needs for authenticated, encrypted
    // connections. It authenticates the transport, not the player, and does not replace the game's
    // ticket authentication. Init starts acquiring them, or retries after a failure; Steam does not
    // retry by itself. Both functions write the session's current status: SB_OK while Steam reports
    // no problem (SB_SNS_AVAILABILITY_CURRENT means ready), SB_FAILED for a negative availability.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSInitAuthentication(uint32_t gameServer, SteamBridgeSNSAuthenticationStatus* status);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetAuthenticationStatus(uint32_t gameServer, SteamBridgeSNSAuthenticationStatus* status);

    // The size of SteamBridgeSNSRelayNetworkStatus::debug, as of Steam's m_debugMsg.
    enum
    {
        SB_SNS_RELAY_DEBUG_BYTES = 256
    };
    // A copy of Steam's SteamRelayNetworkStatus_t. The availabilities are SB_SNS_AVAILABILITY_*
    // values; the relay network is ready when availability is SB_SNS_AVAILABILITY_CURRENT.
    typedef struct SteamBridgeSNSRelayNetworkStatus
    {
        int32_t  availability;
        int32_t  networkConfig;                   // Fetching the network configuration, a prerequisite.
        int32_t  anyRelay;                        // Reaching any relay.
        uint32_t pingMeasurementInProgress;       // Nonzero while ping measurement runs or waits to.
        char     debug[SB_SNS_RELAY_DEBUG_BYTES]; // Steam's English diagnostics, NUL-terminated.
    } SteamBridgeSNSRelayNetworkStatus;
    typedef struct SteamBridgeSNSRelayNetworkEvent
    {
        uint32_t                         gameServer;
        SteamBridgeSNSRelayNetworkStatus status;
    } SteamBridgeSNSRelayNetworkEvent;
    typedef void(STEAMBRIDGE_CALL* SteamBridgeSNSRelayNetworkCallback)(void* user, const SteamBridgeSNSRelayNetworkEvent* event);
    // Access to Steam's relay network (SDR), which P2P connections use. Steam keeps one relay
    // network status for the process; a session reads it through its own networking utilities.
    // Init starts acquiring access, or retries after a failure; using P2P also starts it. Both
    // functions write the current status: SB_OK while Steam reports no problem, SB_FAILED for a
    // negative availability. These three functions return SB_UNAVAILABLE when the session is not
    // running or Steam gave it no networking utilities.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSInitRelayNetworkAccess(uint32_t gameServer, SteamBridgeSNSRelayNetworkStatus* status);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSGetRelayNetworkStatus(uint32_t gameServer, SteamBridgeSNSRelayNetworkStatus* status);
    // Reports every change of the relay network status (SteamRelayNetworkStatus_t) during the
    // session's SteamBridge_HostRunCallbacks or SteamBridge_ServerRunCallbacks. Events are borrowed
    // during the call. NULL stops delivery; a session restart clears the callback.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_SNSSetRelayNetworkCallback(uint32_t gameServer, SteamBridgeSNSRelayNetworkCallback callback, void* user);

    // Server browsing (ISteamMatchmakingServers), host mode with an initialized client. IPv4
    // addresses and ports are in host byte order, as Steam reports them. A list request or a
    // server query answers through its callback, synchronously during SteamBridge_HostRunCallbacks;
    // Steam may also answer before the call that started it returns. Shutting the client down
    // releases the remaining requests and queries and invalidates their handles.
    typedef struct SteamBridgeServerList* SteamBridgeServerListHandle;
    enum
    {
        SB_SERVER_LIST_INTERNET  = 0,
        SB_SERVER_LIST_LAN       = 1,
        SB_SERVER_LIST_FRIENDS   = 2,
        SB_SERVER_LIST_FAVORITES = 3,
        SB_SERVER_LIST_HISTORY   = 4,
        SB_SERVER_LIST_SPECTATOR = 5
    };
    enum
    {
        SB_SERVERS_LIST_RESPONDED   = 1,
        SB_SERVERS_LIST_FAILED      = 2,
        SB_SERVERS_LIST_COMPLETE    = 3,
        SB_SERVERS_PING_RESPONDED   = 4,
        SB_SERVERS_PING_FAILED      = 5,
        SB_SERVERS_PLAYER           = 6,
        SB_SERVERS_PLAYERS_FAILED   = 7,
        SB_SERVERS_PLAYERS_COMPLETE = 8
    };
    // The string sizes of Steam's gameserveritem_t, and the player name capacity.
    enum
    {
        SB_SERVER_NAME_BYTES        = 64,
        SB_SERVER_GAME_DIR_BYTES    = 32,
        SB_SERVER_MAP_BYTES         = 32,
        SB_SERVER_DESCRIPTION_BYTES = 64,
        SB_SERVER_TAGS_BYTES        = 128,
        SB_SERVER_PLAYER_BYTES      = 128
    };
    // A copy of Steam's gameserveritem_t. players includes bots; timeLastPlayed is the Unix time
    // of the last visit for favorite and history servers.
    typedef struct SteamBridgeServerItem
    {
        uint32_t ip;
        uint16_t queryPort;
        uint16_t connectionPort;
        int32_t  ping;
        uint32_t hadSuccessfulResponse;
        uint32_t doNotRefresh;
        uint32_t appID;
        int32_t  players;
        int32_t  maxPlayers;
        int32_t  botPlayers;
        uint32_t password;
        uint32_t secure;
        uint32_t timeLastPlayed;
        int32_t  serverVersion;
        uint64_t steamID;
        char     name[SB_SERVER_NAME_BYTES];
        char     gameDir[SB_SERVER_GAME_DIR_BYTES];
        char     map[SB_SERVER_MAP_BYTES];
        char     description[SB_SERVER_DESCRIPTION_BYTES];
        char     tags[SB_SERVER_TAGS_BYTES];
    } SteamBridgeServerItem;
    // kind is an SB_SERVERS_* value. List events set request and index, and SB_SERVERS_LIST_COMPLETE
    // sets response (EMatchMakingServerResponse). Server query events set query; SB_SERVERS_PING_RESPONDED
    // sets server, and SB_SERVERS_PLAYER sets player, score and seconds (time on the server).
    typedef struct SteamBridgeServersEvent
    {
        uint32_t                    kind;
        SteamBridgeServerListHandle request;
        uint32_t                    query;
        int32_t                     index;
        int32_t                     response;
        int32_t                     score;
        float                       seconds;
        char                        player[SB_SERVER_PLAYER_BYTES];
        SteamBridgeServerItem       server;
    } SteamBridgeServersEvent;
    typedef void(STEAMBRIDGE_CALL* SteamBridgeServersCallback)(void*, const SteamBridgeServersEvent*);
    // A MatchMakingKeyValuePair_t filter; the strings are copied, truncated to 255 bytes.
    typedef struct SteamBridgeServerFilter
    {
        const char* key;
        const char* value;
    } SteamBridgeServerFilter;

    // kind is an SB_SERVER_LIST_* value; LAN lists ignore filters. The request answers until it is released.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServersRequestList(int32_t kind, uint32_t appID, const SteamBridgeServerFilter* filters, uint32_t filterCount, SteamBridgeServersCallback callback, void* user, SteamBridgeServerListHandle* request);
    // Stops the request's events at once. Called from a callback, Steam releases it after the dispatcher returns.
    STEAMBRIDGE_API void STEAMBRIDGE_CALL SteamBridge_ServersReleaseRequest(SteamBridgeServerListHandle request);
    // SB_FAILED: Steam has no server at index.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServersGetDetails(SteamBridgeServerListHandle request, int32_t index, SteamBridgeServerItem* server);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServersCancelQuery(SteamBridgeServerListHandle request);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServersRefreshQuery(SteamBridgeServerListHandle request);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServersRefreshServer(SteamBridgeServerListHandle request, int32_t index);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServersIsRefreshing(SteamBridgeServerListHandle request, uint32_t* refreshing);
    // Server queries. *query identifies the query in its events and is never zero. A ping ends with
    // SB_SERVERS_PING_RESPONDED or SB_SERVERS_PING_FAILED, a player query with
    // SB_SERVERS_PLAYERS_COMPLETE or SB_SERVERS_PLAYERS_FAILED after its SB_SERVERS_PLAYER events.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServersPing(uint32_t ip, uint16_t port, SteamBridgeServersCallback callback, void* user, uint32_t* query);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_ServersPlayerDetails(uint32_t ip, uint16_t port, SteamBridgeServersCallback callback, void* user, uint32_t* query);
    // Stops the query's events at once; ignores a query that has ended. Called from a callback,
    // Steam cancels it after the dispatcher returns.
    STEAMBRIDGE_API void STEAMBRIDGE_CALL SteamBridge_ServersCancelServerQuery(uint32_t query);

    // Favorite and history servers (ISteamMatchmaking). flags are Steam k_unFavoriteFlag* values;
    // lastPlayed is a Unix time.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_MatchmakingGetFavoriteCount(uint32_t* count);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_MatchmakingAddFavorite(uint32_t appID, uint32_t ip, uint16_t connectionPort, uint16_t queryPort, uint32_t flags, uint32_t lastPlayed);
    // SB_FAILED: no such entry.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_MatchmakingRemoveFavorite(uint32_t appID, uint32_t ip, uint16_t connectionPort, uint16_t queryPort, uint32_t flags);
    enum
    {
        SB_MATCHMAKING_FAVORITES_CHANGED = 1,
        SB_MATCHMAKING_PERSONA_CHANGE    = 2
    };
    // The favorites fields copy FavoritesListChanged_t (an ip of zero means the whole list changed);
    // steamID and changeFlags (EPersonaChange) copy PersonaStateChange_t.
    typedef struct SteamBridgeMatchmakingEvent
    {
        uint32_t kind;
        uint32_t ip;
        uint32_t queryPort;
        uint32_t connectionPort;
        uint32_t appID;
        uint32_t flags;
        uint32_t add;
        uint32_t accountID;
        uint64_t steamID;
        int32_t  changeFlags;
    } SteamBridgeMatchmakingEvent;
    typedef void(STEAMBRIDGE_CALL* SteamBridgeMatchmakingCallback)(void*, const SteamBridgeMatchmakingEvent*);
    // A separate slot from the client callback, so another module of the host can own it; events
    // arrive synchronously during SteamBridge_HostRunCallbacks.
    STEAMBRIDGE_API void STEAMBRIDGE_CALL SteamBridge_HostSetMatchmakingCallback(SteamBridgeMatchmakingCallback callback, void* user);

    // Friends (ISteamFriends) and VAC status. gameID is Steam's CGameID.
    typedef struct SteamBridgeFriendGame
    {
        uint64_t gameID;
        uint32_t ip;
        uint16_t gamePort;
        uint16_t queryPort;
        uint64_t lobbySteamID;
    } SteamBridgeFriendGame;
    // Copies the friend's persona name, truncated and NUL-terminated.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_FriendsGetPersonaName(uint64_t steamID, char* name, uint32_t capacity);
    // SB_FAILED: the friend is not in a game.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_FriendsGetGamePlayed(uint64_t steamID, SteamBridgeFriendGame* game);
    // Relationship values are Steam's EFriendRelationship.
    enum
    {
        SB_FRIEND_RELATIONSHIP_NONE              = 0,
        SB_FRIEND_RELATIONSHIP_BLOCKED           = 1,
        SB_FRIEND_RELATIONSHIP_REQUEST_RECIPIENT = 2,
        SB_FRIEND_RELATIONSHIP_FRIEND            = 3,
        SB_FRIEND_RELATIONSHIP_REQUEST_INITIATOR = 4,
        SB_FRIEND_RELATIONSHIP_IGNORED           = 5,
        SB_FRIEND_RELATIONSHIP_IGNORED_FRIEND    = 6
    };
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_FriendsGetRelationship(uint64_t steamID, int32_t* relationship);
    // Avatar sizes: 32x32, 64x64 and 184x184 pixels.
    enum
    {
        SB_AVATAR_SMALL  = 1,
        SB_AVATAR_MEDIUM = 2,
        SB_AVATAR_LARGE  = 3
    };
    // An image handle of Steam (ISteamUtils), such as an avatar.
    typedef int32_t SteamBridgeImageId;
    enum
    {
        SB_IMAGE_NONE    = 0, // the user has no avatar
        SB_IMAGE_LOADING = -1 // Steam is still loading the avatar; ask again later
    };
    // The image of the user's avatar, as Steam returns it. Read it with SteamBridge_UtilsGetImageSize and
    // SteamBridge_UtilsGetImageRGBA.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_FriendsGetAvatar(uint64_t steamID, uint32_t size, SteamBridgeImageId* image);
    // Asks Steam to download the user's persona name and, unless requireNameOnly, avatar. pending is
    // nonzero while Steam downloads them; SB_MATCHMAKING_PERSONA_CHANGE reports the arrival.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_FriendsRequestUserInformation(uint64_t steamID, uint32_t requireNameOnly, uint32_t* pending);

    // Images (ISteamUtils). SB_FAILED: no such image, or rgba holds less than 4 * width * height bytes.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_UtilsGetImageSize(SteamBridgeImageId image, uint32_t* width, uint32_t* height);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_UtilsGetImageRGBA(SteamBridgeImageId image, uint8_t* rgba, uint32_t capacity);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_AppsIsVACBanned(uint32_t* banned);

    // HTML Surface (ISteamHTMLSurface 005), host client only. A context owns the browsers created
    // through it and receives their events; contexts share Steam's cookie store. Call these functions
    // and receive the callbacks on the thread that calls SteamBridge_HostRunCallbacks. Event pointers,
    // the strings (each of which may be NULL) and the full BGRA frame included, are borrowed for the
    // duration of the callback. A function that takes a browser returns SB_INVALID_ARGUMENT when the
    // context does not own it, which includes a handle that SB_HTML_EVENT_RESTARTED replaced and any
    // call while the host shuts down; otherwise it forwards the call to Steam and returns SB_OK.
    typedef struct SteamBridgeHTMLContext SteamBridgeHTMLContext;
    typedef uint32_t                      SteamBridgeHTMLBrowser;
    typedef uint64_t                      SteamBridgeHTMLRequest;
    // Values of Steamworks ISteamHTMLSurface::EHTMLMouseButton.
    enum
    {
        SB_HTML_MOUSE_LEFT   = 0,
        SB_HTML_MOUSE_RIGHT  = 1,
        SB_HTML_MOUSE_MIDDLE = 2
    };
    // Bits of Steamworks ISteamHTMLSurface::EHTMLKeyModifiers.
    enum
    {
        SB_HTML_MODIFIER_ALT   = 1,
        SB_HTML_MODIFIER_CTRL  = 2,
        SB_HTML_MODIFIER_SHIFT = 4
    };
    // SteamBridgeHTMLEvent kinds and the fields each one sets besides size, kind and browser. Fields
    // a kind does not name are zero.
    enum
    {
        SB_HTML_EVENT_READY             = 1,  // request; browser is zero when Steam created no browser.
        SB_HTML_EVENT_PAINT             = 2,  // paint (HTML_NeedsPaint_t).
        SB_HTML_EVENT_START_REQUEST     = 3,  // url, target, postData, redirect; answer with SteamBridge_HTMLAllowStartRequest.
        SB_HTML_EVENT_CLOSE             = 4,  // The page asked to close the browser.
        SB_HTML_EVENT_URL_CHANGED       = 5,  // url, postData, redirect, title, newNavigation.
        SB_HTML_EVENT_FINISHED          = 6,  // url, title.
        SB_HTML_EVENT_NEW_TAB           = 7,  // url.
        SB_HTML_EVENT_TITLE             = 8,  // title.
        SB_HTML_EVENT_HISTORY           = 9,  // canGoBack, canGoForward.
        SB_HTML_EVENT_HORIZONTAL_SCROLL = 10, // scroll.
        SB_HTML_EVENT_VERTICAL_SCROLL   = 11, // scroll.
        SB_HTML_EVENT_LINK              = 12, // url, x, y, input, liveLink; answers SteamBridge_HTMLGetLinkAtPosition.
        SB_HTML_EVENT_JS_ALERT          = 13, // text; answer with SteamBridge_HTMLJSDialogResponse.
        SB_HTML_EVENT_JS_CONFIRM        = 14, // text; answer with SteamBridge_HTMLJSDialogResponse.
        SB_HTML_EVENT_FILE_DIALOG       = 15, // title, initialFile; answer with SteamBridge_HTMLFileLoadDialogResponse.
        SB_HTML_EVENT_NEW_WINDOW        = 16, // url, x, y, width, height.
        SB_HTML_EVENT_CURSOR            = 17, // cursor, a Steamworks EHTMLMouseCursor.
        SB_HTML_EVENT_STATUS            = 18, // text.
        SB_HTML_EVENT_SHOW_TOOLTIP      = 19, // text.
        SB_HTML_EVENT_UPDATE_TOOLTIP    = 20, // text.
        SB_HTML_EVENT_HIDE_TOOLTIP      = 21,
        SB_HTML_EVENT_RESTARTED         = 22 // oldBrowser; browser replaces it in every later call.
    };
    // A copy of Steam's HTML_NeedsPaint_t. bgra holds width * height pixels of 4 bytes; the update
    // rectangle names the part that changed.
    typedef struct SteamBridgeHTMLPaint
    {
        const uint8_t* bgra;
        uint32_t       width;
        uint32_t       height;
        uint32_t       updateX;
        uint32_t       updateY;
        uint32_t       updateWidth;
        uint32_t       updateHeight;
        uint32_t       scrollX;
        uint32_t       scrollY;
        float          pageScale;
        uint32_t       pageSerial; // Increases with each page load, so frames of an earlier page can be dropped.
    } SteamBridgeHTMLPaint;
    // A copy of Steam's HTML_HorizontalScroll_t or HTML_VerticalScroll_t.
    typedef struct SteamBridgeHTMLScroll
    {
        uint32_t maximum;
        uint32_t current;
        float    pageScale;
        uint32_t visible;
        uint32_t pageSize;
    } SteamBridgeHTMLScroll;
    // The layout follows the pointer width, so it differs between x86 and x64. size is
    // sizeof(SteamBridgeHTMLEvent) of the bridge that sent the event; fields may only be appended.
    typedef struct SteamBridgeHTMLEvent
    {
        uint32_t               size;
        uint32_t               kind; // SB_HTML_EVENT_*.
        SteamBridgeHTMLBrowser browser;
        SteamBridgeHTMLBrowser oldBrowser;
        SteamBridgeHTMLRequest request;
        SteamBridgeHTMLPaint   paint;
        SteamBridgeHTMLScroll  scroll;
        const char*            url;
        const char*            target;
        const char*            postData;
        const char*            title;
        const char*            text;
        const char*            initialFile;
        uint32_t               redirect;
        uint32_t               newNavigation;
        uint32_t               canGoBack;
        uint32_t               canGoForward;
        uint32_t               x;
        uint32_t               y;
        uint32_t               width;
        uint32_t               height;
        uint32_t               input;
        uint32_t               liveLink;
        uint32_t               cursor;
    } SteamBridgeHTMLEvent;
    typedef void(STEAMBRIDGE_CALL* SteamBridgeHTMLCallback)(void* user, const SteamBridgeHTMLEvent* event);
    // Creates a context; the first one initializes the HTML Surface. *output is cleared on failure.
    // SB_INVALID_ARGUMENT: output or callback is NULL; SB_UNAVAILABLE: the host client is not active
    // or shutting down, or the runtime lacks the interface or a callback export; SB_FAILED: Steam
    // refused to initialize the HTML Surface.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLCreateContext(SteamBridgeHTMLCallback callback, void* user, SteamBridgeHTMLContext** output);
    // Removes the context's browsers and cancels its pending creations; the context is invalid at
    // once, also when destroyed from its own callback. The last context shuts the HTML Surface down
    // after the dispatch returns and the cancelled creations are answered. NULL is ignored.
    STEAMBRIDGE_API void STEAMBRIDGE_CALL SteamBridge_HTMLDestroyContext(SteamBridgeHTMLContext* context);
    // Asks Steam for a browser; SB_HTML_EVENT_READY with the same *request reports it. userAgent and
    // userCSS may be NULL. *request is cleared on failure. SB_INVALID_ARGUMENT: request is NULL or the
    // context is invalid; SB_FAILED: Steam did not start the creation.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLCreateBrowser(SteamBridgeHTMLContext* context, const char* userAgent, const char* userCSS, SteamBridgeHTMLRequest* request);
    // Cancels a creation that has not reported SB_HTML_EVENT_READY; the event never arrives and the
    // browser Steam creates is removed. SB_INVALID_ARGUMENT: the context has no such pending request.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLCancelCreateBrowser(SteamBridgeHTMLContext* context, SteamBridgeHTMLRequest request);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLRemoveBrowser(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser);
    // Sets a cookie in the shared store. host, name and value are required; a NULL path is "/".
    // expires is an RTime32; secure and httpOnly are booleans.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLSetCookie(SteamBridgeHTMLContext* context, const char* host, const char* name, const char* value, const char* path, uint32_t expires, uint32_t secure, uint32_t httpOnly);
    // url is required; postData may be NULL.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLLoadURL(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, const char* url, const char* postData);
    // width must not be zero.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLSetSize(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t width, uint32_t height);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLStopLoad(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLReload(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLGoBack(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLGoForward(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser);
    // Adds a header to the browser's later requests. name is required; value may be NULL.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLAddHeader(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, const char* name, const char* value);
    // script is required.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLExecuteJavascript(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, const char* script);
    // Input. Positions are pixels of the browser's surface, button is an SB_HTML_MOUSE_* value, a wheel
    // delta is pixels and modifiers combine SB_HTML_MODIFIER_* bits; any other button or modifier bit
    // is SB_INVALID_ARGUMENT. key is the operating system's virtual key code and character a Unicode
    // code point; a nonzero systemKey keeps the key from also arriving as a typed character.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLMouseMove(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, int32_t x, int32_t y);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLMouseDown(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t button);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLMouseUp(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t button);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLMouseDoubleClick(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t button);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLMouseWheel(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, int32_t pixels);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLKeyDown(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t key, uint32_t modifiers, uint32_t systemKey);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLKeyUp(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t key, uint32_t modifiers);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLKeyChar(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t character, uint32_t modifiers);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLSetKeyFocus(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t focused);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLSetHorizontalScroll(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t scroll);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLSetVerticalScroll(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t scroll);
    // Zooms the page around x, y (0, 0 when it does not matter); 1.2 is 120%. scale must be finite.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLSetPageScaleFactor(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, float scale, int32_t x, int32_t y);
    // A nonzero background treats the page as a background tab: it is throttled and its audio and
    // video pause.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLSetBackgroundMode(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t background);
    // SB_HTML_EVENT_LINK reports the link.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLGetLinkAtPosition(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, int32_t x, int32_t y);
    // Answers to SB_HTML_EVENT_START_REQUEST, SB_HTML_EVENT_JS_ALERT / SB_HTML_EVENT_JS_CONFIRM and
    // SB_HTML_EVENT_FILE_DIALOG. files is a NULL-terminated list of paths, or NULL to cancel.
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLAllowStartRequest(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t allow);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLJSDialogResponse(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t accepted);
    STEAMBRIDGE_API SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLFileLoadDialogResponse(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, const char** files);
#ifdef __cplusplus
}
#endif
