# SteamAPIBridge

C ABI bridge to the Steamworks API for Windows (MSVC x86/x64) and Linux (x86/x64).
It has two modes:

* **Plugin mode** (MetaHookSv consumers): plugins link `SteamAPIBridge.lib`; the game
  supplies and initializes its own `steam_api.dll`. The bridge only uses the runtime
  that is already loaded and never initializes or shuts Steam down.
* **Host mode** (a game engine without its own Steam session): the host asks the bridge
  to load the runtime and own SteamAPI/SteamGameServer initialization, callback pumping
  and shutdown, through the `SteamBridge_Host*`, `SteamBridge_User*`,
  `SteamBridge_Voice*` and `SteamBridge_Server*` functions.

In both modes the bridge resolves the runtime dynamically and does not link
`steam_api.lib`.

## Runtime contract

The C interface is `include/SteamAPIBridge.h`. It exposes status codes, opaque
consumer contexts, function callbacks and plain event structures. No Steam interface
pointer, STL object or allocation ownership crosses the ABI. `SB_OK` is zero; failed
create or query operations clear their outputs.

### Plugin mode

The runtime is the loaded `steam_api.dll` (Windows x86), `steam_api64.dll` (Windows
x64) or `libsteam_api.so` (Linux). Contexts expose SteamID, screenshot and HTTP
operations.

* Modern runtimes: dynamically request User023, Screenshots003 and HTTP003 using
  `SteamInternal_FindOrCreateUserInterface`.
* GoldSrc 8684 runtime (Windows x86 only): use its **SteamClient012 Windows ABI** with
  the existing user/pipe to request the same versions. User016 and Screenshots001 are
  supported fallbacks. Private declarations record their historical Valve SDK provenance.
* HTTP always requires HTTP003. Older HTTP002 revisions have incompatible method
  availability despite sharing a version string; the bridge does not silently
  omit cookies or certificate verification settings.

Create one context per consumer or HTTP client. Requests, cookies and subscriptions
are owned by their context. Destroy requests before their cookies, and destroy
contexts before the host shuts Steam down or unloads the consumer. A context is
bound to its first available module/user/pipe session; create a new context for a
new game session. Interface objects are resolved on each operation, not cached
across sessions. An unavailable initial runtime may be retried on the same context.

In plugin mode the game alone runs `SteamAPI_Init`, `SteamAPI_RunCallbacks` and
`SteamAPI_Shutdown`. Callbacks execute synchronously on the host callback thread,
outside bridge locks. Event pointers are borrowed during the call. Callbacks may
unsubscribe, release a request or destroy their context; native callback objects are
retired until dispatch has returned. Do not destroy a context concurrently with calls
using that context. Application callbacks must not throw across the C ABI.

Screenshot completion results retain Steam's numeric EResult values. HTTP events
distinguish headers, data and completion. Headers/data are ordinary Steam callbacks
filtered by request handle; completion is a call result dispatched at most once.
Request/response buffers belong to the caller. Read response data before releasing
the request. No successful interface lookup certifies game-engine compatibility.

### Host mode

`SteamBridge_HostInit(runtimePath, initializeClient)` loads `runtimePath`, or the
platform runtime from the bridge's own directory when it is `NULL`. Host mode requires
a modern runtime exporting `SteamAPI_InitFlat`, `SteamInternal_GameServer_Init_V2` and
the `SteamInternal_FindOrCreate*Interface` accessors; Steamworks SDK v1.65 is pinned.
A missing runtime or export returns `SB_UNAVAILABLE`, and a failed client initialization
(`SteamAPI_InitFlat`: Steam not running, application not owned) returns `SB_FAILED`;
both leave the runtime unloaded. A dedicated server passes `initializeClient = 0` and
only uses the game server functions.

* Client: game connection tickets (`InitiateGameConnection_DEPRECATED`), session tickets
  (`GetAuthSessionTicket`, `CancelAuthTicket`), SteamID, persona name, app subscription,
  current game language, low violence, launch command line and voice (User023, Friends018,
  Apps009). Missing interfaces make the corresponding calls return `SB_UNAVAILABLE`.
