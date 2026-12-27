// PeerSeat Viewer: a window around WebView2 that also sends Windows' own shortcuts to the remote device.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <wtsapi32.h>

#include <WebView2.h>

#include <atomic>
#include <functional>
#include <string>
#include <thread>
#include <utility>

#include "Address.h"
#include "KeyCapture.h"
#include "Pages.h"
#include "Strings.h"

using namespace viewer;

namespace {

constexpr wchar_t kClass[] = L"PeerSeatViewer";
constexpr wchar_t kOwnOrigin[] = L"https://viewer.peerseat.invalid"; // served from Pages.h, never the network
constexpr wchar_t kRuntimeUrl[] = L"https://developer.microsoft.com/microsoft-edge/webview2/";

enum : UINT { WmKey = WM_APP + 1, WmToggled = WM_APP + 2, WmReleaseAll = WM_APP + 3 };      // hook thread -> window
enum : UINT { TmStart = WM_APP + 10, TmStop = WM_APP + 11 };      // window -> hook thread
constexpr UINT_PTR CmdInfo = 0x110, CmdBrowser = 0x120; // system menu
constexpr wchar_t kSettingsKey[] = L"Software\\PeerSeat\\Viewer";
enum : UINT_PTR { TimerProbe = 1 };

template <class T> class Com {
public:
    Com() = default;
    Com(const Com &o) : p_(o.p_) { if (p_) p_->AddRef(); }
    Com(T *p) : p_(p) { if (p_) p_->AddRef(); }
    ~Com() { reset(); }
    Com &operator=(Com o) { std::swap(p_, o.p_); return *this; }
    void reset() { if (auto *p = std::exchange(p_, nullptr)) p->Release(); }
    T **out() { reset(); return &p_; }
    T *operator->() const { return p_; }
    T *get() const { return p_; }
    explicit operator bool() const { return p_; }
    template <class U> Com<U> as() const {
        Com<U> u;
        if (p_) p_->QueryInterface(__uuidof(U), reinterpret_cast<void **>(u.out()));
        return u;
    }
private:
    T *p_ = nullptr;
};

// COM callback from a lambda; the argument types come from the interface's own Invoke.
template <class I, class M> struct CallbackImpl;
template <class I, class... A> struct CallbackImpl<I, HRESULT (STDMETHODCALLTYPE I::*)(A...)> final : I {
    std::function<void(A...)> fn;
    std::atomic<ULONG> refs{0};
    explicit CallbackImpl(std::function<void(A...)> f) : fn(std::move(f)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
        if (!out) return E_POINTER;
        *out = (IsEqualIID(id, IID_IUnknown) || IsEqualIID(id, __uuidof(I))) ? this : nullptr;
        if (!*out) return E_NOINTERFACE;
        this->AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG n = --refs;
        if (!n) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE Invoke(A... args) override { fn(args...); return S_OK; }
};
template <class I, class F> Com<I> callback(F f) {
    return Com<I>(new CallbackImpl<I, decltype(&I::Invoke)>(std::move(f)));
}

struct TaskString {
    LPWSTR p = nullptr;
    ~TaskString() { CoTaskMemFree(p); }
    std::wstring str() const { return p ? p : L""; }
};

HWND window = nullptr;
Com<ICoreWebView2Environment> environment;
Com<ICoreWebView2Controller> controller;
Com<ICoreWebView2> webview;
std::wstring targetUrl, allowedOrigin, probeFile, runtimeVersion, pageTitle;
bool active = false, sessionLocked = false, stageFocused = false, capturing = false, suspendedUi = false, fullscreen = false;
WINDOWPLACEMENT savedPlacement{sizeof(WINDOWPLACEMENT)};
unsigned capturedCount = 0;

const wchar_t *tr(Str s) {
    static const int language = [] {
        wchar_t name[LOCALE_NAME_MAX_LENGTH]{};
        LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), name, LOCALE_NAME_MAX_LENGTH, 0);
        return languageIndex(name);
    }();
    return kStrings[int(s)][language];
}

std::string utf8(const std::wstring &text) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()), out.data(), n, nullptr, nullptr);
    return out;
}

// ---- Hook thread -------------------------------------------------------------------------------
// The hook only exists while the remote screen has the keyboard, so nothing is seen otherwise.

DWORD hookThread = 0;
std::atomic<bool> hookWanted{false};
HHOOK hook = nullptr;
KeyCapture capture;

