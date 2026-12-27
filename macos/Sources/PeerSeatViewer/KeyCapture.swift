/// Decides which keys the viewer takes from macOS. No AppKit here, so it can be tested anywhere.
///
/// Only keys the web view never receives (or that macOS would act on locally) are captured. Everything
/// else, including the modifiers themselves, takes the normal path, which keeps the IME and paste working.
struct KeyCapture {
    struct Mods: OptionSet {
        let rawValue: Int // the bits the bridge script expects
        static let shift = Mods(rawValue: 1), control = Mods(rawValue: 2)
        static let option = Mods(rawValue: 4), command = Mods(rawValue: 8)
    }
    enum Event { case down, up, modifiers }
    enum Verdict { case pass, capture }
    struct Decision: Equatable {
        var verdict = Verdict.pass
        var toggled = false
    }

    private(set) var suspended = false
    private var held = Set<Int>()
    private var armedAt: Double?
    private var lastMods = Mods()

    private static let tapSeconds = 0.8
    private static let clipboardKeys: Set<Int> = [7, 8, 9] // X, C, V: the page needs the real copy and paste
    private static let controlKeys: Set<Int> = [49, 123, 124, 125, 126] // Space and arrows: input source, Mission Control

    /// Call when capture starts. Keys held then belong to macOS.
    /// Capture always starts switched on: coming back to the viewer takes the system keys again.
    mutating func reset(mods: Mods = []) {
        suspended = false
        held = []
        armedAt = nil
        lastMods = mods
    }

    /// `clicked`: a mouse button went down since the previous key event.
    mutating func handle(_ event: Event, key: Int, mods: Mods, time: Double, clicked: Bool = false) -> Decision {
        var decision = Decision()
        // Tapping Control+Option with nothing else switches capture. It counts on release, so
        // Control+Option+arrow or a click do not switch it.
        if event != .modifiers || clicked { armedAt = nil }
        if event == .modifiers {
            let pressed = !mods.subtracting(lastMods).isEmpty
            if pressed {
                armedAt = mods == [.control, .option] && !clicked ? time : nil
            } else if let start = armedAt, mods != lastMods {
                armedAt = nil
                if time - start <= Self.tapSeconds {
                    suspended.toggle()
                    held = []
                    decision.toggled = true
                }
            }
            lastMods = mods
            return decision
        }
        lastMods = mods
        if event == .up {
            decision.verdict = held.remove(key) != nil ? .capture : .pass
            return decision
        }
        if held.contains(key) || (!suspended && Self.takes(key, mods)) {
            held.insert(key)
            decision.verdict = .capture
        }
        return decision
    }

    private static func takes(_ key: Int, _ mods: Mods) -> Bool {
        if mods.contains(.command) {
            // Command+Option+Esc (Force Quit) always stays on this Mac as a way out.
            if key == 53 && mods.contains(.option) { return false }
            // So does Control+Command+Q: whoever locks the screen expects this Mac to lock.
            if key == 12 && mods.contains(.control) { return false }
            // Control+Command+F is full screen for the viewer window.
            if key == 3 && mods == [.command, .control] { return false }
            return !(clipboardKeys.contains(key) && mods.isDisjoint(with: [.control, .option]))
        }
        return mods.contains(.control) && controlKeys.contains(key)
    }

    /// KeyboardEvent.code for a macOS virtual key code.
    static func domCode(_ key: Int) -> String? { codes[key] }

    private static let codes: [Int: String] = [
        0: "KeyA", 1: "KeyS", 2: "KeyD", 3: "KeyF", 4: "KeyH", 5: "KeyG", 6: "KeyZ", 7: "KeyX", 8: "KeyC", 9: "KeyV",
        10: "IntlBackslash", 11: "KeyB", 12: "KeyQ", 13: "KeyW", 14: "KeyE", 15: "KeyR", 16: "KeyY", 17: "KeyT",
        18: "Digit1", 19: "Digit2", 20: "Digit3", 21: "Digit4", 22: "Digit6", 23: "Digit5", 24: "Equal", 25: "Digit9",
        26: "Digit7", 27: "Minus", 28: "Digit8", 29: "Digit0", 30: "BracketRight", 31: "KeyO", 32: "KeyU",
        33: "BracketLeft", 34: "KeyI", 35: "KeyP", 36: "Enter", 37: "KeyL", 38: "KeyJ", 39: "Quote", 40: "KeyK",
        41: "Semicolon", 42: "Backslash", 43: "Comma", 44: "Slash", 45: "KeyN", 46: "KeyM", 47: "Period", 48: "Tab",
        49: "Space", 50: "Backquote", 51: "Backspace", 53: "Escape", 64: "F17", 65: "NumpadDecimal",
        67: "NumpadMultiply", 69: "NumpadAdd", 71: "NumLock", 75: "NumpadDivide", 76: "NumpadEnter",
        78: "NumpadSubtract", 79: "F18", 80: "F19", 81: "NumpadEqual", 82: "Numpad0", 83: "Numpad1", 84: "Numpad2",
        85: "Numpad3", 86: "Numpad4", 87: "Numpad5", 88: "Numpad6", 89: "Numpad7", 90: "F20", 91: "Numpad8",
        92: "Numpad9", 93: "IntlYen", 94: "IntlRo", 95: "NumpadComma", 96: "F5", 97: "F6", 98: "F7", 99: "F3",
        100: "F8", 101: "F9", 102: "Lang2", 103: "F11", 104: "Lang1", 105: "F13", 106: "F16", 107: "F14", 109: "F10",
        111: "F12", 113: "F15", 114: "Insert", 115: "Home", 116: "PageUp", 117: "Delete", 118: "F4", 119: "End",
        120: "F2", 121: "PageDown", 122: "F1", 123: "ArrowLeft", 124: "ArrowRight", 125: "ArrowDown", 126: "ArrowUp"
    ]
}
