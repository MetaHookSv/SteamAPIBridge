// Load HTMLSmoke.html from a file URI or HTTP. The script paints a known color and
// scrolls, so a blank first frame or Chromium error page cannot pass the check.
#include <SteamAPIBridge.h>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <thread>

namespace
{
constexpr unsigned Width = 800, Height = 600;
constexpr auto     Timeout = std::chrono::seconds(15);
constexpr auto     Tick    = std::chrono::milliseconds(10);
// HTMLSmoke.html paints its background #2060a0, which the frame stores as B, G, R.
constexpr uint8_t  ExpectedBlue = 0xa0, ExpectedGreen = 0x60, ExpectedRed = 0x20;
constexpr unsigned BytesPerPixel = 4;

struct Smoke
{
    SteamBridgeHTMLContext* context{};
    SteamBridgeHTMLBrowser  browser{};
    const char*             url{};
    bool                    painted{};
    bool                    failed{};

    static void STEAMBRIDGE_CALL Receive(void* user, const SteamBridgeHTMLEvent* event)
    {
        auto& self = *static_cast<Smoke*>(user);
        self.Handle(*event);
    }

    void Handle(const SteamBridgeHTMLEvent& event)
    {
        switch (event.kind)
        {
            case SB_HTML_EVENT_READY:
                browser = event.browser;
                std::printf("Ready %u\n", browser);
                failed = !browser || SteamBridge_HTMLSetSize(context, browser, Width, Height) != SB_OK || SteamBridge_HTMLLoadURL(context, browser, url, nullptr) != SB_OK;
                break;
            case SB_HTML_EVENT_RESTARTED:
                browser = event.browser;
                break;
            case SB_HTML_EVENT_START_REQUEST:
                SteamBridge_HTMLAllowStartRequest(context, event.browser, 1);
                break;
            case SB_HTML_EVENT_JS_ALERT:
            case SB_HTML_EVENT_JS_CONFIRM:
                SteamBridge_HTMLJSDialogResponse(context, event.browser, 0);
                break;
            case SB_HTML_EVENT_FILE_DIALOG:
                SteamBridge_HTMLFileLoadDialogResponse(context, event.browser, nullptr);
                break;
            case SB_HTML_EVENT_FINISHED:
                std::printf("Finished %s\n", event.title ? event.title : "");
                break;
            case SB_HTML_EVENT_PAINT:
            {
                const auto& paint = event.paint;
                if (!paint.bgra || paint.width != Width || paint.height != Height) break;
                const auto* pixel = paint.bgra + BytesPerPixel * ((Height / 2) * Width + Width / 2);
                std::printf("BGRA %u %u %u %u scroll %u\n", pixel[0], pixel[1], pixel[2], pixel[3], paint.scrollY);
                painted = pixel[0] == ExpectedBlue && pixel[1] == ExpectedGreen && pixel[2] == ExpectedRed && paint.scrollY > 0;
                break;
            }
        }
    }

    bool Run(const char* address)
    {
        url         = address;
        auto status = SteamBridge_HTMLCreateContext(Receive, this, &context);
        if (status != SB_OK)
        {
            std::printf("HTML init failed %d\n", status);
            return false;
        }
        SteamBridgeHTMLRequest request{};
        failed        = SteamBridge_HTMLCreateBrowser(context, "BridgeSmoke", nullptr, &request) != SB_OK;
        auto deadline = std::chrono::steady_clock::now() + Timeout;
        while (!painted && !failed && std::chrono::steady_clock::now() < deadline)
        {
            SteamBridge_HostRunCallbacks();
            std::this_thread::sleep_for(Tick);
        }
        if (browser) SteamBridge_HTMLRemoveBrowser(context, browser);
        SteamBridge_HTMLDestroyContext(context);
        return painted && !failed;
    }
};
} // namespace
int main(int argc, char** argv)
{
    if (argc != 3)
    {
        std::puts("SteamBridgeHTMLSmoke <runtime> <HTMLSmoke.html URL>");
        return 1;
    }
    auto status = SteamBridge_HostInit(argv[1], 1);
    if (status != SB_OK)
    {
        std::printf("Host init failed %d\n", status);
        return 1;
    }
    bool ok = Smoke{}.Run(argv[2]) && Smoke{}.Run(argv[2]);
    SteamBridge_HostShutdown();
    return ok ? 0 : 1;
}
