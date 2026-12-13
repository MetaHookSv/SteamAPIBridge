#include "SteamHTMLSurface.h"
#include <SteamAPIBridge.h>
#include <steam/steam_api.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <vector>

struct SteamBridgeHTMLContext
{
    SteamBridgeHTMLCallback callback;
    void*                   user;
};

namespace
{
// The public mouse buttons and modifier bits are Steam's values, passed through unchanged.
constexpr bool SameValue(int bridge, int steam) { return bridge == steam; }
static_assert(SameValue(SB_HTML_MOUSE_LEFT, ISteamHTMLSurface::eHTMLMouseButton_Left) && SameValue(SB_HTML_MOUSE_RIGHT, ISteamHTMLSurface::eHTMLMouseButton_Right) &&
              SameValue(SB_HTML_MOUSE_MIDDLE, ISteamHTMLSurface::eHTMLMouseButton_Middle));
static_assert(SameValue(SB_HTML_MODIFIER_ALT, ISteamHTMLSurface::k_eHTMLKeyModifier_AltDown) &&
              SameValue(SB_HTML_MODIFIER_CTRL, ISteamHTMLSurface::k_eHTMLKeyModifier_CtrlDown) &&
              SameValue(SB_HTML_MODIFIER_SHIFT, ISteamHTMLSurface::k_eHTMLKeyModifier_ShiftDown));
// The fields every consumer reads first stay in place.
static_assert(offsetof(SteamBridgeHTMLEvent, size) == 0 && offsetof(SteamBridgeHTMLEvent, kind) == 4 && offsetof(SteamBridgeHTMLEvent, browser) == 8);

constexpr uint32_t ModifierMask = SB_HTML_MODIFIER_ALT | SB_HTML_MODIFIER_CTRL | SB_HTML_MODIFIER_SHIFT;

ISteamHTMLSurface*                                   surface{};
decltype(&SteamAPI_RegisterCallResult)               registerCallResult{};
decltype(&SteamAPI_UnregisterCallResult)             unregisterCallResult{};
decltype(&SteamAPI_RegisterCallback)                 registerCallback{};
decltype(&SteamAPI_UnregisterCallback)               unregisterCallback{};
std::vector<std::unique_ptr<SteamBridgeHTMLContext>> contexts;
SteamBridgeHTMLRequest                               lastRequest{};

bool IsLiveContext(SteamBridgeHTMLContext* context)
{
    if (html::IsHostShuttingDown()) return false;
    return std::any_of(contexts.begin(), contexts.end(), [context](const auto& item) { return item.get() == context; });
}

// Calls the context's callback, which must not unwind into Steam's dispatcher.
void DeliverEvent(SteamBridgeHTMLContext* context, SteamBridgeHTMLEvent& event)
{
    if (!context || html::IsHostShuttingDown()) return;
    event.size = sizeof(event);
    try
    {
        context->callback(context->user, &event);
    }
    catch (...)
    {}
}

// A browser from its CreateBrowser call until Steam has removed it. The entry is the call result
// registration, so it keeps a stable address until the outer dispatch returns. An entry without an
// owner was cancelled or its context destroyed; it still owns the browser Steam eventually creates.
struct BrowserEntry final : CCallbackBase
{
    SteamBridgeHTMLContext* owner{};
    SteamBridgeHTMLRequest  request{};
    SteamAPICall_t          call{};   // The pending CreateBrowser call, or 0 once answered.
    HHTMLBrowser            handle{}; // Steam's browser, or 0 before it exists and after removal.

    BrowserEntry() { m_iCallback = HTML_BrowserReady_t::k_iCallback; }

    int GetCallbackSizeBytes() override { return sizeof(HTML_BrowserReady_t); }

    void Run(void*) override {}

    void Run(void* payload, bool failed, SteamAPICall_t completedCall) override
    {
        if (!call || call != completedCall) return;
        call = 0;
        if (!failed && payload) handle = static_cast<HTML_BrowserReady_t*>(payload)->unBrowserHandle;
        if (!owner || html::IsHostShuttingDown())
        {
            DetachAndRemove();
            return;
        }
        SteamBridgeHTMLEvent event{};
        event.kind    = SB_HTML_EVENT_READY;
        event.request = request;
        event.browser = handle;
        DeliverEvent(owner, event);
    }