* Game server (`SteamBridge_ServerInit`): GameServer015 logon, server rules and
  heartbeats, ticket authentication (`SendUserConnectAndAuthenticate_DEPRECATED`),
  authentication sessions (`BeginAuthSession`, `EndAuthSession`), bots and shared-socket
  master server packets. The interface version list matches
  `SteamGameServer_InitEx`.
* FakeIP: fake UDP ports (`CreateFakeUDPPort`, SteamNetworkingSockets013) on the client or
  the game server session, the game server's FakeIP request (`BeginAsyncRequestFakeIP`,
  `GetFakeIP`), FakeIP address checks and SteamNetworkingSockets diagnostics
  (SteamNetworkingUtils004: the client's, or the game server's without a client). Ports
  are bridge handles; a session's shutdown destroys the ports it still holds. Received
  datagrams are copied out and released inside the bridge; one that does not fit, or does
  not come from an IP address, is dropped and described.
* Legacy P2P packets (client, SteamNetworking006, which Steam deprecated): send, receive per
  channel, accepting and closing sessions, for games whose released versions speak nothing
  else. It does not reach FakeIPs or SteamNetworkingSockets, and can be used beside them.
  A received packet that does not fit is dropped and described.
* Server browsing prefers `SteamMatchMakingServers003` and requests `SteamMatchMakingServers002`
  if the first lookup fails. Both support Internet, LAN, friends, favorites, history and
  spectator lists with key/value filters, server details, refresh and cancellation, and
  ping and player queries. The fallback still requires the modern host exports above.
  If neither interface is available, list and query creation return `SB_UNAVAILABLE`.
  Lists use bridge handles and queries use bridge numbers. The bridge copies server
  details and ping responses using the selected interface's record layout. Releasing a
  request or cancelling a query from a callback stops further answers immediately.
  The native operation runs after the dispatcher returns. Client shutdown releases
  and cancels the rest. Favorites and history (MatchMaking009): count,
  add and remove. Friends018: a user's persona name, game, relationship and avatar image handles,
  and requests to download a user's name and avatar;
  Utils011: the size and RGBA pixels of those images; Apps009: VAC ban status.
* Events: ClientGameServerDeny, GameServerChangeRequested, GameOverlayActivated,
  NewUrlLaunchParameters, GameRichPresenceJoinRequested, GetAuthSessionTicketResponse,
  P2PSessionRequest and P2PSessionConnectFail
  reach the client callback during `SteamBridge_HostRunCallbacks`, and FavoritesListChanged
  and PersonaStateChange the separate matchmaking callback; SteamServersConnected,
  SteamServerConnectFailure, GSPolicyResponse, GSClientApprove/Deny/Kick,
  SteamNetworkingFakeIPResult and ValidateAuthTicketResponse reach the server callback during
  `SteamBridge_ServerRunCallbacks`. Fields are copied out of
  Steam's payloads; IP addresses and ports pass through unchanged.
* Crash reporting: `SteamBridge_HostUseBreakpadCrashHandler` installs Steam's Breakpad
  handler (`SteamAPI_UseBreakpadCrashHandler`) once per process, before
  `SteamBridge_HostInit`. The handler lives in the runtime, so the bridge keeps that
  runtime loaded for the rest of the process; later host sessions still load and unload
  their own reference, and a host can unload the bridge after the call.
  `SteamBridge_HostSetBreakpadAppID` sets the reported application ID on the runtime that
  is already loaded and never loads one.

