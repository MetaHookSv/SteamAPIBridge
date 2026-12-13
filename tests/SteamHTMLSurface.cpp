#include "Platform.h"
#include <SteamAPIBridge.h>
#include <steam/steam_api.h>
#include <cassert>
#include <cstring>

namespace
{
using SetHTMLSurfaceFn = void(S_CALLTYPE*)(int, int);
using IsHTMLIdleFn     = int(S_CALLTYPE*)();
using BrowserCountFn   = int(S_CALLTYPE*)();
using RestartFn        = void(S_CALLTYPE*)(uint32_t);
struct Fixture
{
    SetHTMLSurfaceFn setSurface;
    IsHTMLIdleFn     isIdle;
    BrowserCountFn   browserCount;
    RestartFn        restart;
};

// The mock answers LoadURL with this start request and AllowStartRequest with a 1x1 frame.
constexpr char MockURL[]       = "https://example.invalid/";
constexpr char MockFrame[]     = "BGRA";
constexpr char FailingAgent[]  = "fail";
constexpr int  MockFrameBytes  = 4;
constexpr int  MockFrameExtent = 1;

struct Listener
{
    SteamBridgeHTMLContext* context{};
    SteamBridgeHTMLBrowser  browser{};
    SteamBridgeHTMLRequest  request{};
    unsigned                ready{};
    unsigned                paints{};
    unsigned                failures{};
    unsigned                starts{};
    bool                    destroyOnReady{};
};

void STEAMBRIDGE_CALL Receive(void* user, const SteamBridgeHTMLEvent* event)
{
    auto& listener = *static_cast<Listener*>(user);
    switch (event->kind)
    {
        case SB_HTML_EVENT_READY:
            assert(listener.request == event->request);
            if (!event->browser)
            {
                ++listener.failures;
                break;
            }
            ++listener.ready;
            listener.browser = event->browser;
            if (listener.destroyOnReady) SteamBridge_HTMLDestroyContext(listener.context);
            break;
        case SB_HTML_EVENT_RESTARTED:
            assert(listener.browser == event->oldBrowser);
            listener.browser = event->browser;
            break;
        case SB_HTML_EVENT_PAINT:
            assert(listener.browser == event->browser);
            assert(MockFrameExtent == event->paint.width && MockFrameExtent == event->paint.height);
            assert(!std::memcmp(MockFrame, event->paint.bgra, MockFrameBytes));
            ++listener.paints;
            break;
        case SB_HTML_EVENT_START_REQUEST:
            assert(!std::strcmp(MockURL, event->url));
            assert(SB_OK == SteamBridge_HTMLAllowStartRequest(listener.context, event->browser, 1));
            ++listener.starts;
            break;
    }
}
} // namespace