    // Detaches the entry from its context and removes Steam's browser, if it exists yet.
    void DetachAndRemove()
    {
        owner = nullptr;
        if (handle) surface->RemoveBrowser(handle);
        handle = 0;
    }
};

std::vector<std::unique_ptr<BrowserEntry>> browsers;

BrowserEntry* FindBrowserEntry(HHTMLBrowser handle)
{
    if (!handle) return nullptr;
    for (auto& entry : browsers)
        if (entry->handle == handle) return entry.get();
    return nullptr;
}

// The entry of a browser the live context owns, or NULL.
BrowserEntry* FindOwnedBrowser(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser)
{
    if (!context || html::IsHostShuttingDown()) return nullptr;
    BrowserEntry* entry = FindBrowserEntry(browser);
    return entry && entry->owner == context ? entry : nullptr;
}

// Runs forward on the surface when the live context owns browser.
template <class F> SteamBridgeStatus WithOwnedBrowser(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, F forward)
{
    if (!FindOwnedBrowser(context, browser)) return SB_INVALID_ARGUMENT;
    forward(*surface);
    return SB_OK;
}

bool IsMouseButton(uint32_t button) { return button <= SB_HTML_MOUSE_MIDDLE; }

bool HasOnlyKnownModifiers(uint32_t modifiers) { return (modifiers & ~ModifierMask) == 0; }

ISteamHTMLSurface::EHTMLMouseButton ToSteamMouseButton(uint32_t button) { return static_cast<ISteamHTMLSurface::EHTMLMouseButton>(button); }

ISteamHTMLSurface::EHTMLKeyModifiers ToSteamModifiers(uint32_t modifiers) { return static_cast<ISteamHTMLSurface::EHTMLKeyModifiers>(modifiers); }

// Copy the fields of each Steam callback into the public event; the strings stay borrowed.
void FillEvent(SteamBridgeHTMLEvent& event, const HTML_NeedsPaint_t& paint)
{
    event.kind  = SB_HTML_EVENT_PAINT;
    event.paint = {reinterpret_cast<const uint8_t*>(paint.pBGRA),
                   paint.unWide,
                   paint.unTall,
                   paint.unUpdateX,
                   paint.unUpdateY,
                   paint.unUpdateWide,
                   paint.unUpdateTall,
                   paint.unScrollX,
                   paint.unScrollY,
                   paint.flPageScale,
                   paint.unPageSerial};
}

void FillEvent(SteamBridgeHTMLEvent& event, const HTML_StartRequest_t& start)
{
    event.kind     = SB_HTML_EVENT_START_REQUEST;
    event.url      = start.pchURL;
    event.target   = start.pchTarget;
    event.postData = start.pchPostData;
    event.redirect = start.bIsRedirect;
}

void FillEvent(SteamBridgeHTMLEvent& event, const HTML_CloseBrowser_t&) { event.kind = SB_HTML_EVENT_CLOSE; }

void FillEvent(SteamBridgeHTMLEvent& event, const HTML_URLChanged_t& change)
{
    event.kind          = SB_HTML_EVENT_URL_CHANGED;
    event.url           = change.pchURL;
    event.postData      = change.pchPostData;
    event.redirect      = change.bIsRedirect;
    event.title         = change.pchPageTitle;
    event.newNavigation = change.bNewNavigation;
}

void FillEvent(SteamBridgeHTMLEvent& event, const HTML_FinishedRequest_t& finished)
{
    event.kind  = SB_HTML_EVENT_FINISHED;
    event.url   = finished.pchURL;
    event.title = finished.pchPageTitle;
}

void FillEvent(SteamBridgeHTMLEvent& event, const HTML_OpenLinkInNewTab_t& link)
{
    event.kind = SB_HTML_EVENT_NEW_TAB;
    event.url  = link.pchURL;
}

void FillEvent(SteamBridgeHTMLEvent& event, const HTML_ChangedTitle_t& title)
{
    event.kind  = SB_HTML_EVENT_TITLE;
    event.title = title.pchTitle;
}

void FillEvent(SteamBridgeHTMLEvent& event, const HTML_CanGoBackAndForward_t& history)
{
    event.kind         = SB_HTML_EVENT_HISTORY;
    event.canGoBack    = history.bCanGoBack;
    event.canGoForward = history.bCanGoForward;
}

void FillEvent(SteamBridgeHTMLEvent& event, const HTML_HorizontalScroll_t& scroll)
{
    event.kind   = SB_HTML_EVENT_HORIZONTAL_SCROLL;
    event.scroll = {scroll.unScrollMax, scroll.unScrollCurrent, scroll.flPageScale, scroll.bVisible, scroll.unPageSize};
}

void FillEvent(SteamBridgeHTMLEvent& event, const HTML_VerticalScroll_t& scroll)
{
    event.kind   = SB_HTML_EVENT_VERTICAL_SCROLL;
    event.scroll = {scroll.unScrollMax, scroll.unScrollCurrent, scroll.flPageScale, scroll.bVisible, scroll.unPageSize};
}

void FillEvent(SteamBridgeHTMLEvent& event, const HTML_LinkAtPosition_t& link)
{
    event.kind     = SB_HTML_EVENT_LINK;
    event.url      = link.pchURL;
    event.x        = link.x;
    event.y        = link.y;
    event.input    = link.bInput;
    event.liveLink = link.bLiveLink;
}

void FillEvent(SteamBridgeHTMLEvent& event, const HTML_JSAlert_t& alert)
{
    event.kind = SB_HTML_EVENT_JS_ALERT;
    event.text = alert.pchMessage;
}

void FillEvent(SteamBridgeHTMLEvent& event, const HTML_JSConfirm_t& confirm)
{
    event.kind = SB_HTML_EVENT_JS_CONFIRM;
    event.text = confirm.pchMessage;
}

void FillEvent(SteamBridgeHTMLEvent& event, const HTML_FileOpenDialog_t& dialog)
{
    event.kind        = SB_HTML_EVENT_FILE_DIALOG;
    event.title       = dialog.pchTitle;
    event.initialFile = dialog.pchInitialFile;
}

void FillEvent(SteamBridgeHTMLEvent& event, const HTML_NewWindow_t& window)
{
    event.kind   = SB_HTML_EVENT_NEW_WINDOW;
    event.url    = window.pchURL;
    event.x      = window.unX;
    event.y      = window.unY;
    event.width  = window.unWide;
    event.height = window.unTall;
}

void FillEvent(SteamBridgeHTMLEvent& event, const HTML_SetCursor_t& cursor)
{
    event.kind   = SB_HTML_EVENT_CURSOR;
    event.cursor = cursor.eMouseCursor;
}

void FillEvent(SteamBridgeHTMLEvent& event, const HTML_StatusText_t& status)
{
    event.kind = SB_HTML_EVENT_STATUS;
    event.text = status.pchMsg;
}

void FillEvent(SteamBridgeHTMLEvent& event, const HTML_ShowToolTip_t& tooltip)
{
    event.kind = SB_HTML_EVENT_SHOW_TOOLTIP;
    event.text = tooltip.pchMsg;
}

void FillEvent(SteamBridgeHTMLEvent& event, const HTML_UpdateToolTip_t& tooltip)
{
    event.kind = SB_HTML_EVENT_UPDATE_TOOLTIP;
    event.text = tooltip.pchMsg;
}

void FillEvent(SteamBridgeHTMLEvent& event, const HTML_HideToolTip_t&) { event.kind = SB_HTML_EVENT_HIDE_TOOLTIP; }

void FillEvent(SteamBridgeHTMLEvent& event, const HTML_BrowserRestarted_t& restart)
{
    event.kind       = SB_HTML_EVENT_RESTARTED;
    event.oldBrowser = restart.unOldBrowserHandle;
}

// Routes one Steam browser callback to the context that owns the browser.
template <class T> struct EventListener final : CCallbackBase
{
    EventListener() { m_iCallback = T::k_iCallback; }

    int GetCallbackSizeBytes() override { return sizeof(T); }

    void Run(void* data, bool, SteamAPICall_t) override { Run(data); }

    void Run(void* data) override
    {
        if (!data || html::IsHostShuttingDown()) return;
        const auto&          payload = *static_cast<T*>(data);
        SteamBridgeHTMLEvent event{};
        event.browser = payload.unBrowserHandle;
        FillEvent(event, payload);
        // A restart names the browser by its old handle and hands the entry the new one.
        BrowserEntry* entry = FindBrowserEntry(event.oldBrowser ? event.oldBrowser : event.browser);
        if (!entry) return;
        if (event.oldBrowser) entry->handle = event.browser;
        DeliverEvent(entry->owner, event);
    }
};

// Each listener lives for the whole process, so the surface can register it again after a restart.
template <class T> void SetListenerRegistered(bool registered)
{
    static EventListener<T> listener;
    if (registered) registerCallback(&listener, T::k_iCallback);
    else
        unregisterCallback(&listener);
}

void SetListenersRegistered(bool registered)
{
    SetListenerRegistered<HTML_NeedsPaint_t>(registered);
    SetListenerRegistered<HTML_StartRequest_t>(registered);
    SetListenerRegistered<HTML_CloseBrowser_t>(registered);
    SetListenerRegistered<HTML_URLChanged_t>(registered);
    SetListenerRegistered<HTML_FinishedRequest_t>(registered);
    SetListenerRegistered<HTML_OpenLinkInNewTab_t>(registered);
    SetListenerRegistered<HTML_ChangedTitle_t>(registered);
    SetListenerRegistered<HTML_CanGoBackAndForward_t>(registered);
    SetListenerRegistered<HTML_HorizontalScroll_t>(registered);
    SetListenerRegistered<HTML_VerticalScroll_t>(registered);
    SetListenerRegistered<HTML_LinkAtPosition_t>(registered);
    SetListenerRegistered<HTML_JSAlert_t>(registered);
    SetListenerRegistered<HTML_JSConfirm_t>(registered);
    SetListenerRegistered<HTML_FileOpenDialog_t>(registered);
    SetListenerRegistered<HTML_NewWindow_t>(registered);
    SetListenerRegistered<HTML_SetCursor_t>(registered);
    SetListenerRegistered<HTML_StatusText_t>(registered);
    SetListenerRegistered<HTML_ShowToolTip_t>(registered);
    SetListenerRegistered<HTML_UpdateToolTip_t>(registered);
    SetListenerRegistered<HTML_HideToolTip_t>(registered);
    SetListenerRegistered<HTML_BrowserRestarted_t>(registered);
}

// Resolves the callback exports, initializes the surface and registers the listeners.
SteamBridgeStatus StartSurface()
{
    platform::Module module = html::RuntimeModule();
    registerCallResult      = platform::Resolve<decltype(registerCallResult)>(module, "SteamAPI_RegisterCallResult");
    unregisterCallResult    = platform::Resolve<decltype(unregisterCallResult)>(module, "SteamAPI_UnregisterCallResult");
    registerCallback        = platform::Resolve<decltype(registerCallback)>(module, "SteamAPI_RegisterCallback");
    unregisterCallback      = platform::Resolve<decltype(unregisterCallback)>(module, "SteamAPI_UnregisterCallback");
    auto* steamSurface      = static_cast<ISteamHTMLSurface*>(html::FindSurfaceInterface());
    if (!steamSurface || !registerCallResult || !unregisterCallResult || !registerCallback || !unregisterCallback) return SB_UNAVAILABLE;
    if (!steamSurface->Init()) return SB_FAILED;
    surface = steamSurface;
    SetListenersRegistered(true);
    return SB_OK;
}
} // namespace