Host functions are not thread-safe; call them from the host's main thread. FakeIP port
send, receive and cleanup may run on any thread while the port exists, as may legacy P2P
send and receive while the client session exists (one receiver per channel), and the networking
diagnostics callback may run on any thread. Replacing or removing the diagnostics callback,
and the shutdown that ends its session, wait until it no longer runs; the consumer may then
unload it. Registering one keeps the bridge itself loaded for the rest of the process. The
diagnostics callback must not call Steam or the bridge, and the caller must not hold a lock
that callback takes. The client, matchmaking and server callbacks stay registered across
`SteamBridge_HostShutdown`; clear them before unloading the module they live in. These callbacks
may call `SteamBridge_HostShutdown` or `SteamBridge_ServerShutdown`; the shutdown runs
after the native dispatcher returns. `SteamBridge_HostShutdown` shuts down an active
game server first. Plugin contexts may use the runtime that host mode loaded; destroy
them before `SteamBridge_HostShutdown`.

### Session tickets

Session tickets authenticate a player to a game server by SteamID. They serve routes where
the IPv4-bound ticket of `UserInitiateGameConnection` cannot be used, such as IPv6 or
SteamNetworkingSockets connections without a real peer address; IPv4 keeps the legacy
ticket.

* `UserGetAuthSessionTicket(serverSteamID, ...)` binds every ticket to the game server's
  SteamID (`SteamNetworkingIdentity`); an invalid SteamID is `SB_INVALID_ARGUMENT`, so the
  bridge never issues a ticket another server could use. Start with a buffer of
  `SB_AUTH_TICKET_BYTES`, the size Steam's documentation suggests; Steam cannot report the
  size a ticket needs, and a larger buffer is accepted. A failure clears the outputs it was
  given. The ticket gets a bridge handle that is never reused, not even after a restart,
  because Steam's native handles may restart with the client session.
* `SB_CLIENT_AUTH_TICKET_RESPONSE` reports `GetAuthSessionTicketResponse_t` for a ticket the
  client has not cancelled, with its handle and the Steam `EResult`; a response for a
  cancelled ticket is dropped.
* `UserCancelAuthTicket` cancels a ticket once; cancelling it again, also after the client
  session shut down, is harmless. Client shutdown cancels the tickets still held.
* `ServerBeginAuthSession` writes Steam's `EBeginAuthSessionResult` to `*result`
  (`SB_AUTH_SESSION_NOT_ASKED` when Steam was not called) and returns `SB_OK` only for
  `k_EBeginAuthSessionResultOK`, which opens a session. A rejected ticket for a player whose
  session is open, such as a duplicate, leaves that session open.
* `SB_SERVER_AUTH_SESSION_RESPONSE` copies `ValidateAuthTicketResponse_t` (SteamID, owner
  SteamID and `EAuthSessionResponse`) while the player's session is open. Steam answers
  once a ticket is verified and again whenever the verdict changes, for example a VAC ban
  or a cancelled ticket.
* `ServerEndAuthSession` ends an open session once; ending one that is not open is harmless.
  Game server shutdown ends the sessions still open. Steam's responses name the player, not
  the session, so the bridge drops the responses for an ended session that reach the next
  `ServerRunCallbacks`. Until that call returns, `ServerBeginAuthSession` for the same player
  fails with `SB_AUTH_SESSION_NOT_ASKED`; begin again after it. A response that Steam sends
  even later, after the player began again, cannot be told apart from the new session's.

A host should use them in this order:

1. Client: take a new ticket for each connection attempt, bound to a server SteamID from a
   source the client trusts, never from what the server says about itself, such as its
   challenge reply: a malicious server could name another server's SteamID and pass the
   ticket on to that server. End the attempt when the challenge names a different SteamID.
   Without a trusted SteamID do not use a session ticket, because the bridge cannot bind one
   to an address. Send the ticket with the connect request without waiting for
   `SB_CLIENT_AUTH_TICKET_RESPONSE`. A failed response ends the attempt without falling back
   to a weaker authentication. Cancel the ticket when the attempt ends, the connection
   closes or the client falls back to another route.