LRESULT CALLBACK onKey(int code, WPARAM wp, LPARAM lp) {
    if (code != HC_ACTION || !hookWanted.load(std::memory_order_relaxed) ||
        GetForegroundWindow() != window) // never hold a key back from the lock screen or another window
        return CallNextHookEx(nullptr, code, wp, lp);
    const auto &k = *reinterpret_cast<const KBDLLHOOKSTRUCT *>(lp);
    const bool down = !(k.flags & LLKHF_UP);
    // The low bit reports a press since the last call, so every button is read each time.
    bool clicked = false;
    for (int button : {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON}) clicked |= (GetAsyncKeyState(button) & 0x8001) != 0;
    const auto d = capture.handle(k.vkCode, down, k.time, clicked);
    if (d.action == Action::Toggle) PostMessageW(window, WmToggled, capture.suspended(), 0);
    if (d.action == Action::LocalLock) PostMessageW(window, WmReleaseAll, 0, 0);
    switch (d.verdict) {
    case Verdict::Pass: return CallNextHookEx(nullptr, code, wp, lp);
    case Verdict::Swallow: return 1;
    case Verdict::Capture: break;
    }
    PostMessageW(window, WmKey, MAKEWPARAM(k.vkCode, k.scanCode & 0xFF),
                 LPARAM(d.mods | (down ? 0x10 : 0) | (d.repeat ? 0x20 : 0) | ((k.flags & LLKHF_EXTENDED) ? 0x40 : 0)));
    return 1;
}

void hookLoop(HANDLE ready) {
    MSG m;
    PeekMessageW(&m, nullptr, WM_USER, WM_USER, PM_NOREMOVE); // create the queue
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    SetEvent(ready);
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (m.message != TmStart && m.message != TmStop) continue;
        if (hook) { UnhookWindowsHookEx(hook); hook = nullptr; }
        if (m.message == TmStart && hookWanted) {
            auto held = [](int k) { return (GetAsyncKeyState(k) & 0x8000) != 0; };
            capture.reset(held(VK_LSHIFT), held(VK_RSHIFT), held(VK_LCONTROL), held(VK_RCONTROL), held(VK_LMENU), held(VK_RMENU));
            hook = SetWindowsHookExW(WH_KEYBOARD_LL, onKey, GetModuleHandleW(nullptr), 0);
        }
    }
    if (hook) UnhookWindowsHookEx(hook);
}

// ---- Window ------------------------------------------------------------------------------------

void updateTitle() {
    // The remote page's title is "<device> · PeerSeat"; the app window looks for that start.
    std::wstring t = pageTitle.empty() ? L"PeerSeat Viewer" : pageTitle + L" Viewer";
    if (suspendedUi) t += std::wstring(L" [") + tr(Str::KeysHere) + L"]";
    SetWindowTextW(window, t.c_str());
}

void post(const std::wstring &json) { if (webview) webview->PostWebMessageAsJson(json.c_str()); }

void notice(Str text) {
    post(std::wstring(L"{\"t\":\"notice\",\"text\":\"") + tr(text) + L"\\n" + tr(Str::NoticeHint) + L"\"}");
}

// The first few connections explain the switch key; after that only switching shows it.
void introduceKeys() {
    static bool done = false;
    if (std::exchange(done, true)) return;
    DWORD shown = 0, size = sizeof(shown);
    RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, L"HintShown", RRF_RT_REG_DWORD, nullptr, &shown, &size);
    if (shown >= 3) return;
    ++shown;
    RegSetKeyValueW(HKEY_CURRENT_USER, kSettingsKey, L"HintShown", REG_DWORD, &shown, sizeof(shown));
    notice(suspendedUi ? Str::NoticeOff : Str::NoticeOn);
}

// The hook thread switches capture back on by itself when it starts; this is the visible part.
bool resumeKeys() {
    if (!std::exchange(suspendedUi, false)) return false;
    post(L"{\"t\":\"local\",\"on\":false}");
    updateTitle();
    notice(Str::NoticeOn);
    return true;
}

void updateCapture() {
    const bool want = active && !sessionLocked && stageFocused && probeFile.empty();
    if (want == capturing) return;
    capturing = want;
    hookWanted = want;
    PostThreadMessageW(hookThread, want ? TmStart : TmStop, 0, 0);
    if (!want) post(L"{\"t\":\"release\"}");
    else if (!resumeKeys()) introduceKeys();
}

