// Decides which keys the viewer takes from Windows. No Windows headers, so it can be tested anywhere.
//
// Only keys the web view never receives (or that Windows would act on locally) are captured.
// Everything else takes the normal path, which keeps the IME and paste working.
#pragma once
#include <cstdint>

namespace viewer {

enum Mod : unsigned { ModShift = 1, ModCtrl = 2, ModAlt = 4, ModMeta = 8 };

namespace vk {
constexpr unsigned Tab = 0x09, Hangul = 0x15, Hanja = 0x19, Escape = 0x1B, Space = 0x20, Snapshot = 0x2C,
                   L = 0x4C, LWin = 0x5B, RWin = 0x5C, F4 = 0x73, NumLock = 0x90, Pause = 0x13,
                   LShift = 0xA0, RShift = 0xA1, LCtrl = 0xA2, RCtrl = 0xA3, LAlt = 0xA4, RAlt = 0xA5;
}

enum class Verdict { Pass, Capture, Swallow };
enum class Action { None, Toggle, LocalLock };

struct KeyDecision {
    Verdict verdict = Verdict::Pass;
    Action action = Action::None;
    unsigned mods = 0; // state after this event, like KeyboardEvent
    bool repeat = false;
};

class KeyCapture {
public:
    // Call with the keys already held when capture starts. Their releases are left to Windows.
    // Capture always starts switched on: coming back to the viewer takes the system keys again.
    void reset(bool lshift = false, bool rshift = false, bool lctrl = false, bool rctrl = false,
               bool lalt = false, bool ralt = false) {
        for (auto &k : held_) k = Free;
        armed_ = suspended_ = false;
        side_[0] = lshift; side_[1] = rshift; side_[2] = lctrl;
        side_[3] = rctrl;  side_[4] = lalt;   side_[5] = ralt;
    }
    bool suspended() const { return suspended_; }

