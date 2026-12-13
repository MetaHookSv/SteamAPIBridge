#pragma once
#include "Platform.h"

// ISteamHTMLSurface (SteamBridge_HTML*) of the host client session. The first context starts the
// surface on demand, so unlike sns the module asks Host.cpp for the session state it needs and
// registers its own Steam callbacks; Host.cpp only stops it.
namespace html
{
// Implemented by Host.cpp.
// The loaded steam_api runtime, or NULL.
platform::Module RuntimeModule();
// The client's ISteamHTMLSurface, or NULL when the runtime does not provide it.
void* FindSurfaceInterface();
// True while Host.cpp runs a callback dispatch; browsers are only freed outside it.
bool IsDispatching();
// True once a host shutdown is pending; contexts then receive no further events.
bool IsHostShuttingDown();

// Implemented by SteamHTMLSurface.cpp and called by Host.cpp.
// Frees the browsers Steam has finished with and, when no context or browser is left, shuts the
// surface down. Does nothing during a dispatch.
void ShutdownWhenIdle();
// Removes every browser, unregisters the callbacks and shuts the surface down.
void Shutdown();
} // namespace html