void html::Shutdown()
{
    if (!surface) return;
    for (auto& entry : browsers)
    {
        entry->DetachAndRemove();
        if (entry->call) unregisterCallResult(entry.get(), entry->call);
    }
    browsers.clear();
    contexts.clear();
    SetListenersRegistered(false);
    surface->Shutdown();
    surface = nullptr;
}

void html::ShutdownWhenIdle()
{
    if (!surface || IsDispatching()) return;
    std::erase_if(browsers, [](const auto& entry) { return !entry->call && !entry->handle; });
    if (contexts.empty() && browsers.empty()) Shutdown();
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLCreateContext(SteamBridgeHTMLCallback callback, void* user, SteamBridgeHTMLContext** output)
{
    if (!output) return SB_INVALID_ARGUMENT;
    *output = nullptr;
    if (!callback) return SB_INVALID_ARGUMENT;
    if (!SteamBridge_HostIsClientActive() || html::IsHostShuttingDown()) return SB_UNAVAILABLE;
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
        const SteamBridgeStatus status = StartSurface();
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
    for (auto& entry : browsers)
        if (entry->owner == context) entry->DetachAndRemove();
    std::erase_if(contexts, [context](const auto& item) { return item.get() == context; });
    html::ShutdownWhenIdle();
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLCreateBrowser(SteamBridgeHTMLContext* context, const char* userAgent, const char* userCSS, SteamBridgeHTMLRequest* request)
{
    if (!request) return SB_INVALID_ARGUMENT;
    *request = 0;
    if (!IsLiveContext(context)) return SB_INVALID_ARGUMENT;
    try
    {
        browsers.push_back(std::make_unique<BrowserEntry>());
    }
    catch (...)
    {
        return SB_FAILED;
    }
    BrowserEntry& entry = *browsers.back();
    entry.owner         = context;
    entry.call          = surface->CreateBrowser(userAgent, userCSS);
    if (!entry.call)
    {
        browsers.pop_back();
        return SB_FAILED;
    }
    entry.request = ++lastRequest;
    *request      = entry.request;
    registerCallResult(&entry, entry.call);
    return SB_OK;
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLCancelCreateBrowser(SteamBridgeHTMLContext* context, SteamBridgeHTMLRequest request)
{
    if (!context) return SB_INVALID_ARGUMENT;
    for (auto& entry : browsers)
    {
        if (entry->owner == context && entry->request == request && entry->call)
        {
            // The entry stays registered and removes the browser when Steam answers.
            entry->owner = nullptr;
            return SB_OK;
        }
    }
    return SB_INVALID_ARGUMENT;
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLRemoveBrowser(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser)
{
    BrowserEntry* entry = FindOwnedBrowser(context, browser);
    if (!entry) return SB_INVALID_ARGUMENT;
    entry->DetachAndRemove();
    html::ShutdownWhenIdle();
    return SB_OK;
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLSetCookie(SteamBridgeHTMLContext* context, const char* host, const char* name, const char* value, const char* path, uint32_t expires, uint32_t secure, uint32_t httpOnly)
{
    if (!IsLiveContext(context) || !host || !name || !value) return SB_INVALID_ARGUMENT;
    surface->SetCookie(host, name, value, path ? path : "/", expires, secure != 0, httpOnly != 0);
    return SB_OK;
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLLoadURL(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, const char* url, const char* postData)
{
    if (!url) return SB_INVALID_ARGUMENT;
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.LoadURL(browser, url, postData); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLSetSize(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t width, uint32_t height)
{
    if (!width) return SB_INVALID_ARGUMENT;
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.SetSize(browser, width, height); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLStopLoad(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser)
{
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.StopLoad(browser); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLReload(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser)
{
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.Reload(browser); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLGoBack(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser)
{
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.GoBack(browser); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLGoForward(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser)
{
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.GoForward(browser); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLAddHeader(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, const char* name, const char* value)
{
    if (!name) return SB_INVALID_ARGUMENT;
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.AddHeader(browser, name, value); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLExecuteJavascript(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, const char* script)
{
    if (!script) return SB_INVALID_ARGUMENT;
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.ExecuteJavascript(browser, script); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLMouseMove(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, int32_t x, int32_t y)
{
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.MouseMove(browser, x, y); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLMouseDown(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t button)
{
    if (!IsMouseButton(button)) return SB_INVALID_ARGUMENT;
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.MouseDown(browser, ToSteamMouseButton(button)); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLMouseUp(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t button)
{
    if (!IsMouseButton(button)) return SB_INVALID_ARGUMENT;
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.MouseUp(browser, ToSteamMouseButton(button)); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLMouseDoubleClick(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t button)
{
    if (!IsMouseButton(button)) return SB_INVALID_ARGUMENT;
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.MouseDoubleClick(browser, ToSteamMouseButton(button)); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLMouseWheel(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, int32_t pixels)
{
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.MouseWheel(browser, pixels); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLKeyDown(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t key, uint32_t modifiers, uint32_t systemKey)
{
    if (!HasOnlyKnownModifiers(modifiers)) return SB_INVALID_ARGUMENT;
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.KeyDown(browser, key, ToSteamModifiers(modifiers), systemKey != 0); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLKeyUp(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t key, uint32_t modifiers)
{
    if (!HasOnlyKnownModifiers(modifiers)) return SB_INVALID_ARGUMENT;
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.KeyUp(browser, key, ToSteamModifiers(modifiers)); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLKeyChar(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t character, uint32_t modifiers)
{
    if (!HasOnlyKnownModifiers(modifiers)) return SB_INVALID_ARGUMENT;
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.KeyChar(browser, character, ToSteamModifiers(modifiers)); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLSetKeyFocus(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t focused)
{
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.SetKeyFocus(browser, focused != 0); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLSetHorizontalScroll(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t scroll)
{
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.SetHorizontalScroll(browser, scroll); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLSetVerticalScroll(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t scroll)
{
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.SetVerticalScroll(browser, scroll); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLSetPageScaleFactor(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, float scale, int32_t x, int32_t y)
{
    if (!std::isfinite(scale)) return SB_INVALID_ARGUMENT;
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.SetPageScaleFactor(browser, scale, x, y); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLSetBackgroundMode(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t background)
{
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.SetBackgroundMode(browser, background != 0); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLGetLinkAtPosition(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, int32_t x, int32_t y)
{
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.GetLinkAtPosition(browser, x, y); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLAllowStartRequest(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t allow)
{
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.AllowStartRequest(browser, allow != 0); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLJSDialogResponse(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, uint32_t accepted)
{
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.JSDialogResponse(browser, accepted != 0); });
}

SteamBridgeStatus STEAMBRIDGE_CALL SteamBridge_HTMLFileLoadDialogResponse(SteamBridgeHTMLContext* context, SteamBridgeHTMLBrowser browser, const char** files)
{
    return WithOwnedBrowser(context, browser, [&](ISteamHTMLSurface& steam) { steam.FileLoadDialogResponse(browser, files); });
}
