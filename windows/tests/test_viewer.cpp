#include "../viewer/Address.h"
#include "../viewer/KeyCapture.h"
#include "../viewer/Strings.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace viewer;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

int main() {
    constexpr unsigned D = 'D', V = 'V';
    auto is = [](KeyDecision d, Verdict v) { return d.verdict == v; };
    {   // Ordinary typing, Ctrl shortcuts, Alt alone and the Hangul key stay with the web view and IME.
        KeyCapture c;
        for (unsigned k : {D, vk::Hangul, vk::Hanja, vk::Tab, vk::Escape, vk::Space, vk::F4, vk::LAlt}) {
            CHECK(is(c.handle(k, true), Verdict::Pass));
            CHECK(is(c.handle(k, false), Verdict::Pass));
        }
        CHECK(is(c.handle(vk::LCtrl, true), Verdict::Pass));
        CHECK(is(c.handle(V, true), Verdict::Pass));
    }
    {   // Win+Shift+D: everything pressed while Win is down goes the same way, in order.
        KeyCapture c;
        auto d = c.handle(vk::LWin, true);
        CHECK(is(d, Verdict::Capture) && d.mods == ModMeta && !d.repeat);
        d = c.handle(vk::LWin, true);
        CHECK(is(d, Verdict::Capture) && d.repeat);
        CHECK(is(c.handle(vk::LShift, true), Verdict::Capture));
        d = c.handle(D, true);
        CHECK(is(d, Verdict::Capture) && d.mods == (ModMeta | ModShift));
        d = c.handle(vk::LWin, false);
        CHECK(is(d, Verdict::Capture) && d.mods == ModShift);
        CHECK(is(c.handle(D, false), Verdict::Capture)); // released after Win
        CHECK(is(c.handle(vk::LShift, false), Verdict::Capture));
        CHECK(is(c.handle(D, true), Verdict::Pass));
    }
    {   // System chords.
        KeyCapture c;
        c.handle(vk::LAlt, true);
        for (unsigned k : {vk::Tab, vk::Escape, vk::F4, vk::Space}) {
            auto d = c.handle(k, true);
            CHECK(is(d, Verdict::Capture) && d.mods == ModAlt);
            CHECK(is(c.handle(k, false), Verdict::Capture));
        }
        CHECK(is(c.handle(vk::LAlt, false), Verdict::Pass));
        c.handle(vk::LCtrl, true);
        CHECK(is(c.handle(vk::Escape, true), Verdict::Capture));
        CHECK(is(c.handle(vk::Escape, false), Verdict::Capture));
        CHECK(is(c.handle(vk::Snapshot, true), Verdict::Capture));
    }
    {   // Keys held before capture starts: the release is Windows' business.
        KeyCapture c;
        c.reset(false, false, false, false, true, false);
        CHECK(is(c.handle(vk::Tab, true), Verdict::Capture));
        CHECK(is(c.handle(vk::LWin, false), Verdict::Pass));
    }
    {   // Tapping Ctrl+Alt hands the keyboard back, and takes it again.
        KeyCapture c;
        auto tap = [&](unsigned first, unsigned second, uint32_t held) {
            c.handle(first, true, 1000);
            CHECK(c.handle(second, true, 1010).action == Action::None);
            CHECK(c.handle(second, true, 1020).action == Action::None); // auto-repeat
            auto d = c.handle(first, false, 1010 + held);
            CHECK(is(d, Verdict::Pass));
            CHECK(c.handle(second, false, 1020 + held).action == Action::None);
            return d.action == Action::Toggle;
        };
        CHECK(tap(vk::LCtrl, vk::LAlt, 100) && c.suspended());
        CHECK(is(c.handle(vk::LWin, true), Verdict::Pass));
        CHECK(is(c.handle(vk::LWin, false), Verdict::Pass));
        CHECK(is(c.handle(vk::Tab, true), Verdict::Pass));
        CHECK(tap(vk::LAlt, vk::RCtrl, 100) && !c.suspended());
        CHECK(!tap(vk::LCtrl, vk::LAlt, 3000)); // held, not tapped
        CHECK(!tap(vk::LCtrl, vk::RAlt, 100));  // AltGr
        CHECK(is(c.handle(vk::LWin, true), Verdict::Capture));
        CHECK(!c.suspended());
        c.handle(vk::LWin, false);
        CHECK(tap(vk::LCtrl, vk::LAlt, 100) && c.suspended());
        c.reset(); // left the viewer and came back
        CHECK(!c.suspended() && is(c.handle(vk::LWin, true), Verdict::Capture));
    }
    {   // Real Ctrl+Alt shortcuts do not switch.
        for (unsigned other : {unsigned(0x2E), unsigned(0x25), D, vk::LShift, vk::Tab, vk::LWin}) {
            KeyCapture c;
            c.handle(vk::LCtrl, true); c.handle(vk::LAlt, true);
            c.handle(other, true); c.handle(other, false);
            CHECK(c.handle(vk::LAlt, false).action == Action::None);
            CHECK(c.handle(vk::LCtrl, false).action == Action::None && !c.suspended());
        }
        KeyCapture c;
        c.handle(vk::LCtrl, true); c.handle(vk::LAlt, true);
        CHECK(c.handle(vk::LAlt, false, 100, true).action == Action::None); // clicked meanwhile
    }
    {   // Win+L locks this PC whatever we do: nothing may stay captured afterwards.
        KeyCapture c;
        c.handle(vk::LWin, true);
        auto d = c.handle(vk::L, true);
        CHECK(is(d, Verdict::Swallow) && d.action == Action::LocalLock);
        CHECK(is(c.handle(D, true), Verdict::Pass)); // typing the password, releases not seen
        CHECK(is(c.handle(vk::LWin, false), Verdict::Pass));
        CHECK(is(c.handle(vk::L, false), Verdict::Swallow));
        CHECK(is(c.handle(vk::L, true), Verdict::Pass));
    }
    {
        auto eq = [](const char *a, const char *b) { return a && !std::strcmp(a, b); };
        CHECK(eq(domCode(vk::LWin, 0x5B, true), "MetaLeft"));
        CHECK(eq(domCode(vk::Tab, 0x0F, false), "Tab"));
        CHECK(eq(domCode(vk::F4, 0x3E, false), "F4"));
        CHECK(eq(domCode(0x7B, 0x58, false), "F12"));
        CHECK(eq(domCode('L', 0x26, false), "KeyL"));
        CHECK(eq(domCode(0xDC, 0x2B, false), "Backslash"));
        CHECK(eq(domCode('M', 0x32, false), "KeyM"));
        CHECK(eq(domCode(0x67, 0x47, false), "Numpad7"));
        CHECK(eq(domCode(vk::Space, 0x39, false), "Space"));
        CHECK(eq(domCode(vk::Hangul, 0x38, true), "Lang1")); // right Alt on a Korean layout
        CHECK(eq(domCode(0x27, 0x4D, true), "ArrowRight"));
        CHECK(eq(domCode(vk::Snapshot, 0x54, false), "PrintScreen"));
        CHECK(!domCode(0xFF, 0x7F, false) && !domCode(0xAE, 0x2E, true));
    }
    CHECK(normalizeAddress(L" my-pc.tail1.ts.net. ") == L"https://my-pc.tail1.ts.net:7443");
    CHECK(normalizeAddress(L"my-pc.ts.net:8443/x") == L"https://my-pc.ts.net:8443/x");
    CHECK(normalizeAddress(L"http://192.168.0.5:7444/") == L"http://192.168.0.5:7444/");
    CHECK(normalizeAddress(L"192.168.0.5:7444") == L"http://192.168.0.5:7444");
    CHECK(normalizeAddress(L"").empty() && normalizeAddress(L"file:///c:/x").empty());
    CHECK(normalizeAddress(L"javascript://x").empty() && normalizeAddress(L"https://a b/").empty());
    CHECK(originOf(L"HTTPS://Pc.ts.net:7443/a?b") == L"https://pc.ts.net:7443");
    CHECK(originOf(L"https://pc.ts.net:443/") == originOf(L"https://pc.ts.net"));
    CHECK(originOf(L"https://pc.ts.net@evil.example/").empty());
    CHECK(originOf(L"https://pc.ts.net\\@evil.example/") == L"https://pc.ts.net");
    CHECK(originOf(L"about:blank").empty());
    for (const auto &row : kStrings)
        for (const wchar_t *text : row) CHECK(text && *text && !std::wcspbrk(text, L"'\"\\&<\n"));
    CHECK(languageIndex(L"en-US") == 0 && languageIndex(L"ko-KR") == 4 && languageIndex(L"pt-BR") == 8);
    CHECK(languageIndex(L"zh-CN") == 1 && languageIndex(L"zh-TW") == 2 && languageIndex(L"zh-Hant-HK") == 2);
    CHECK(languageIndex(L"it-IT") == 0 && languageIndex(nullptr) == 0);
    std::puts("PASS viewer");
}