2. Server: call `ServerBeginAuthSession` with the SteamID of the connect request. Only
   Steam's verdict proves that SteamID, its ownership and its bans. On a
   SteamNetworkingSockets connection, `SNSGetConnectionRouteInfo` tells whether Steam
   authenticated `peerSteamID`: without `SB_SNS_CONNECTION_FLAG_UNAUTHENTICATED`, Steam holds
   a certificate for that SteamID, so refuse a connect request that names another SteamID.
   With the flag set, `peerSteamID` is only what the peer claims and proves nothing. On
   `k_EBeginAuthSessionResultDuplicateRequest`, keep the player who holds the session and
   refuse the new connection: a duplicate only means that the SteamID has a session, and
   ending that session for it would let anyone who knows a player's SteamID disconnect the
   player. A player who really reconnects gets in after the old connection times out and its
   session ends.
3. A successful begin does not admit the player. Let the player enter the game only after
   `SB_SERVER_AUTH_SESSION_RESPONSE` reports `k_EAuthSessionResponseOK`, and time out
   otherwise. A later response other than OK removes the player. Check bans against both
   `steamID` and `ownerSteamID`.
4. End the session when the player leaves. Players authenticated with the legacy ticket
   still leave through `ServerSendUserDisconnect`, so record which kind each player used.

### SteamNetworkingSockets IP and P2P transport

Call the `SteamBridge_SNS*` functions on the host main thread. The functions that create
a listen socket, connection or poll group, and the functions that set a callback, take
`gameServer = 0` for the initialized client session or `1` for the game server. Every
other function takes a handle (`SteamBridgeSNSConnectionHandle`,
`SteamBridgeSNSListenSocketHandle`, `SteamBridgeSNSPollGroupHandle`) or a
`SteamBridgeSNSLease` and finds the session from it. Handles are unique across both
sessions and every handle kind, and are never reused. Zero is an invalid handle. Each
session owns its listen sockets, connections, poll groups and callback subscription.
`SNSConnectByIPAddress` and `SNSConnectP2P` require the client session. Both sessions can
create IP and P2P listen sockets and in-process socket pairs. Addresses contain 16 IPv6
bytes and a host-order port. Encode IPv4 as `::ffff:a.b.c.d`.

Install `SNSSetCallback` before opening a listen socket. The corresponding
`SteamBridge_HostRunCallbacks` or `SteamBridge_ServerRunCallbacks` delivers a borrowed
state snapshot synchronously. Copy it to retain it. The incoming Connecting event
contains the connection to accept and the listen socket it arrived on. Incoming
connections without a subscriber are closed. Use `SNSSetConnectionPollGroup` to receive
a group of connections together, or pass group zero to detach a connection. The group
must belong to the connection's session.

P2P connections address a session by SteamID and a virtual port, 0 to
`SB_SNS_MAX_VIRTUAL_PORT`, instead of an IP address; Steam suggests port 0 for a single
listen socket. `SNSCreateListenSocketP2P` listens on a virtual port of the session's own
SteamID, and `SNSConnectP2P` connects the client to a virtual port of a SteamID. Steam finds
a remote peer through its relay network (SDR) and uses a direct path when it may; it
reaches a session of the same process through a local pipe. A P2P listen socket has no
address, so `SNSGetListenSocketAddress` returns `SB_FAILED` for it. Accepting, poll groups,
messages, leases and closing work as for IP connections. Steam refuses at once, with
`SB_FAILED` and no connection, a SteamID of this process that does not listen on the port.
A remote peer it cannot reach is reported later instead: the connection changes to
ProblemDetectedLocally, for example with `k_ESteamNetConnectionEnd_Misc_P2P_Rendezvous`. A
host handles both.

`SNSGetConnectionRouteInfo` reports where a connection's packets go: how the bridge created
it (`SB_SNS_TRANSPORT_*`; an incoming connection has its listen socket's transport), the
path (`SB_SNS_ROUTE_*`), Steam's connection flags (`SB_SNS_CONNECTION_FLAG_*`, other bits
passed through), and the SteamNetworkingPOPIDs of the relay and peer data centers. The path
is `SB_SNS_ROUTE_UNKNOWN` until the connection is connected, `SB_SNS_ROUTE_RELAYED` through
SDR or a TURN server and `SB_SNS_ROUTE_DIRECT` otherwise, including a local pipe, which has
`SB_SNS_CONNECTION_FLAG_LOOPBACK_BUFFERS`. A TURN relay and a direct path have no relay data
center. The peer address of `SNSGetConnectionInfo` is what Steam reports for that snapshot
and may be zero, as it usually is for a pipe or a relayed path. A relayed path does not by
itself keep addresses private: depending on Steam's ICE settings
(`k_ESteamNetworkingConfig_P2P_Transport_ICE_Enable`), which the bridge does not change, peers
may share their addresses while they negotiate the path. The path can change while a
connection stays connected, and Steam reports no event for it, so poll the route.