void sendKey(unsigned key, unsigned scan, unsigned flags) {
    const char *code = domCode(key, scan, flags & 0x40);
    if (!code) return;
    ++capturedCount;
    std::wstring json = L"{\"t\":\"key\",\"code\":\"";
    while (*code) json += wchar_t(*code++);
    json += L"\",\"mods\":" + std::to_wstring(flags & 0xF);
    json += (flags & 0x10) ? L",\"down\":true" : L",\"down\":false";
    json += (flags & 0x20) ? L",\"repeat\":true" : L",\"repeat\":false";
    json += (GetKeyState(VK_CAPITAL) & 1) ? L",\"caps\":true}" : L",\"caps\":false}";
    post(json);
}

void fitWebView() {
    RECT r;
    if (controller && GetClientRect(window, &r)) controller->put_Bounds(r);
}

void setFullscreen(bool on) {
    if (on == fullscreen) return;
    fullscreen = on;
    const auto style = GetWindowLongPtrW(window, GWL_STYLE);
    if (on) {
        MONITORINFO mi{sizeof(mi)};
        GetWindowPlacement(window, &savedPlacement);
        GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &mi);
        SetWindowLongPtrW(window, GWL_STYLE, style & ~LONG_PTR(WS_OVERLAPPEDWINDOW));
        SetWindowPos(window, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        SetWindowLongPtrW(window, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(window, &savedPlacement);
        SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
}

void openExternally(const std::wstring &url) {
    if (!originOf(url).empty()) ShellExecuteW(window, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void saveWindow() {
    WINDOWPLACEMENT p{sizeof(p)};
    if (fullscreen) p = savedPlacement;
    else if (!GetWindowPlacement(window, &p)) return;
    RegSetKeyValueW(HKEY_CURRENT_USER, kSettingsKey, L"Window", REG_BINARY, &p, sizeof(p));
}

void showWindow(int show) {
    WINDOWPLACEMENT p{};
    DWORD size = sizeof(p);
    if (RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, L"Window", RRF_RT_REG_BINARY, nullptr, &p, &size) == ERROR_SUCCESS &&
        size == sizeof(p) && p.length == sizeof(p)) {
        p.flags = 0;
        p.showCmd = p.showCmd == SW_SHOWMAXIMIZED ? SW_SHOWMAXIMIZED : UINT(show);
        if (SetWindowPlacement(window, &p)) return; // Windows moves it back onto a connected display
    }
    const UINT dpi = GetDpiForWindow(window);
    SetWindowPos(window, nullptr, 0, 0, MulDiv(1280, int(dpi), 96), MulDiv(800, int(dpi), 96),
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(window, show);
}

void fail(Str text, const std::wstring &url) {
    if (probeFile.empty() && MessageBoxW(window, tr(text), L"PeerSeat Viewer", MB_ICONWARNING | MB_OKCANCEL) == IDOK)
        openExternally(url);
    DestroyWindow(window);
}

void openRemote(const std::wstring &text) {
    const auto url = normalizeAddress(text);
    if (url.empty()) { post(L"{\"t\":\"invalid\"}"); return; }
    targetUrl = url;
    allowedOrigin = originOf(url);
    webview->Navigate(url.c_str());
}

void showInfo() {
    std::wstring s = L"WebView2 " + runtimeVersion + L"\n";
    s += allowedOrigin + L"\n\n";
    s += tr(Str::KeysSent) + std::to_wstring(capturedCount);
    MessageBoxW(window, s.c_str(), L"PeerSeat Viewer", MB_OK);
}

void writeReport(const std::wstring &text) {
    const std::string bytes = utf8(text);
    HANDLE f = CreateFileW(probeFile.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD done = 0;
    WriteFile(f, bytes.data(), DWORD(bytes.size()), &done, nullptr);
    CloseHandle(f);
}

// Win+Shift+D, then Win released first. Feeds the same path as the hook without touching the real keyboard.
void probeKeys() {
    KeyCapture c;
    const struct { unsigned key, scan, ext; bool down; } keys[] = {
        {vk::LWin, 0x5B, 0x40, true}, {vk::LShift, 0x2A, 0, true}, {'D', 0x20, 0, true}, {'D', 0x20, 0, true},
        {vk::LWin, 0x5B, 0x40, false}, {'D', 0x20, 0, false}, {vk::LShift, 0x2A, 0, false}};
    for (const auto &k : keys) {
        const auto d = c.handle(k.key, k.down);
        if (d.verdict == Verdict::Capture)
            sendKey(k.key, k.scan, d.mods | (k.down ? 0x10 : 0) | (d.repeat ? 0x20 : 0) | k.ext);
    }
}

std::string startPage() {
    std::string page = kStartPage;
    const std::pair<const char *, Str> names[] = {{"{{Title}}", Str::Title}, {"{{Connect}}", Str::Connect},
        {"{{Help}}", Str::Help}, {"{{Offline}}", Str::Offline}, {"{{Invalid}}", Str::Invalid}};
    for (const auto &[name, text] : names)
        for (size_t at; (at = page.find(name)) != std::string::npos;) page.replace(at, strlen(name), utf8(tr(text)));
    return page;
}

void onMessage(const std::wstring &source, const std::wstring &text) {
    const bool own = originOf(source) == kOwnOrigin;
    if (!own && originOf(source) != allowedOrigin) return;
    if (text == L"capture:1" || text == L"capture:0") {
        stageFocused = text.back() == L'1' && !own;
        updateCapture();
        if (!probeFile.empty() && text.back() == L'1') probeKeys();
    } else if (text == L"resume") { // clicked the remote screen
        if (capturing && !own && resumeKeys()) PostThreadMessageW(hookThread, TmStart, 0, 0);
    } else if (own && text.rfind(L"open:", 0) == 0) {
        openRemote(text.substr(5));
    } else if (own && !probeFile.empty() && text.rfind(L"report:", 0) == 0) {
        writeReport(text.substr(7));
        DestroyWindow(window);
    }
}

void configure() {
    Com<ICoreWebView2Settings> settings;
    webview->get_Settings(settings.out());
    settings->put_IsStatusBarEnabled(FALSE);
    settings->put_IsZoomControlEnabled(FALSE);
    settings->put_AreHostObjectsAllowed(FALSE);
    if (auto s3 = settings.as<ICoreWebView2Settings3>()) s3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
    if (auto s4 = settings.as<ICoreWebView2Settings4>()) {
        s4->put_IsGeneralAutofillEnabled(FALSE);
        s4->put_IsPasswordAutosaveEnabled(FALSE);
    }
    if (auto s5 = settings.as<ICoreWebView2Settings5>()) s5->put_IsPinchZoomEnabled(FALSE);
    if (auto s6 = settings.as<ICoreWebView2Settings6>()) s6->put_IsSwipeNavigationEnabled(FALSE);

    EventRegistrationToken token{};
    webview->add_WebMessageReceived(callback<ICoreWebView2WebMessageReceivedEventHandler>(
        [](ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *args) {
            TaskString source, text;
            if (SUCCEEDED(args->get_Source(&source.p)) && SUCCEEDED(args->TryGetWebMessageAsString(&text.p)))
                onMessage(source.str(), text.str());
        }).get(), &token);
    webview->add_NavigationStarting(callback<ICoreWebView2NavigationStartingEventHandler>(
        [](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *args) {
            TaskString uri;
            args->get_Uri(&uri.p);
            const auto origin = originOf(uri.str());
            stageFocused = false; // the new page reports for itself
            updateCapture();
            if (origin == kOwnOrigin || (!origin.empty() && origin == allowedOrigin)) return;
            args->put_Cancel(TRUE);
            BOOL user = FALSE;
            if (SUCCEEDED(args->get_IsUserInitiated(&user)) && user) openExternally(uri.str());
        }).get(), &token);
    webview->add_NavigationCompleted(callback<ICoreWebView2NavigationCompletedEventHandler>(
        [](ICoreWebView2 *sender, ICoreWebView2NavigationCompletedEventArgs *args) {
            BOOL ok = TRUE;
            COREWEBVIEW2_WEB_ERROR_STATUS status{};
            args->get_IsSuccess(&ok);
            args->get_WebErrorStatus(&status);
            TaskString uri;
            sender->get_Source(&uri.p);
            // Cancelled: a blocked outside link, or a newer navigation has replaced this one.
            if (ok || status == COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED || originOf(uri.str()) != allowedOrigin) return;
            sender->Navigate((std::wstring(kOwnOrigin) + L"/#offline=" + allowedOrigin).c_str());
        }).get(), &token);
    webview->add_NewWindowRequested(callback<ICoreWebView2NewWindowRequestedEventHandler>(
        [](ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *args) {
            TaskString uri;
            BOOL user = FALSE;
            args->get_Uri(&uri.p);
            args->put_Handled(TRUE);
            if (SUCCEEDED(args->get_IsUserInitiated(&user)) && user) openExternally(uri.str());
        }).get(), &token);
    webview->add_PermissionRequested(callback<ICoreWebView2PermissionRequestedEventHandler>(
        [](ICoreWebView2 *, ICoreWebView2PermissionRequestedEventArgs *args) {
            TaskString uri;
            COREWEBVIEW2_PERMISSION_KIND kind{};
            args->get_Uri(&uri.p);
            args->get_PermissionKind(&kind);
            const bool clipboard = kind == COREWEBVIEW2_PERMISSION_KIND_CLIPBOARD_READ && originOf(uri.str()) == allowedOrigin;
            args->put_State(clipboard ? COREWEBVIEW2_PERMISSION_STATE_ALLOW : COREWEBVIEW2_PERMISSION_STATE_DENY);
        }).get(), &token);
    webview->add_DocumentTitleChanged(callback<ICoreWebView2DocumentTitleChangedEventHandler>(
        [](ICoreWebView2 *sender, IUnknown *) {
            TaskString title;
            sender->get_DocumentTitle(&title.p);
            pageTitle = title.str() == L"PeerSeat Viewer" ? L"" : title.str();
            updateTitle();
        }).get(), &token);
    webview->add_ContainsFullScreenElementChanged(callback<ICoreWebView2ContainsFullScreenElementChangedEventHandler>(
        [](ICoreWebView2 *sender, IUnknown *) {
            BOOL on = FALSE;
            sender->get_ContainsFullScreenElement(&on);
            setFullscreen(on);
        }).get(), &token);
    webview->add_ProcessFailed(callback<ICoreWebView2ProcessFailedEventHandler>(
        [](ICoreWebView2 *sender, ICoreWebView2ProcessFailedEventArgs *args) {
            COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
            args->get_ProcessFailedKind(&kind);
            stageFocused = false;
            updateCapture();
            const bool page = kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED;
            static ULONGLONG lastCrash = 0;
            const ULONGLONG now = GetTickCount64();
            const bool again = lastCrash && now - lastCrash < 60000;
            if (page) lastCrash = now;
            if (page && !again) sender->Reload();
            else if (page || kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED)
                fail(Str::Crashed, targetUrl);
        }).get(), &token);

    webview->AddWebResourceRequestedFilter((std::wstring(kOwnOrigin) + L"/*").c_str(), COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
    webview->add_WebResourceRequested(callback<ICoreWebView2WebResourceRequestedEventHandler>(
        [](ICoreWebView2 *, ICoreWebView2WebResourceRequestedEventArgs *args) {
            const std::string html = probeFile.empty() ? startPage() : kProbePage;
            Com<IStream> body;
            *body.out() = SHCreateMemStream(reinterpret_cast<const BYTE *>(html.data()), UINT(html.size()));
            Com<ICoreWebView2WebResourceResponse> response;
            environment->CreateWebResourceResponse(body.get(), 200, L"OK", L"Content-Type: text/html; charset=utf-8", response.out());
            args->put_Response(response.get());
        }).get(), &token);

    webview->AddScriptToExecuteOnDocumentCreated(kBridge,
        callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>([](HRESULT, LPCWSTR) {
            if (targetUrl.empty()) webview->Navigate((std::wstring(kOwnOrigin) + L"/").c_str());
            else webview->Navigate(targetUrl.c_str());
        }).get());
}

void startWebView() {
    std::wstring data;
    PWSTR local = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) data = local;
    CoTaskMemFree(local);
    data += probeFile.empty() ? L"\\PeerSeat\\Viewer" : L"\\PeerSeat\\ViewerProbe";
    SHCreateDirectoryExW(nullptr, data.c_str(), nullptr);

    // Do not force HEVC on with WebRtcAllowH265Receive: it reports 4K120 support, but the page crashes
    // as soon as a real session starts (Edge 159). Like Edge itself, the viewer then uses H.264.

    TaskString version;
    const bool installed = SUCCEEDED(GetAvailableCoreWebView2BrowserVersionString(nullptr, &version.p)) && version.p;
    runtimeVersion = version.str();
    const auto unavailable = [] {
        if (targetUrl.empty()) fail(Str::NoRuntime, kRuntimeUrl);
        else fail(Str::NoRuntimeBrowser, targetUrl);
    };
    if (!installed) { unavailable(); return; }
    const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, data.c_str(), nullptr,
        callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>([unavailable](HRESULT hr, ICoreWebView2Environment *env) {
            if (FAILED(hr) || !env) { unavailable(); return; }
            environment = Com<ICoreWebView2Environment>(env);
            env->CreateCoreWebView2Controller(window,
                callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>([unavailable](HRESULT hr, ICoreWebView2Controller *c) {
                    if (FAILED(hr) || !c) { unavailable(); return; }
                    controller = Com<ICoreWebView2Controller>(c);
                    c->get_CoreWebView2(webview.out());
                    configure();
                    fitWebView();
                    if (probeFile.empty()) c->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
                }).get());
        }).get());
    if (FAILED(hr)) unavailable();
}

LRESULT CALLBACK windowProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ACTIVATE:
        active = LOWORD(w) != WA_INACTIVE && !HIWORD(w);
        updateCapture();
        break; // default handling moves the focus
    case WM_SETFOCUS:
        if (controller) controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        return 0;
    case WmKey:
        if (capturing) sendKey(LOWORD(w), HIWORD(w), unsigned(l));
        return 0;
    case WmToggled:
        suspendedUi = w != 0;
        post(suspendedUi ? L"{\"t\":\"local\",\"on\":true}" : L"{\"t\":\"local\",\"on\":false}");
        post(L"{\"t\":\"release\"}");
        notice(suspendedUi ? Str::NoticeOff : Str::NoticeOn);
        updateTitle();
        return 0;
    case WmReleaseAll:
        post(L"{\"t\":\"release\"}");
        return 0;
    case WM_WTSSESSION_CHANGE:
        if (w == WTS_SESSION_LOCK || w == WTS_SESSION_UNLOCK) {
            sessionLocked = w == WTS_SESSION_LOCK;
            updateCapture();
        }
        return 0;
    case WM_SIZE:
        if (controller) controller->put_IsVisible(w != SIZE_MINIMIZED);
        fitWebView();
        return 0;
    case WM_MOVE:
        if (controller) controller->NotifyParentWindowPositionChanged();
        break;
    case WM_DPICHANGED: {
        const auto *r = reinterpret_cast<const RECT *>(l);
        if (!fullscreen) SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_SYSCOMMAND:
        if ((w & 0xFFF0) == CmdInfo) { showInfo(); return 0; }
        if ((w & 0xFFF0) == CmdBrowser) { openExternally(targetUrl); return 0; }
        break;
    case WM_TIMER:
        if (w == TimerProbe) { writeReport(L"{\"error\":\"timeout\"}"); DestroyWindow(h); }
        return 0;
    case WM_CLOSE:
        if (probeFile.empty()) saveWindow();
        break;
    case WM_DESTROY:
        hookWanted = false;
        WTSUnRegisterSessionNotification(h);
        if (controller) controller->Close();
        webview.reset(); controller.reset(); environment.reset();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool badAddress = false;
    if (argv && argc >= 3 && !lstrcmpiW(argv[1], L"--probe")) {
        probeFile = argv[2];
    } else if (argv && argc >= 2) {
        targetUrl = normalizeAddress(argv[1]);
        allowedOrigin = originOf(targetUrl);
        badAddress = targetUrl.empty();
    }
    LocalFree(argv);
    if (badAddress) {
        MessageBoxW(nullptr, tr(Str::BadAddress), L"PeerSeat Viewer", MB_ICONWARNING);
        return 2;
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;

    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = windowProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);
    window = CreateWindowExW(0, kClass, L"PeerSeat Viewer", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1280, 800,
                             nullptr, nullptr, instance, nullptr);
    if (!window) return 1;
    WTSRegisterSessionNotification(window, NOTIFY_FOR_THIS_SESSION);
    AppendMenuW(GetSystemMenu(window, FALSE), MF_SEPARATOR, 0, nullptr);
    AppendMenuW(GetSystemMenu(window, FALSE), MF_STRING, CmdBrowser, tr(Str::OpenInBrowser));
    AppendMenuW(GetSystemMenu(window, FALSE), MF_STRING, CmdInfo, tr(Str::Info));

    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::thread keys(hookLoop, ready);
    hookThread = GetThreadId(static_cast<HANDLE>(keys.native_handle()));
    WaitForSingleObject(ready, INFINITE);
    CloseHandle(ready);

    if (probeFile.empty()) showWindow(show);
    else {
        // Off screen and never focused, but shown: a hidden page is throttled to one frame a second.
        SetWindowLongPtrW(window, GWL_EXSTYLE, WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE);
        SetWindowPos(window, HWND_BOTTOM, -20000, -20000, 1280, 800, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        SetTimer(window, TimerProbe, 45000, nullptr);
    }
    startWebView();

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    PostThreadMessageW(hookThread, WM_QUIT, 0, 0);
    keys.join();
    CoUninitialize();
    return 0;
}
