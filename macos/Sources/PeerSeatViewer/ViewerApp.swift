import AppKit

@main
enum ViewerMain {
    @MainActor
    static func main() {
        let app = NSApplication.shared
        let delegate = ViewerAppDelegate()
        app.delegate = delegate
        app.setActivationPolicy(.regular)
        withExtendedLifetime(delegate) { app.run() }
    }
}

@MainActor
final class ViewerAppDelegate: NSObject, NSApplicationDelegate, NSMenuItemValidation {
    /// PeerSeat posts this with a device address when the viewer is already running.
    static let openNotification = Notification.Name("io.github.d2n0s4ur.peerseat.viewer.open")

    private var windows: [ViewerWindow] = []
    private let keys = KeyTap()
    private var locked = false
    private var permissionTimer: Timer?
    private var askedThisTime = false
    private var hintShown = false

    func applicationDidFinishLaunching(_ notification: Notification) {
        makeMenu()
        keys.onKey = { [weak self] code, mods, down, isRepeat, caps in
            self?.focused?.sendKey(code: code, mods: mods, down: down, isRepeat: isRepeat, caps: caps)
        }
        keys.onToggle = { [weak self] suspended in
            guard let self else { return }
            for window in self.windows { window.suspended = suspended }
            self.focused?.releaseKeys()
            self.focused?.notice(suspended ? .noticeOff : .noticeOn)
        }
        let center = DistributedNotificationCenter.default()
        center.addObserver(self, selector: #selector(openRequested(_:)), name: Self.openNotification, object: nil,
                           suspensionBehavior: .deliverImmediately)
        center.addObserver(self, selector: #selector(screenLocked), name: Notification.Name("com.apple.screenIsLocked"), object: nil,
                           suspensionBehavior: .deliverImmediately)
        center.addObserver(self, selector: #selector(screenUnlocked), name: Notification.Name("com.apple.screenIsUnlocked"), object: nil,
                           suspensionBehavior: .deliverImmediately)
        if let text = CommandLine.arguments.dropFirst().first(where: { !$0.hasPrefix("-") }) {
            open(text)
        } else {
            newWindow().showStart()
        }
        NSApp.activate(ignoringOtherApps: true)
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }
    func applicationDidBecomeActive(_ notification: Notification) { updateCapture() }
    func applicationDidResignActive(_ notification: Notification) { updateCapture() }

    // MARK: - Windows

    private var focused: ViewerWindow? { windows.first { $0.window.isKeyWindow && $0.stageFocused } }

    private func newWindow() -> ViewerWindow {
        let viewer = ViewerWindow()
        viewer.suspended = keys.suspended
        if let last = windows.last?.window {
            viewer.window.setFrameOrigin(NSPoint(x: last.frame.minX + 24, y: last.frame.minY - 24))
        }
        viewer.onFocusChange = { [weak self] in self?.updateCapture() }
        viewer.onStageClick = { [weak self] in
            guard let self, self.keys.suspended, self.focused != nil else { return }
            self.keys.resume()
        }
        viewer.onClose = { [weak self] closed in
            self?.windows.removeAll { $0 === closed }
            self?.updateCapture()
        }
        windows.append(viewer)
        viewer.show()
        return viewer
    }

    private func open(_ text: String) {
        guard let url = Address.normalize(text) else {
            newWindow().showStart(error: Str.badAddress.text)
            return
        }
        let origin = Address.origin(of: url.absoluteString)
        if let existing = windows.first(where: { $0.origin == origin }) {
            existing.window.deminiaturize(nil)
            existing.show()
        } else {
            newWindow().open(url)
        }
    }

    @objc private func openRequested(_ notification: Notification) {
        guard let text = notification.object as? String else { return }
        open(text)
        NSApp.activate(ignoringOtherApps: true)
    }

    @objc private func newConnection() { newWindow().showStart() }

    @objc private func openInBrowser() { windows.first { $0.window.isKeyWindow }?.openInBrowser() }

    // MARK: - System keys

    @objc private func screenLocked() { locked = true; updateCapture() }
    @objc private func screenUnlocked() { locked = false; updateCapture() }