`SNSSendMessageToConnection` uses lane zero and forwards the Steam send flags. On success it returns
`SB_OK`, the numeric Steam EResult and the assigned message number. On SDK rejection
it returns `SB_FAILED` and the original EResult (for example, LimitExceeded).
`SNSGetConnectionRealTimeStatus` reports connection-wide quality, ping, send rate,
pending and unacknowledged bytes, and queue time in microseconds, which is meaningful
only with a single lane.

Each connection starts with one outbound lane. When the session reports
`SB_SNS_CAP_LANES`, use `SNSConfigureConnectionLanes` on each sending endpoint.
The lane count can grow up to `SB_SNS_MAX_LANES` and cannot shrink. Each optional
array has one entry per lane. Lower priority numbers send first, so priorities
`{0, 1}` let lane zero go ahead of lane one. A busy lane can starve lower priorities.
Positive weights divide bandwidth within one priority. NULL gives all lanes the same
priority or weight. Scheduling applies only to outgoing traffic.

`SNSSendMessageOnLane` takes a zero-based lane index and copies the caller's bytes
before returning. Lane zero forwards to `SNSSendMessageToConnection`. On other lanes,
a payload over Steam's message size limit returns `SB_FAILED` with `k_EResultInvalidParam`
before allocation. A full send queue can return `SB_FAILED` with `k_EResultLimitExceeded`.
Allocation failure returns `SB_FAILED` with both outputs zero. Received descriptors
report the incoming `lane` in the former reserved field. Message numbers are local
to each lane. Only reliable messages on the same lane have ordered delivery.
`SNSGetConnectionRealTimeStatusWithLanes` reads connection totals and the requested
prefix of outbound lane statistics together. With multiple lanes, use the individual
queue times. The connection-wide queue time is undefined in this mode.

Receive supplies descriptors in the caller's array. Each descriptor borrows its entire
payload directly from a native message and carries its own lease. Only the reliable
bit is meaningful in the receive flags. Pass leases to `SNSReleaseMessages`; a lease
records its session, so leases of both sessions can be released together. A list that
contains a lease that was never issued returns `SB_INVALID_ARGUMENT` and releases
nothing. Closing a connection invalidates its handle immediately and preserves
outstanding leases. Closing a listen socket also invalidates its accepted connections.
Session shutdown closes connections, closes listen sockets, destroys poll groups and
releases all outstanding messages before unregistering callbacks. Borrowed payloads and
the session's handles then expire. Releasing a previously issued lease again is a safe
no-op, even after shutdown or reinitialization. Register a fresh callback for each new
session. Server shutdown preserves client resources. Host shutdown retains its existing
behavior of shutting down an active server first.

`SNSSetConnectionConfigValue` and `SNSSetListenSocketConfigValue` accept integer values
for SendBufferSize, RecvBufferSize, RecvBufferMessages, RecvMaxMessageSize, SendRateMin,
SendRateMax, TimeoutInitial, TimeoutConnected and NagleTime. Other keys, including
IP_AllowWithoutAuth, callback settings and the FakePacket* settings, return
`SB_INVALID_ARGUMENT`. `SNSGetConnectionConfigValue` reads the value of one of these keys
that is in effect on a connection. Its `inherited` output is nonzero when the connection did
not set the key itself: the value then comes from above it, in order the listen socket an
incoming connection arrived on, the SteamNetworkingSockets interface, the global
configuration and Steam's default. A read Steam refuses returns `SB_FAILED`.

