#include <SteamAPIBridge.h>
#include <cassert>
#include <cstring>

extern "C" unsigned MockHTMLCount();
extern "C" void     MockHTMLConfigure(bool available, bool failInit);
extern "C" bool     MockHTMLIdle();
extern "C" void     MockHTMLRestart(unsigned browser);
struct Listener
{
    SteamBridgeHTMLContext* context{};
    SteamBridgeHTMLBrowser  browser{};
    SteamBridgeHTMLRequest  request{};
    unsigned                ready{}, paints{}, failures{}, starts{};
    bool                    closeOnReady{};
};

static void STEAMBRIDGE_CALL Receive(void* user, const SteamBridgeHTMLEvent* event)
{
    auto& l = *static_cast<Listener*>(user);
    switch (event->kind)
    {
        case SB_HTML_READY:
            assert(l.request == event->request);
            if (!event->browser)
            {
                ++l.failures;
                break;
            }
            ++l.ready;
            l.browser = event->browser;
            if (l.closeOnReady) SteamBridge_HTMLDestroyContext(l.context);
            break;
        case SB_HTML_RESTARTED:
            assert(l.browser == event->oldBrowser);
            l.browser = event->browser;
            break;
        case SB_HTML_PAINT:
            assert(l.browser == event->browser);
            assert(1 == event->paint.width && 1 == event->paint.height);
            assert(!std::memcmp("BGRA", event->paint.bgra, 4));
            ++l.paints;
            break;
        case SB_HTML_START_REQUEST:
            assert(!std::strcmp("https://example.invalid/", event->url));
            assert(SB_OK == SteamBridge_HTMLAllowStartRequest(l.context, event->browser, 1));
            ++l.starts;
            break;
    }
}

int main(int argc, char** argv)
{
    assert(argc == 2);
    Listener a, b;
    assert(SB_UNAVAILABLE == SteamBridge_HTMLCreateContext(Receive, &a, &a.context));
    assert(SB_OK == SteamBridge_HostInit(argv[1], 1));
    MockHTMLConfigure(false, false);
    assert(SB_UNAVAILABLE == SteamBridge_HTMLCreateContext(Receive, &a, &a.context));
    assert(!a.context && SteamBridge_HostIsClientActive());
    MockHTMLConfigure(true, true);
    assert(SB_FAILED == SteamBridge_HTMLCreateContext(Receive, &a, &a.context));
    assert(!a.context && MockHTMLIdle());
    MockHTMLConfigure(true, false);
    assert(SB_OK == SteamBridge_HTMLCreateContext(Receive, &a, &a.context));
    assert(SB_OK == SteamBridge_HTMLCreateBrowser(a.context, nullptr, nullptr, &a.request));
    SteamBridge_HTMLDestroyContext(a.context);
    SteamBridge_HostRunCallbacks();
    assert(!a.ready && MockHTMLIdle());
    assert(SB_OK == SteamBridge_HTMLCreateContext(Receive, &a, &a.context));
    assert(SB_OK == SteamBridge_HTMLCreateContext(Receive, &b, &b.context));
    SteamBridgeHTMLRequest cancelled{};
    assert(SB_OK == SteamBridge_HTMLCreateBrowser(a.context, nullptr, nullptr, &cancelled));
    assert(SB_OK == SteamBridge_HTMLCancelCreateBrowser(a.context, cancelled));
    assert(SB_OK == SteamBridge_HTMLCreateBrowser(a.context, nullptr, nullptr, &a.request));
    assert(SB_OK == SteamBridge_HTMLCreateBrowser(b.context, nullptr, nullptr, &b.request));
    SteamBridge_HostRunCallbacks();
    assert(1 == a.ready && 1 == b.ready && 2 == MockHTMLCount());
    assert(SB_INVALID_ARGUMENT == SteamBridge_HTMLReload(a.context, b.browser));
    assert(SB_INVALID_ARGUMENT == SteamBridge_HTMLSetSize(a.context, a.browser, 0, 1));
    assert(SB_INVALID_ARGUMENT == SteamBridge_HTMLMouseDown(a.context, a.browser, SB_HTML_MOUSE_MIDDLE + 1));
    assert(SB_OK == SteamBridge_HTMLMouseDown(a.context, a.browser, SB_HTML_MOUSE_RIGHT));
    assert(SB_OK == SteamBridge_HTMLKeyDown(a.context, a.browser, 'A', SB_HTML_CTRL | SB_HTML_SHIFT, 0));
    assert(SB_OK == SteamBridge_HTMLLoadURL(a.context, a.browser, "https://example.invalid/", nullptr));
    SteamBridge_HostRunCallbacks();
    SteamBridge_HostRunCallbacks();
    assert(1 == a.starts && 1 == a.paints && !b.paints);
    auto old = a.browser;
    MockHTMLRestart(old);
    SteamBridge_HostRunCallbacks();
    assert(old != a.browser && SB_INVALID_ARGUMENT == SteamBridge_HTMLReload(a.context, old));
    assert(SB_OK == SteamBridge_HTMLRemoveBrowser(a.context, a.browser));
    assert(SB_OK == SteamBridge_HTMLCreateBrowser(a.context, "fail", nullptr, &a.request));
    SteamBridge_HostRunCallbacks();
    assert(1 == a.failures);
    SteamBridge_HTMLDestroyContext(a.context);
    assert(1 == MockHTMLCount());
    b.closeOnReady = true;
    assert(SB_OK == SteamBridge_HTMLCreateBrowser(b.context, nullptr, nullptr, &b.request));
    SteamBridge_HostRunCallbacks();
    assert(2 == b.ready && !MockHTMLCount());
    assert(SB_OK == SteamBridge_HTMLCreateContext(Receive, &a, &a.context));
    assert(SB_OK == SteamBridge_HTMLCreateBrowser(a.context, nullptr, nullptr, &a.request));
    SteamBridge_HostShutdown();
    assert(MockHTMLIdle());
    assert(SB_OK == SteamBridge_HostInit(argv[1], 1));
    SteamBridge_HostRunCallbacks();
    assert(1 == a.ready && !MockHTMLCount());
    SteamBridge_HostShutdown();
    assert(MockHTMLIdle());
}
