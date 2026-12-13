#include "SteamHTMLSurface.h"
#include <SteamAPIBridge.h>
#include <steam/steam_api.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

struct SteamBridgeHTMLContext
{
    SteamBridgeHTMLCallback callback;
    void*                   user;
};

namespace
{
constexpr uint32_t                                   ModifierMask = SB_HTML_ALT | SB_HTML_CTRL | SB_HTML_SHIFT;
ISteamHTMLSurface*                                   surface{};
decltype(&SteamAPI_RegisterCallResult)               registerResult{};
decltype(&SteamAPI_UnregisterCallResult)             unregisterResult{};
decltype(&SteamAPI_RegisterCallback)                 registerCallback{};
decltype(&SteamAPI_UnregisterCallback)               unregisterCallback{};
std::vector<std::unique_ptr<SteamBridgeHTMLContext>> contexts;
SteamBridgeHTMLRequest                               lastRequest{};

bool Active(SteamBridgeHTMLContext* context)
{
    return !html::Stopping() && std::any_of(contexts.begin(), contexts.end(), [context](const auto& c) { return c.get() == context; });
}

void Send(SteamBridgeHTMLContext* context, SteamBridgeHTMLEvent& event)
{
    if (!context || html::Stopping()) return;
    event.size = sizeof(event);
    try
    {
        context->callback(context->user, &event);
    }
    catch (...)
    {} // Never unwind through the native dispatcher.
}

// Keep the registration at a stable address until the outer dispatch returns.
// A cancelled call still owns its eventual browser until Steam answers.
struct Browser final : CCallbackBase
{
    SteamBridgeHTMLContext* owner{};
    SteamBridgeHTMLRequest  request{};
    SteamAPICall_t          call{};
    HHTMLBrowser            handle{};
    Browser() { m_iCallback = HTML_BrowserReady_t::k_iCallback; }
    int  GetCallbackSizeBytes() override { return sizeof(HTML_BrowserReady_t); }
    void Run(void*) override {}
    void Run(void* payload, bool failed, SteamAPICall_t result) override
    {
        if (!call || call != result) return;
        call = 0;
        if (!failed && payload) handle = static_cast<HTML_BrowserReady_t*>(payload)->unBrowserHandle;
        if (!owner || html::Stopping())
        {
            Close();
            return;
        }
        SteamBridgeHTMLEvent event{};
        event.kind    = SB_HTML_READY;
        event.request = request;
        event.browser = handle;
        Send(owner, event);
    }
    void Close()
    {
        owner = nullptr;
        if (handle) surface->RemoveBrowser(handle);
        handle = 0;
    }
};
std::vector<std::unique_ptr<Browser>> browsers;
Browser*                              FindBrowser(HHTMLBrowser handle)
{
    if (handle)
        for (auto& b : browsers)
            if (b->handle == handle) return b.get();
    return nullptr;
}
bool Owns(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser)
{
    auto* b = FindBrowser(browser);
    return b && b->owner == context && context && !html::Stopping();
}

void Convert(SteamBridgeHTMLEvent& e, const HTML_NeedsPaint_t& p)
{
    e.kind  = SB_HTML_PAINT;
    e.paint = {reinterpret_cast<const uint8_t*>(p.pBGRA), p.unWide, p.unTall, p.unUpdateX, p.unUpdateY, p.unUpdateWide, p.unUpdateTall, p.unScrollX, p.unScrollY, p.flPageScale, p.unPageSerial};
}
void Convert(SteamBridgeHTMLEvent& e, const HTML_StartRequest_t& p)
{
    e.kind     = SB_HTML_START_REQUEST;
    e.url      = p.pchURL;
    e.target   = p.pchTarget;
    e.postData = p.pchPostData;
    e.redirect = p.bIsRedirect;
}
void Convert(SteamBridgeHTMLEvent& e, const HTML_CloseBrowser_t&)
{
    e.kind = SB_HTML_CLOSE;
}
void Convert(SteamBridgeHTMLEvent& e, const HTML_URLChanged_t& p)
{
    e.kind          = SB_HTML_URL_CHANGED;
    e.url           = p.pchURL;
    e.postData      = p.pchPostData;
    e.redirect      = p.bIsRedirect;
    e.title         = p.pchPageTitle;
    e.newNavigation = p.bNewNavigation;
}
void Convert(SteamBridgeHTMLEvent& e, const HTML_FinishedRequest_t& p)
{
    e.kind  = SB_HTML_FINISHED;
    e.url   = p.pchURL;
    e.title = p.pchPageTitle;
}
void Convert(SteamBridgeHTMLEvent& e, const HTML_OpenLinkInNewTab_t& p)
{
    e.kind = SB_HTML_NEW_TAB;
    e.url  = p.pchURL;
}
void Convert(SteamBridgeHTMLEvent& e, const HTML_ChangedTitle_t& p)
{
    e.kind  = SB_HTML_TITLE;
    e.title = p.pchTitle;
}
void Convert(SteamBridgeHTMLEvent& e, const HTML_CanGoBackAndForward_t& p)
{
    e.kind         = SB_HTML_HISTORY;
    e.canGoBack    = p.bCanGoBack;
    e.canGoForward = p.bCanGoForward;
}
void Convert(SteamBridgeHTMLEvent& e, const HTML_HorizontalScroll_t& p)
{
    e.kind   = SB_HTML_HORIZONTAL_SCROLL;
    e.scroll = {p.unScrollMax, p.unScrollCurrent, p.flPageScale, p.bVisible, p.unPageSize};
}
void Convert(SteamBridgeHTMLEvent& e, const HTML_VerticalScroll_t& p)
{
    e.kind   = SB_HTML_VERTICAL_SCROLL;
    e.scroll = {p.unScrollMax, p.unScrollCurrent, p.flPageScale, p.bVisible, p.unPageSize};
}
void Convert(SteamBridgeHTMLEvent& e, const HTML_LinkAtPosition_t& p)
{
    e.kind     = SB_HTML_LINK;
    e.url      = p.pchURL;
    e.x        = p.x;
    e.y        = p.y;
    e.input    = p.bInput;
    e.liveLink = p.bLiveLink;
}
void Convert(SteamBridgeHTMLEvent& e, const HTML_JSAlert_t& p)
{
    e.kind = SB_HTML_JS_ALERT;
    e.text = p.pchMessage;
}
void Convert(SteamBridgeHTMLEvent& e, const HTML_JSConfirm_t& p)
{
    e.kind = SB_HTML_JS_CONFIRM;
    e.text = p.pchMessage;
}
void Convert(SteamBridgeHTMLEvent& e, const HTML_FileOpenDialog_t& p)
{
    e.kind        = SB_HTML_FILE_DIALOG;
    e.title       = p.pchTitle;
    e.initialFile = p.pchInitialFile;
}
void Convert(SteamBridgeHTMLEvent& e, const HTML_NewWindow_t& p)
{
    e.kind   = SB_HTML_NEW_WINDOW;
    e.url    = p.pchURL;
    e.x      = p.unX;
    e.y      = p.unY;
    e.width  = p.unWide;
    e.height = p.unTall;
}
void Convert(SteamBridgeHTMLEvent& e, const HTML_SetCursor_t& p)
{
    e.kind   = SB_HTML_CURSOR;
    e.cursor = p.eMouseCursor;
}
void Convert(SteamBridgeHTMLEvent& e, const HTML_StatusText_t& p)
{
    e.kind = SB_HTML_STATUS;
    e.text = p.pchMsg;
}
void Convert(SteamBridgeHTMLEvent& e, const HTML_ShowToolTip_t& p)
{
    e.kind = SB_HTML_SHOW_TOOLTIP;
    e.text = p.pchMsg;
}
void Convert(SteamBridgeHTMLEvent& e, const HTML_UpdateToolTip_t& p)
{
    e.kind = SB_HTML_UPDATE_TOOLTIP;
    e.text = p.pchMsg;
}
void Convert(SteamBridgeHTMLEvent& e, const HTML_HideToolTip_t&)
{
    e.kind = SB_HTML_HIDE_TOOLTIP;
}
void Convert(SteamBridgeHTMLEvent& e, const HTML_BrowserRestarted_t& p)
{
    e.kind       = SB_HTML_RESTARTED;
    e.oldBrowser = p.unOldBrowserHandle;
}

template <class T> struct Listener final : CCallbackBase
{
    Listener() { m_iCallback = T::k_iCallback; }
    int  GetCallbackSizeBytes() override { return sizeof(T); }
    void Run(void* data, bool, SteamAPICall_t) override { Run(data); }
    void Run(void* data) override
    {
        if (!data || html::Stopping()) return;
        const auto&          payload = *static_cast<T*>(data);
        SteamBridgeHTMLEvent event{};
        event.browser = payload.unBrowserHandle;
        Convert(event, payload);
        auto* browser = FindBrowser(event.oldBrowser ? event.oldBrowser : event.browser);
        if (!browser) return;
        if (event.oldBrowser) browser->handle = event.browser;
        Send(browser->owner, event);
    }
};

template <class T> void Listen(bool enable)
{
    static Listener<T> listener;
    if (enable) registerCallback(&listener, T::k_iCallback);
    else
        unregisterCallback(&listener);
}
void ListenAll(bool enable)
{
    Listen<HTML_NeedsPaint_t>(enable);
    Listen<HTML_StartRequest_t>(enable);
    Listen<HTML_CloseBrowser_t>(enable);
    Listen<HTML_URLChanged_t>(enable);
    Listen<HTML_FinishedRequest_t>(enable);
    Listen<HTML_OpenLinkInNewTab_t>(enable);
    Listen<HTML_ChangedTitle_t>(enable);
    Listen<HTML_CanGoBackAndForward_t>(enable);
    Listen<HTML_HorizontalScroll_t>(enable);
    Listen<HTML_VerticalScroll_t>(enable);
    Listen<HTML_LinkAtPosition_t>(enable);
    Listen<HTML_JSAlert_t>(enable);
    Listen<HTML_JSConfirm_t>(enable);
    Listen<HTML_FileOpenDialog_t>(enable);
    Listen<HTML_NewWindow_t>(enable);
    Listen<HTML_SetCursor_t>(enable);
    Listen<HTML_StatusText_t>(enable);
    Listen<HTML_ShowToolTip_t>(enable);
    Listen<HTML_UpdateToolTip_t>(enable);
    Listen<HTML_HideToolTip_t>(enable);
    Listen<HTML_BrowserRestarted_t>(enable);
}
SteamBridgeStatus Start()
{
    auto module        = html::Runtime();
    registerResult     = platform::Resolve<decltype(registerResult)>(module, "SteamAPI_RegisterCallResult");
    unregisterResult   = platform::Resolve<decltype(unregisterResult)>(module, "SteamAPI_UnregisterCallResult");
    registerCallback   = platform::Resolve<decltype(registerCallback)>(module, "SteamAPI_RegisterCallback");
    unregisterCallback = platform::Resolve<decltype(unregisterCallback)>(module, "SteamAPI_UnregisterCallback");
    auto* api          = static_cast<ISteamHTMLSurface*>(html::FindSurface());
    if (!api || !registerResult || !unregisterResult || !registerCallback || !unregisterCallback) return SB_UNAVAILABLE;
    if (!api->Init()) return SB_FAILED;
    surface = api;
    ListenAll(true);
    return SB_OK;
}
} // namespace