Network condition simulation is global in Steam, so `SNSSetGlobalConfigValueInt32` and
`SNSSetGlobalConfigValueFloat` take no handle and apply to every connection of the process.
They accept only the `SB_SNS_GLOBAL_CONFIG_FAKE_PACKET_*` keys of their value type: the
Lag, Reorder_Time and Dup_TimeMax keys are Int32, the Loss, Reorder, Dup and Jitter
percentages and times are Float. They need a running client or game server session; set
them again after a session restarts. `SNSGetGlobalConfigValueInt32` and
`SNSGetGlobalConfigValueFloat` read the value in effect, Steam's default until it is set,
with the same keys, types and session requirement.

For diagnostics, `SNSSetConnectionName` names a connection in Steam's output and
`SNSGetDetailedConnectionStatus` copies Steam's multi-line statistics with the same sizing
rules as `UserGetLaunchCommandLine`. `SNSAddressToString` formats a
`SteamBridgeSNSAddress` through Steam into a buffer of at least
`SB_SNS_ADDRESS_STRING_BYTES`; it also needs a running session. `SNSAddressFromString`
parses IP literals without a session: `a.b.c.d` and `a.b.c.d:port` (stored IPv4-mapped), a
bare IPv6 address (`::` compression and a dotted IPv4 tail allowed), `[ipv6]` and
`[ipv6]:port`. Its `hasPort` output tells whether the text named a port, so the caller can
apply a default port; without one the port is zero. A bare IPv6 address is always read as
the whole address (`2001:db8::1:443` ends in the group 443), so a port after IPv6 needs
brackets. Host names, IPv6 scope IDs, spaces, IPv4 octets with leading zeros and ports
above 65535 return `SB_INVALID_ARGUMENT` with zero outputs. Resolving host names is left to
the caller.

`SNSGetCapabilities` writes the `SB_SNS_CAP_*` bits of the session `gameServer` selects,
so a host can learn before negotiating a connection what the session supports. A bit
states only that the bridge and the running session provide the functions; whether a route
can be advertised still depends on the listen socket result and the authentication status.
Both sessions report IP listen, IPv6, real-time status and transport authentication; only
the client reports IP connect. Fake network simulation is reported while any session has
the networking utilities. Session tickets are reported for the client when Steam provides
`ISteamUser`, and always for the game server. Both sessions report P2P, which on the game
server covers only listening. SDR and lane support both require the session's own
networking utilities. A session that is not running, or that
Steam gave no SteamNetworkingSockets, returns `SB_UNAVAILABLE` with zero capabilities.

`SNSInitAuthentication` asks Steam to acquire the certificates the session needs for
authenticated, encrypted connections, or retries after a failure; Steam does not retry by
itself. `SNSGetAuthenticationStatus` reads the status. Both write the session's
`SteamBridgeSNSAuthenticationStatus`: the `SB_SNS_AVAILABILITY_*` value
(ESteamNetworkingAvailability) and Steam's English diagnostics, truncated to
`SB_SNS_AUTHENTICATION_DEBUG_BYTES` including the NUL. They return `SB_OK` while the
availability is not negative (`SB_SNS_AVAILABILITY_CURRENT` means ready) and `SB_FAILED`,
with the status still written, when Steam reports a problem. Each session has its own
status, which starts over after the session restarts. Transport authentication
authenticates the connection, not the player, and does not replace the game's ticket
authentication.

`SNSInitRelayNetworkAccess` asks Steam to acquire access to its relay network, which P2P
connections use, or retries after a failure; using P2P also starts it.
`SNSGetRelayNetworkStatus` reads the status. Both write a `SteamBridgeSNSRelayNetworkStatus`:
the overall `SB_SNS_AVAILABILITY_*` value, those of fetching the network configuration and
reaching any relay, whether ping measurement runs, and Steam's English diagnostics truncated
to `SB_SNS_RELAY_DEBUG_BYTES` including the NUL. Their results follow the authentication
functions: `SB_OK` while the availability is not negative, `SB_FAILED` with the status
written otherwise. Steam keeps one relay network status for the process, so both sessions
read the same status.
`SNSSetRelayNetworkCallback` reports each change during the session's
`SteamBridge_HostRunCallbacks` or `SteamBridge_ServerRunCallbacks`; the event names the
session and is borrowed during the call. NULL stops delivery, and a session restart clears
the callback. All three need the session's networking utilities.