    // clicked: a mouse button went down since the previous key event.
    KeyDecision handle(unsigned key, bool down, uint32_t timeMs = 0, bool clicked = false) {
        KeyDecision d;
        if (key > 255) return d;
        const bool side = key >= vk::LShift && key <= vk::RAlt;
        const bool sideWas = side && side_[key - vk::LShift];
        if (side) side_[key - vk::LShift] = down;

        // Tapping Ctrl+Alt with nothing else switches capture. It counts on release, so Ctrl+Alt+Del,
        // Ctrl+Alt+arrow or Ctrl+Alt+click do not switch it. Right Alt is left out: it is AltGr or Hangul.
        const bool chordKey = key == vk::LCtrl || key == vk::RCtrl || key == vk::LAlt;
        if (clicked || !chordKey) armed_ = false;
        if (chordKey && down && !sideWas) {
            armed_ = mods() == (ModCtrl | ModAlt) && side_[4] && !side_[5] && !clicked;
            armedAt_ = timeMs;
        } else if (chordKey && !down && armed_) {
            armed_ = false;
            if (timeMs - armedAt_ <= kTapMs) {
                d.action = Action::Toggle;
                suspended_ = !suspended_;
                // Keys held across the switch were already released remotely; hide their key-up too.
                for (auto &k : held_) if (k == Captured) k = Swallowed;
            }
        }
        const auto was = held_[key];
        if (!down) {
            held_[key] = Free;
            d.mods = mods();
            d.verdict = was == Captured ? Verdict::Capture : was == Swallowed ? Verdict::Swallow : Verdict::Pass;
            return d;
        }
        d.repeat = was != Free;
        d.mods = mods();
        const bool ctrl = d.mods & ModCtrl, alt = d.mods & ModAlt;
        if (key == vk::L && (d.mods & ModMeta)) {
            // Windows locks this PC on Win+L before any hook can stop it. Let go of everything, so no
            // key is still captured at the sign-in screen or after unlocking.
            for (auto &k : held_) k = Free;
            held_[key] = Swallowed;
            d.verdict = Verdict::Swallow;
            d.action = Action::LocalLock;
            return d;
        }
        if (was == Swallowed) { d.verdict = Verdict::Swallow; return d; }
        if (was == Captured) { d.verdict = Verdict::Capture; return d; }
        if (suspended_) return d;
        const bool win = key == vk::LWin || key == vk::RWin;
        const bool take = win || (d.mods & ModMeta) || key == vk::Snapshot || (ctrl && key == vk::Escape) ||
                          (alt && (key == vk::Tab || key == vk::Escape || key == vk::F4 || key == vk::Space));
        if (!take) return d;
        held_[key] = Captured;
        d.mods = mods();
        d.verdict = Verdict::Capture;
        return d;
    }

private:
    static constexpr uint32_t kTapMs = 800;
    enum State : uint8_t { Free, Captured, Swallowed };
    unsigned mods() const {
        return ((side_[0] || side_[1]) ? ModShift : 0u) | ((side_[2] || side_[3]) ? ModCtrl : 0u) |
               ((side_[4] || side_[5]) ? ModAlt : 0u) |
               ((held_[vk::LWin] == Captured || held_[vk::RWin] == Captured) ? ModMeta : 0u);
    }
    State held_[256]{};
    bool side_[6]{};
    bool suspended_ = false, armed_ = false;
    uint32_t armedAt_ = 0;
};

// KeyboardEvent.code for a key from the low-level hook, or nullptr if it has none.
inline const char *domCode(unsigned key, unsigned scan, bool extended) {
    switch (key) {
    case vk::Hangul: return "Lang1";
    case vk::Hanja: return "Lang2";
    case vk::Snapshot: return "PrintScreen";
    case vk::Pause: return "Pause";
    case vk::NumLock: return "NumLock";
    }
    if (extended) {
        switch (scan & 0xFF) {
        case 0x1C: return "NumpadEnter"; case 0x1D: return "ControlRight"; case 0x35: return "NumpadDivide";
        case 0x38: return "AltRight";    case 0x47: return "Home";         case 0x48: return "ArrowUp";
        case 0x49: return "PageUp";      case 0x4B: return "ArrowLeft";    case 0x4D: return "ArrowRight";
        case 0x4F: return "End";         case 0x50: return "ArrowDown";    case 0x51: return "PageDown";
        case 0x52: return "Insert";      case 0x53: return "Delete";       case 0x5B: return "MetaLeft";
        case 0x5C: return "MetaRight";   case 0x5D: return "ContextMenu";  case 0x36: return "ShiftRight";
        }
        return nullptr;
    }
    static const char *const table[] = {
        nullptr, "Escape", "Digit1", "Digit2", "Digit3", "Digit4", "Digit5", "Digit6", "Digit7", "Digit8",
        "Digit9", "Digit0", "Minus", "Equal", "Backspace", "Tab", "KeyQ", "KeyW", "KeyE", "KeyR", "KeyT",
        "KeyY", "KeyU", "KeyI", "KeyO", "KeyP", "BracketLeft", "BracketRight", "Enter", "ControlLeft",
        "KeyA", "KeyS", "KeyD", "KeyF", "KeyG", "KeyH", "KeyJ", "KeyK", "KeyL", "Semicolon", "Quote",
        "Backquote", "ShiftLeft", "Backslash", "KeyZ", "KeyX", "KeyC", "KeyV", "KeyB", "KeyN", "KeyM",
        "Comma", "Period", "Slash", "ShiftRight", "NumpadMultiply", "AltLeft", "Space", "CapsLock", "F1",
        "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", nullptr, "ScrollLock", "Numpad7", "Numpad8",
        "Numpad9", "NumpadSubtract", "Numpad4", "Numpad5", "Numpad6", "NumpadAdd", "Numpad1", "Numpad2",
        "Numpad3", "Numpad0", "NumpadDecimal", nullptr, nullptr, "IntlBackslash", "F11", "F12"};
    return scan < sizeof(table) / sizeof(table[0]) ? table[scan] : nullptr;
}

} // namespace viewer
