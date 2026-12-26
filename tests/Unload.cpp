// Unloads the bridge. One that registered a diagnostics callback has to stay loaded, because Steam's
// threads may still call the function it installed.
#include "Platform.h"
#include <SteamAPIBridge.h>
#include <steam/steam_api.h>
#include <cassert>
#include <string>

using GetDebugOutputFn = FSteamNetworkingSocketsDebugOutput(S_CALLTYPE*)();

int                   debugCalls;
void STEAMBRIDGE_CALL OnDebug(int32_t, const char*) { ++debugCalls; }
bool                  IsLoaded(const char* path)
{
#if defined(_WIN32)
    // GetModuleHandle does not accept the forward slashes of CMake's paths.
    std::string file(path);
    return GetModuleHandleA(file.substr(file.find_last_of("/\\") + 1).c_str()) != nullptr;
#else
    void* module = dlopen(path, RTLD_NOW | RTLD_NOLOAD);
    if (module) dlclose(module);
    return module != nullptr;
#endif
}
// Runs a session, with a diagnostics callback when callback is set, and unloads the bridge. Returns
// the function that Steam was given.
FSteamNetworkingSocketsDebugOutput RunSession(const char* bridge, const char* fixture, GetDebugOutputFn getDebugOutput, SteamBridgeNetworkingDebugCallback callback)
{
    auto module         = platform::LoadRuntime(bridge);
    auto hostInit       = platform::Resolve<decltype(&SteamBridge_HostInit)>(module, "SteamBridge_HostInit");
    auto hostShutdown   = platform::Resolve<decltype(&SteamBridge_HostShutdown)>(module, "SteamBridge_HostShutdown");
    auto setDebugOutput = platform::Resolve<decltype(&SteamBridge_NetworkingSetDebugOutput)>(module, "SteamBridge_NetworkingSetDebugOutput");
    assert(hostInit && hostShutdown && setDebugOutput);
    assert(SB_OK == hostInit(fixture, 1));
    if (callback) assert(SB_OK == setDebugOutput(k_ESteamNetworkingSocketsDebugOutputType_Msg, callback));
    auto installed = getDebugOutput();
    hostShutdown();
    platform::UnloadRuntime(module);
    return installed;
}
int main(int argc, char** argv)
{
    assert(argc == 3);
    // Hold a fixture reference so that it outlives the bridge.
    auto fixture = platform::LoadRuntime(argv[2]);
    assert(fixture);
    auto getDebugOutput = platform::Resolve<GetDebugOutputFn>(fixture, "MockHostGetDebugOutput");
    assert(getDebugOutput);

    assert(!RunSession(argv[1], argv[2], getDebugOutput, nullptr));
    assert(!IsLoaded(argv[1]));

    auto installed = RunSession(argv[1], argv[2], getDebugOutput, OnDebug);
    assert(installed && !getDebugOutput());
    assert(IsLoaded(argv[1]));
    // A Steam thread that read the function before it was removed calls it now.
    installed(k_ESteamNetworkingSocketsDebugOutputType_Msg, "late");
    assert(0 == debugCalls);

    // The bridge that stayed loaded serves the next session.
    assert(RunSession(argv[1], argv[2], getDebugOutput, OnDebug));
    platform::UnloadRuntime(fixture);
}