A handle that is unknown, of another kind, closed, or from a session that shut down
returns `SB_INVALID_ARGUMENT`, as does an unknown `gameServer` value. Creating in a
session that is not running, or configuring, formatting or using the relay network without
the networking utilities, returns `SB_UNAVAILABLE`.

## Build and install

```bat
scripts\build-SteamAPIBridge-x86-Debug.bat
scripts\build-SteamAPIBridge-x86-Release.bat
scripts\build-SteamAPIBridge-x64-Debug.bat
scripts\build-SteamAPIBridge-x64-Release.bat
```

```sh
scripts/build-SteamAPIBridge-linux.sh x64 Release
scripts/build-SteamAPIBridge-linux.sh x86 Release   # needs g++-multilib
```

Requires CMake 3.21+ and C++20: Visual Studio 2022 (Win32 or x64, static CRT) on
Windows, GCC or Clang on Linux. Linux builds export only the `SteamBridge_` symbols.
`STEAMSDK_SOURCE_PATH` accepts a read-only local dependency tree; otherwise the
pinned SDK is fetched.
`STEAMAPIBRIDGE_BUILD_TESTS` defaults on for standalone builds, off as a subproject.
As a subproject the bridge keeps the parent's build configurations.

CMake target: `SteamAPIBridge` (alias `SteamAPIBridge::SteamAPIBridge`). Consumers
reuse this target in the aggregate; standalone consumers build a fixed bridge
commit through `STEAMAPIBRIDGE_SOURCE_PATH` or FetchContent. Installation stages
the bridge (and PDB on Windows) under `STEAMAPIBRIDGE_INSTALL_DIR`, by default
`svencoop/metahook/dlls`; the installer maps the selected game mod. The game must make
that directory available before loading consumers, as the MetaHook loader already does.
`STEAMAPIBRIDGE_INSTALL_RUNTIME` (default `OFF`) also installs the SDK's `steam_api`
runtime for the target architecture beside the bridge, as host mode expects;
`STEAMAPIBRIDGE_RUNTIME` names that file for consumers that stage it themselves.

## Verification

CTest covers, on every supported platform, absent runtimes and host mode against a
fixture runtime: client initialization failure and retry, connection tickets, app
subscription, game language (including truncation and a missing language), low violence,
launch command line (size probing, truncation, empty and invalid arguments), voice
capture/decoding and non-OK voice results, client and game server event translation
and dispatcher separation, session tickets (binding to the server SteamID, Steam's
response, refused and empty tickets, cleared outputs, cancellation, late responses,
cancellation at shutdown and handles that survive a restart while Steam reuses its own) and
authentication sessions (forwarded ticket bytes, synchronous rejection, verdicts and their
changes, duplicates, ending, late verdicts, beginning again only after the dispatch that
drops them, and ending at shutdown), deferred shutdown from callbacks, game server setters and
authentication, packets, dedicated (server-only) sessions, and FakeIP ports: datagram
send results, delivery and dropping, cleanup, session-owned port destruction, the game
server's FakeIP request and result event, diagnostics forwarding and waiting for running
diagnostics callbacks, and server browsing:
list kinds and filters, details, refresh and cancellation calls, list, ping and player
answers, deferred release and cancellation from callbacks, release and cancellation at
shutdown, favorites, friends, avatars and their images, VAC status and the matchmaking events. On Windows it also
covers plugin mode: absent/uninitialized Steam, legacy (x86) and intermediate-modern
exports, exact-version availability and retry, SteamID/screenshots, cookie/certificate
forwarding, stream events, context isolation, cancellation and reentrant destruction.
`SteamBridge.SteamNetworkingSockets` exercises IPv4-mapped and IPv6 connections
between mock client and server sessions, callback routing, bidirectional batched
delivery, lease lifetime, send failures, lane configuration, independent message numbers,
per-lane queue times, connection configuration, global network simulation
settings and their read-back with inheritance, diagnostics text, address formatting and
parsing (IPv4, IPv4-mapped and IPv6 forms, bracketed ports, round trips through formatting,
malformed text and out-of-range ports), status fields and session restart. P2P coverage
connects the client to the game server's listen socket by SteamID with invalid arguments
and virtual ports at both ends of the range, the forwarded SteamID and ports, the absent
listen socket address, the local pipe Steam uses within a process, an unreachable remote
SteamID, the immediate refusal of an unlistened port of the process, and closing with the
listen socket. Route info covers every transport, including the socket pair's internal
buffers, the unknown path before connecting, and the SDR, TURN and direct paths of a
simulated remote peer with their data centers, peer address and passed-through flags. The
relay network tests cover initialization and its maximum age, the partial availabilities,
retry after failure, truncated diagnostics, per-session events and their removal, and the
status and callback across a restart. It also
checks capabilities and transport authentication for a client only, a dedicated server and
both sessions, with SteamNetworkingSockets or the networking utilities missing, through
authentication failure and retry, and across shutdown and restart. Fixtures never initialize the real Steam client or make network requests.