    private var lastFocused: ViewerWindow?

    private func updateCapture() {
        let current = NSApp.isActive && !locked ? focused : nil
        if lastFocused !== current { lastFocused?.releaseKeys() }
        lastFocused = current
        keys.setActive(current != nil)
        guard let current else { return }
        if !KeyTap.isAllowed {
            if !askedThisTime, !UserDefaults.standard.bool(forKey: "AskedForKeys") { askForKeys() }
        } else if !hintShown {
            hintShown = true
            let shown = UserDefaults.standard.integer(forKey: "HintShown")
            guard shown < 3 else { return }
            UserDefaults.standard.set(shown + 1, forKey: "HintShown")
            current.notice(keys.suspended ? .noticeOff : .noticeOn)
        }
    }

    @objc private func askForKeys() {
        guard let window = NSApp.keyWindow else { return }
        askedThisTime = true
        UserDefaults.standard.set(true, forKey: "AskedForKeys")
        let alert = NSAlert()
        alert.messageText = Str.permissionTitle.text
        alert.informativeText = Str.permissionBody.text
        alert.addButton(withTitle: Str.openSettings.text)
        alert.addButton(withTitle: Str.notNow.text)
        alert.beginSheetModal(for: window) { [weak self] response in
            guard response == .alertFirstButtonReturn else { return }
            // Also puts the app into the list, switched off.
            _ = AXIsProcessTrustedWithOptions(["AXTrustedCheckOptionPrompt": true] as CFDictionary)
            if let url = URL(string: "x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility") {
                NSWorkspace.shared.open(url)
            }
            self?.waitForPermission()
        }
    }

    private func waitForPermission() {
        permissionTimer?.invalidate()
        permissionTimer = Timer.scheduledTimer(
            timeInterval: 1, target: self, selector: #selector(checkPermission), userInfo: nil, repeats: true
        )
    }

    @objc private func checkPermission() {
        guard KeyTap.isAllowed else { return }
        permissionTimer?.invalidate()
        permissionTimer = nil
        updateCapture()
    }

    // MARK: - Menu

    func validateMenuItem(_ item: NSMenuItem) -> Bool {
        switch item.action {
        case #selector(askForKeys): return !KeyTap.isAllowed && NSApp.keyWindow != nil
        case #selector(openInBrowser): return windows.contains { $0.window.isKeyWindow && $0.hasAddress }
        default: return true
        }
    }

    private func makeMenu() {
        let main = NSMenu()
        func submenu(_ title: String, _ items: [NSMenuItem]) {
            let item = NSMenuItem()
            let menu = NSMenu(title: title)
            for entry in items { menu.addItem(entry) }
            item.submenu = menu
            main.addItem(item)
        }
        func item(_ text: Str, _ action: Selector, _ key: String = "", target: AnyObject? = nil) -> NSMenuItem {
            let item = NSMenuItem(title: text.text, action: action, keyEquivalent: key)
            item.target = target
            return item
        }
        submenu("PeerSeat Viewer", [
            item(.newConnection, #selector(newConnection), "n", target: self),
            item(.openInBrowser, #selector(openInBrowser), target: self),
            item(.allowKeys, #selector(askForKeys), target: self),
            .separator(),
            item(.quit, #selector(NSApplication.terminate(_:)), "q")
        ])
        submenu(Str.edit.text, [
            item(.cut, #selector(NSText.cut(_:)), "x"),
            item(.copy, #selector(NSText.copy(_:)), "c"),
            item(.paste, #selector(NSText.paste(_:)), "v"),
            item(.selectAll, #selector(NSText.selectAll(_:)), "a")
        ])
        let fullScreen = item(.fullScreen, #selector(NSWindow.toggleFullScreen(_:)), "f")
        fullScreen.keyEquivalentModifierMask = [.command, .control]
        submenu(Str.window.text, [
            item(.close, #selector(NSWindow.performClose(_:)), "w"),
            item(.minimize, #selector(NSWindow.performMiniaturize(_:)), "m"),
            fullScreen
        ])
        NSApp.mainMenu = main
    }
}