void html::Shutdown()
{
    if (!surface) return;
    for (auto& b : browsers)
    {
        b->Close();
        if (b->call) unregisterResult(b.get(), b->call);
    }
    browsers.clear();
    contexts.clear();
    ListenAll(false);
    surface->Shutdown();
    surface = nullptr;
}
void html::Retire()
{
    if (!surface || Dispatching()) return;
    std::erase_if(browsers, [](const auto& b) { return !b->call && !b->handle; });
    if (contexts.empty() && browsers.empty()) Shutdown();
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLCreateContext(SteamBridgeHTMLCallback callback, void* user, SteamBridgeHTMLContext** output)
{
    if (!output) return SB_INVALID_ARGUMENT;
    *output = nullptr;
    if (!callback) return SB_INVALID_ARGUMENT;
    if (!SteamBridge_HostIsClientActive() || html::Stopping()) return SB_UNAVAILABLE;
    try
    {
        auto context      = std::make_unique<SteamBridgeHTMLContext>();
        context->callback = callback;
        context->user     = user;
        contexts.push_back(std::move(context));
    }
    catch (...)
    {
        return SB_FAILED;
    }
    if (!surface)
    {
        auto status = Start();
        if (status != SB_OK)
        {
            contexts.pop_back();
            return status;
        }
    }
    *output = contexts.back().get();
    return SB_OK;
}
void STEAMBRIDGE_CALL SteamBridge_HTMLDestroyContext(SteamBridgeHTMLContext* context)
{
    if (!context) return;
    for (auto& b : browsers)
        if (b->owner == context) b->Close();
    std::erase_if(contexts, [context](const auto& c) { return c.get() == context; });
    html::Retire();
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLCreateBrowser(SteamBridgeHTMLContext* context, const char* userAgent, const char* userCSS, SteamBridgeHTMLRequest* request)
{
    if (!request) return SB_INVALID_ARGUMENT;
    *request = 0;
    if (!Active(context)) return SB_INVALID_ARGUMENT;
    try
    {
        browsers.push_back(std::make_unique<Browser>());
    }
    catch (...)
    {
        return SB_FAILED;
    }
    auto& b = *browsers.back();
    b.owner = context;
    b.call  = surface->CreateBrowser(userAgent, userCSS);
    if (!b.call)
    {
        browsers.pop_back();
        return SB_FAILED;
    }
    b.request = ++lastRequest;
    *request  = b.request;
    registerResult(&b, b.call);
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLCancelCreateBrowser(SteamBridgeHTMLContext* context, SteamBridgeHTMLRequest request)
{
    for (auto& b : browsers)
        if (context && b->owner == context && b->request == request && b->call)
        {
            b->owner = nullptr;
            return SB_OK;
        }
    return SB_INVALID_ARGUMENT;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLRemoveBrowser(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser)
{
    if (!Owns(context, browser)) return SB_INVALID_ARGUMENT;
    FindBrowser(browser)->Close();
    html::Retire();
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLSetCookie(SteamBridgeHTMLContext* context, const char* host, const char* name, const char* value, const char* path, uint32_t expires, uint32_t secure, uint32_t httpOnly)
{
    if (!Active(context) || !host || !name || !value) return SB_INVALID_ARGUMENT;
    surface->SetCookie(host, name, value, path ? path : "/", expires, secure != 0, httpOnly != 0);
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLLoadURL(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, const char* url, const char* postData)
{
    if (!Owns(context, browser) || !url) return SB_INVALID_ARGUMENT;
    surface->LoadURL(browser, url, postData);
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLSetSize(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t width, uint32_t height)
{
    if (!Owns(context, browser) || !width) return SB_INVALID_ARGUMENT;
    surface->SetSize(browser, width, height);
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLStopLoad(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser)
{
    if (!Owns(context, browser)) return SB_INVALID_ARGUMENT;
    surface->StopLoad(browser);
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLReload(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser)
{
    if (!Owns(context, browser)) return SB_INVALID_ARGUMENT;
    surface->Reload(browser);
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLGoBack(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser)
{
    if (!Owns(context, browser)) return SB_INVALID_ARGUMENT;
    surface->GoBack(browser);
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLGoForward(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser)
{
    if (!Owns(context, browser)) return SB_INVALID_ARGUMENT;
    surface->GoForward(browser);
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLAddHeader(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, const char* name, const char* value)
{
    if (!Owns(context, browser) || !name) return SB_INVALID_ARGUMENT;
    surface->AddHeader(browser, name, value);
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLExecuteJavascript(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, const char* script)
{
    if (!Owns(context, browser) || !script) return SB_INVALID_ARGUMENT;
    surface->ExecuteJavascript(browser, script);
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLMouseMove(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, int32_t x, int32_t y)
{
    if (!Owns(context, browser)) return SB_INVALID_ARGUMENT;
    surface->MouseMove(browser, x, y);
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLMouseDown(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t button)
{
    if (!Owns(context, browser) || button > SB_HTML_MOUSE_MIDDLE) return SB_INVALID_ARGUMENT;
    surface->MouseDown(browser, static_cast<ISteamHTMLSurface::EHTMLMouseButton>(button));
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLMouseUp(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t button)
{
    if (!Owns(context, browser) || button > SB_HTML_MOUSE_MIDDLE) return SB_INVALID_ARGUMENT;
    surface->MouseUp(browser, static_cast<ISteamHTMLSurface::EHTMLMouseButton>(button));
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLMouseDoubleClick(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t button)
{
    if (!Owns(context, browser) || button > SB_HTML_MOUSE_MIDDLE) return SB_INVALID_ARGUMENT;
    surface->MouseDoubleClick(browser, static_cast<ISteamHTMLSurface::EHTMLMouseButton>(button));
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLMouseWheel(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, int32_t pixels)
{
    if (!Owns(context, browser)) return SB_INVALID_ARGUMENT;
    surface->MouseWheel(browser, pixels);
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLKeyDown(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t key, uint32_t modifiers, uint32_t systemKey)
{
    if (!Owns(context, browser) || modifiers > ModifierMask) return SB_INVALID_ARGUMENT;
    surface->KeyDown(browser, key, static_cast<ISteamHTMLSurface::EHTMLKeyModifiers>(modifiers), systemKey != 0);
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLKeyUp(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t key, uint32_t modifiers)
{
    if (!Owns(context, browser) || modifiers > ModifierMask) return SB_INVALID_ARGUMENT;
    surface->KeyUp(browser, key, static_cast<ISteamHTMLSurface::EHTMLKeyModifiers>(modifiers));
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLKeyChar(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t character, uint32_t modifiers)
{
    if (!Owns(context, browser) || modifiers > ModifierMask) return SB_INVALID_ARGUMENT;
    surface->KeyChar(browser, character, static_cast<ISteamHTMLSurface::EHTMLKeyModifiers>(modifiers));
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLSetKeyFocus(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t focused)
{
    if (!Owns(context, browser)) return SB_INVALID_ARGUMENT;
    surface->SetKeyFocus(browser, focused);
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLSetHorizontalScroll(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t scroll)
{
    if (!Owns(context, browser)) return SB_INVALID_ARGUMENT;
    surface->SetHorizontalScroll(browser, scroll);
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLSetVerticalScroll(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t scroll)
{
    if (!Owns(context, browser)) return SB_INVALID_ARGUMENT;
    surface->SetVerticalScroll(browser, scroll);
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLSetPageScaleFactor(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, float scale, int32_t x, int32_t y)
{
    if (!Owns(context, browser) || !std::isfinite(scale)) return SB_INVALID_ARGUMENT;
    surface->SetPageScaleFactor(browser, scale, x, y);
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLSetBackgroundMode(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t background)
{
    if (!Owns(context, browser)) return SB_INVALID_ARGUMENT;
    surface->SetBackgroundMode(browser, background);
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLGetLinkAtPosition(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, int32_t x, int32_t y)
{
    if (!Owns(context, browser)) return SB_INVALID_ARGUMENT;
    surface->GetLinkAtPosition(browser, x, y);
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLAllowStartRequest(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t allow)
{
    if (!Owns(context, browser)) return SB_INVALID_ARGUMENT;
    surface->AllowStartRequest(browser, allow);
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLJSDialogResponse(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t accepted)
{
    if (!Owns(context, browser)) return SB_INVALID_ARGUMENT;
    surface->JSDialogResponse(browser, accepted);
    return SB_OK;
}
SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLFileLoadDialogResponse(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, const char** files)
{
    if (!Owns(context, browser)) return SB_INVALID_ARGUMENT;
    surface->FileLoadDialogResponse(browser, files);
    return SB_OK;
}