Two manual tools are built but not run by CTest. `SteamBridgeLoadSmoke` (Windows)
accepts real Steam DLL and consumer DLL paths for loader-only checks.
`SteamBridgeHostSmoke <runtime> [seconds] [session]` needs a running, logged-in Steam
client and `steam_appid.txt` in the working directory: it initializes the client, logs a
game server on anonymously, authenticates the client's ticket and exits zero on
GSClientApprove. With `session` it authenticates with a session ticket bound to the game
server instead, then with one bound to another server SteamID, and exits zero when Steam
accepts the first and its identity check refuses the second
(`k_EAuthSessionResponseAuthTicketNetworkIdentityFailure`); any other outcome of the second
is reported as inconclusive. Neither validates screenshot submission, real HTTP traffic, FakeIP
traffic over the Steam relay, engine hooks or gameplay; those require running each target
game (FakeIP traffic also needs a second Steam account).

The SDK notice is installed with the runtime. Historical ABI declarations derive
from Valve Steamworks headers; see their provenance in `src/LegacyInterfaces.h`.

### HTML Surface (host client only)

After host client initialization, call `SteamBridge_HTMLCreateContext` on the dispatch
thread. HTML Surface 005 is optional. The first context starts it and contexts share
the Steam cookie store. Each browser belongs to one context. Pump only
`SteamBridge_HostRunCallbacks`. A successful create request receives `SB_HTML_EVENT_READY`
with its request ID and a browser handle (zero on failure). Cancel an outstanding
request or remove a ready browser. On `SB_HTML_EVENT_RESTARTED`, replace the old handle
before further calls. Destroying a context invalidates it immediately. The bridge
drains cancelled results before stopping the shared surface, or unregisters them
at host shutdown.

Copy borrowed strings and the full BGRA frame before returning from the callback
if dispatching later. Reply to each start request, JS alert/confirm and file dialog
with AllowStartRequest, JSDialogResponse and FileLoadDialogResponse respectively.
Pass null to cancel file selection. Mouse buttons use the SB_HTML_MOUSE constants,
wheel deltas are pixels and keyboard modifiers use SB_HTML_MODIFIER_ALT/CTRL/SHIFT.

For a manual check, run `SteamBridgeHTMLSmoke <absolute-runtime-path> <page-URL>`
from a directory containing the game's steam_appid.txt with Steam logged in.
Use the file URI of tests/HTMLSmoke.html or serve that fixture over local HTTP.
The executable checks the scripted BGRA color and scrolling twice across context
teardown. CTest uses the simulated host and requires no running Steam client.