int main(int argc, char** argv)
{
    assert(2 == argc);
    auto module = platform::LoadRuntime(argv[1]);
    assert(module);
    Fixture f{platform::Resolve<SetHTMLSurfaceFn>(module, "MockHostSetHTMLSurface"), platform::Resolve<IsHTMLIdleFn>(module, "MockHostIsHTMLIdle"),
              platform::Resolve<BrowserCountFn>(module, "MockHostHTMLBrowserCount"), platform::Resolve<RestartFn>(module, "MockHostRestartHTMLBrowser")};
    assert(f.setSurface && f.isIdle && f.browserCount && f.restart);

    Listener a, b;
    assert(SB_UNAVAILABLE == SteamBridge_HTMLCreateContext(Receive, &a, &a.context));
    assert(SB_OK == SteamBridge_HostInit(argv[1], 1));
    f.setSurface(0, 0);
    assert(SB_UNAVAILABLE == SteamBridge_HTMLCreateContext(Receive, &a, &a.context));
    assert(!a.context && SteamBridge_HostIsClientActive());
    f.setSurface(1, 1);
    assert(SB_FAILED == SteamBridge_HTMLCreateContext(Receive, &a, &a.context));
    assert(!a.context && f.isIdle());
    f.setSurface(1, 0);

    // A context destroyed before its browser is ready reclaims the browser after Steam answers.
    assert(SB_OK == SteamBridge_HTMLCreateContext(Receive, &a, &a.context));
    assert(SB_OK == SteamBridge_HTMLCreateBrowser(a.context, nullptr, nullptr, &a.request));
    SteamBridge_HTMLDestroyContext(a.context);
    SteamBridge_HostRunCallbacks();
    assert(!a.ready && f.isIdle());

    // Two contexts share the surface; events reach only the owner of each browser.
    assert(SB_OK == SteamBridge_HTMLCreateContext(Receive, &a, &a.context));
    assert(SB_OK == SteamBridge_HTMLCreateContext(Receive, &b, &b.context));
    SteamBridgeHTMLRequest cancelled{};
    assert(SB_OK == SteamBridge_HTMLCreateBrowser(a.context, nullptr, nullptr, &cancelled));
    assert(SB_OK == SteamBridge_HTMLCancelCreateBrowser(a.context, cancelled));
    assert(SB_OK == SteamBridge_HTMLCreateBrowser(a.context, nullptr, nullptr, &a.request));
    assert(SB_OK == SteamBridge_HTMLCreateBrowser(b.context, nullptr, nullptr, &b.request));
    SteamBridge_HostRunCallbacks();
    assert(1 == a.ready && 1 == b.ready && 2 == f.browserCount());
    assert(SB_INVALID_ARGUMENT == SteamBridge_HTMLReload(a.context, b.browser));
    assert(SB_INVALID_ARGUMENT == SteamBridge_HTMLSetSize(a.context, a.browser, 0, 1));
    assert(SB_INVALID_ARGUMENT == SteamBridge_HTMLMouseDown(a.context, a.browser, SB_HTML_MOUSE_MIDDLE + 1));
    assert(SB_OK == SteamBridge_HTMLMouseDown(a.context, a.browser, SB_HTML_MOUSE_RIGHT));
    assert(SB_INVALID_ARGUMENT == SteamBridge_HTMLKeyDown(a.context, a.browser, 'A', SB_HTML_MODIFIER_SHIFT << 1, 0));
    assert(SB_OK == SteamBridge_HTMLKeyDown(a.context, a.browser, 'A', SB_HTML_MODIFIER_CTRL | SB_HTML_MODIFIER_SHIFT, 0));
    assert(SB_OK == SteamBridge_HTMLLoadURL(a.context, a.browser, MockURL, nullptr));
    SteamBridge_HostRunCallbacks();
    SteamBridge_HostRunCallbacks();
    assert(1 == a.starts && 1 == a.paints && !b.paints);

    // A restarted browser is only reachable through its new handle.
    auto old = a.browser;
    f.restart(old);
    SteamBridge_HostRunCallbacks();
    assert(old != a.browser && SB_INVALID_ARGUMENT == SteamBridge_HTMLReload(a.context, old));
    assert(SB_OK == SteamBridge_HTMLRemoveBrowser(a.context, a.browser));
    assert(SB_OK == SteamBridge_HTMLCreateBrowser(a.context, FailingAgent, nullptr, &a.request));
    SteamBridge_HostRunCallbacks();
    assert(1 == a.failures);
    SteamBridge_HTMLDestroyContext(a.context);
    assert(1 == f.browserCount());

    // Destroying the last context from its own callback stops the surface after the dispatch.
    b.destroyOnReady = true;
    assert(SB_OK == SteamBridge_HTMLCreateBrowser(b.context, nullptr, nullptr, &b.request));
    SteamBridge_HostRunCallbacks();
    assert(2 == b.ready && !f.browserCount());

    // Host shutdown drops pending creations; their late answers reach no context.
    assert(SB_OK == SteamBridge_HTMLCreateContext(Receive, &a, &a.context));
    assert(SB_OK == SteamBridge_HTMLCreateBrowser(a.context, nullptr, nullptr, &a.request));
    SteamBridge_HostShutdown();
    assert(f.isIdle());
    assert(SB_OK == SteamBridge_HostInit(argv[1], 1));
    SteamBridge_HostRunCallbacks();
    assert(1 == a.ready && !f.browserCount());
    SteamBridge_HostShutdown();
    assert(f.isIdle());
    platform::UnloadRuntime(module);
}
