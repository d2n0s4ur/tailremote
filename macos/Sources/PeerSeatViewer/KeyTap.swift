import AppKit
import ApplicationServices

/// Takes system keys from macOS while a remote screen has the keyboard. Needs the Accessibility permission.
@MainActor
final class KeyTap {
    var onKey: ((_ code: String, _ mods: Int, _ down: Bool, _ isRepeat: Bool, _ caps: Bool) -> Void)?
    var onToggle: ((_ suspended: Bool) -> Void)?

    private(set) var suspended = false
    private var capture = KeyCapture()
    private var tap: CFMachPort?
    private var source: CFRunLoopSource?
    private var active = false
    private var clicks: UInt32 = 0

    nonisolated static var isAllowed: Bool { AXIsProcessTrusted() }

    /// The tap only exists while it is needed, so nothing is seen otherwise.
    func setActive(_ on: Bool) {
        guard on != active || (on && tap == nil) else { return }
        active = on
        if let tap { CFMachPortInvalidate(tap) }
        if let source { CFRunLoopRemoveSource(CFRunLoopGetMain(), source, .commonModes) }
        tap = nil
        source = nil
        guard on, Self.isAllowed else { return }
        resume()
        let types: [CGEventType] = [.keyDown, .keyUp, .flagsChanged]
        let mask = types.reduce(CGEventMask(0)) { $0 | (CGEventMask(1) << $1.rawValue) }
        guard let port = CGEvent.tapCreate(
            tap: .cgSessionEventTap,
            place: .headInsertEventTap,
            options: .defaultTap,
            eventsOfInterest: mask,
            callback: { _, type, event, context in
                guard let context else { return Unmanaged.passUnretained(event) }
                let tap = Unmanaged<KeyTap>.fromOpaque(context).takeUnretainedValue()
                // The source is on the main run loop.
                let keep = MainActor.assumeIsolated { tap.handle(type, event) }
                return keep ? Unmanaged.passUnretained(event) : nil
            },
            userInfo: Unmanaged.passUnretained(self).toOpaque()
        ) else { return }
        tap = port
        source = CFMachPortCreateRunLoopSource(nil, port, 0)
        CFRunLoopAddSource(CFRunLoopGetMain(), source, .commonModes)
        CGEvent.tapEnable(tap: port, enable: true)
    }

    /// Starts capture afresh, also after the user had switched it off.
    func resume() {
        capture.reset(mods: Self.mods(CGEventSource.flagsState(.combinedSessionState)))
        clicks = Self.clickCount()
        guard suspended else { return }
        suspended = false
        onToggle?(false)
    }

    /// Returns whether macOS should still get the event.
    private func handle(_ type: CGEventType, _ event: CGEvent) -> Bool {
        let kind: KeyCapture.Event
        switch type {
        case .keyDown: kind = .down
        case .keyUp: kind = .up
        case .flagsChanged: kind = .modifiers
        case .tapDisabledByTimeout, .tapDisabledByUserInput:
            if let tap { CGEvent.tapEnable(tap: tap, enable: true) }
            return true
        default: return true
        }
        guard active, NSApp.isActive else { return true }
        let key = Int(event.getIntegerValueField(.keyboardEventKeycode))
        let mods = Self.mods(event.flags)
        let count = Self.clickCount()
        let decision = capture.handle(kind, key: key, mods: mods, time: ProcessInfo.processInfo.systemUptime,
                                      clicked: count != clicks)
        clicks = count
        if decision.toggled {
            suspended = capture.suspended
            onToggle?(suspended)
        }
        guard decision.verdict == .capture else { return true }
        if let code = KeyCapture.domCode(key) {
            onKey?(code, mods.rawValue, kind == .down, event.getIntegerValueField(.keyboardEventAutorepeat) != 0,
                   event.flags.contains(.maskAlphaShift))
        }
        return false
    }

    private static func clickCount() -> UInt32 {
        [CGEventType.leftMouseDown, .rightMouseDown, .otherMouseDown].reduce(0) {
            $0 &+ CGEventSource.counterForEventType(.combinedSessionState, eventType: $1)
        }
    }

    private static func mods(_ flags: CGEventFlags) -> KeyCapture.Mods {
        var mods = KeyCapture.Mods()
        if flags.contains(.maskShift) { mods.insert(.shift) }
        if flags.contains(.maskControl) { mods.insert(.control) }
        if flags.contains(.maskAlternate) { mods.insert(.option) }
        if flags.contains(.maskCommand) { mods.insert(.command) }
        return mods
    }
}
