import AppKit
import WebKit

/// While the remote screen has the keyboard, shortcuts go to the page; otherwise to the menus first.
final class RemoteWindow: NSWindow {
    var menuFirst = true

    override func performKeyEquivalent(with event: NSEvent) -> Bool {
        // Control+Command+F, by position so that it works with any input source.
        if event.type == .keyDown, event.keyCode == 3,
           event.modifierFlags.intersection([.command, .control, .option, .shift]) == [.command, .control] {
            if !event.isARepeat { toggleFullScreen(nil) }
            return true
        }
        if menuFirst, event.type == .keyDown, event.modifierFlags.contains(.command),
           !["c", "v", "x", "a"].contains(event.charactersIgnoringModifiers?.lowercased() ?? ""),
           NSApp.mainMenu?.performKeyEquivalent(with: event) == true {
            return true
        }
        return super.performKeyEquivalent(with: event)
    }
}

/// WKUserContentController keeps its handler alive, so it gets this instead of the window's controller.
@MainActor
private final class MessageRelay: NSObject, WKScriptMessageHandler {
    weak var target: ViewerWindow?

    func userContentController(_ controller: WKUserContentController, didReceive message: WKScriptMessage) {
        guard message.frameInfo.isMainFrame, let text = message.body as? String else { return }
        target?.receive(text, from: message.frameInfo.securityOrigin)
    }
}

/// One window for one device.
@MainActor
final class ViewerWindow: NSObject, NSWindowDelegate, WKNavigationDelegate, WKUIDelegate, WKDownloadDelegate {
    let window: RemoteWindow
    private let webView: WKWebView
    private(set) var origin: String?
    private var address: URL?
    private var showingStart = true
    private(set) var stageFocused = false
    private var lastCrash = Date.distantPast
    private var titleObservation: NSKeyValueObservation?

    var onFocusChange: (() -> Void)?
    var onStageClick: (() -> Void)?
    var onClose: ((ViewerWindow) -> Void)?

    override init() {
        let relay = MessageRelay()
        let configuration = WKWebViewConfiguration()
        configuration.mediaTypesRequiringUserActionForPlayback = []
        configuration.applicationNameForUserAgent = "Version/18.0 Safari/605.1.15"
        configuration.userContentController.add(relay, name: "peerseat")
        configuration.userContentController.addUserScript(
            WKUserScript(source: Pages.bridge, injectionTime: .atDocumentStart, forMainFrameOnly: true)
        )
        webView = WKWebView(frame: NSRect(x: 0, y: 0, width: 1280, height: 800), configuration: configuration)
        window = RemoteWindow(
            contentRect: webView.frame,
            styleMask: [.titled, .closable, .miniaturizable, .resizable],
            backing: .buffered,
            defer: false
        )
        super.init()
        relay.target = self
        webView.navigationDelegate = self
        webView.uiDelegate = self
        webView.autoresizingMask = [.width, .height]
        window.isReleasedWhenClosed = false
        window.collectionBehavior = [.fullScreenPrimary]
        window.contentMinSize = NSSize(width: 480, height: 320)
        window.backgroundColor = .black
        window.contentView = webView
        window.delegate = self
        window.center()
        window.setFrameAutosaveName("Viewer")
        titleObservation = webView.observe(\.title) { [weak self] _, _ in
            DispatchQueue.main.async { self?.updateTitle() }
        }
        updateTitle()
    }

    // MARK: - Pages

    func open(_ url: URL) {
        address = url
        origin = Address.origin(of: url.absoluteString)
        showingStart = false
        setStageFocused(false)
        webView.load(URLRequest(url: url))
    }

    func showStart(error: String? = nil, typed: String? = nil) {
        let last = typed ?? address?.absoluteString ?? UserDefaults.standard.string(forKey: "LastAddress") ?? ""
        origin = nil
        showingStart = true
        setStageFocused(false)
        webView.loadHTMLString(Pages.start(address: last, error: error), baseURL: URL(string: "https://\(Pages.startHost)/"))
    }

    func show() {
        window.makeKeyAndOrderFront(nil)
        window.makeFirstResponder(webView)
    }

    @objc func openInBrowser() {
        if let address { NSWorkspace.shared.open(address) }
    }

    var hasAddress: Bool { address != nil }

    var suspended = false {
        didSet {
            guard suspended != oldValue else { return }
            post(["t": "local", "on": suspended])
            updateTitle()
            updateMenuOrder()
        }
    }

    private func updateTitle() {
        let page = webView.title ?? ""
        var title = page.isEmpty || showingStart ? "PeerSeat Viewer" : page + " Viewer"
        if suspended { title += " [\(Str.keysHere.text)]" }
        window.title = title
    }

    private func updateMenuOrder() { window.menuFirst = !stageFocused || suspended }

    private func setStageFocused(_ on: Bool) {
        guard on != stageFocused else { return }
        stageFocused = on
        updateMenuOrder()
        onFocusChange?()
    }

    // MARK: - Bridge

    fileprivate func receive(_ text: String, from source: WKSecurityOrigin) {
        if showingStart {
            guard source.host == Pages.startHost, text.hasPrefix("open:") else { return }
            let typed = String(text.dropFirst(5)).trimmingCharacters(in: .whitespacesAndNewlines)
            guard let url = Address.normalize(typed) else {
                showStart(error: Str.invalid.text, typed: typed)
                return
            }
            UserDefaults.standard.set(typed, forKey: "LastAddress")
            open(url)
            return
        }
        let port = source.port == 0 ? "" : ":\(source.port)"
        let host = source.host.contains(":") && !source.host.hasPrefix("[") ? "[\(source.host)]" : source.host
        guard Address.origin(of: "\(source.protocol)://\(host)\(port)") == origin else { return }
        switch text {
        case "capture:1": setStageFocused(true)
        case "capture:0": setStageFocused(false)
        case "resume": onStageClick?()
        case "fullscreen:1", "fullscreen:0":
            if window.styleMask.contains(.fullScreen) != (text == "fullscreen:1") { window.toggleFullScreen(nil) }
        default: break
        }
    }

    private func post(_ message: [String: Any]) {
        guard !showingStart, let data = try? JSONSerialization.data(withJSONObject: message) else { return }
        webView.evaluateJavaScript("window.__peerseatViewer?.(\(String(decoding: data, as: UTF8.self)))", completionHandler: nil)
    }

    func sendKey(code: String, mods: Int, down: Bool, isRepeat: Bool, caps: Bool) {
        post(["t": "key", "code": code, "mods": mods, "down": down, "repeat": isRepeat, "caps": caps])
    }

    func releaseKeys() { post(["t": "release"]) }

    func notice(_ text: Str) { post(["t": "notice", "text": text.text + "\n" + Str.noticeHint.text]) }

    // MARK: - Window

    func windowDidBecomeKey(_ notification: Notification) { onFocusChange?() }
    func windowDidResignKey(_ notification: Notification) { onFocusChange?() }
    func windowDidEnterFullScreen(_ notification: Notification) { post(["t": "fullscreen", "on": true]) }
    func windowDidExitFullScreen(_ notification: Notification) { post(["t": "fullscreen", "on": false]) }

    func windowWillClose(_ notification: Notification) {
        setStageFocused(false)
        titleObservation = nil
        webView.navigationDelegate = nil
        webView.uiDelegate = nil
        webView.configuration.userContentController.removeScriptMessageHandler(forName: "peerseat")
        webView.loadHTMLString("", baseURL: nil) // ends the session
        onClose?(self)
    }

    // MARK: - Navigation

    func webView(_ webView: WKWebView, decidePolicyFor action: WKNavigationAction) async -> WKNavigationActionPolicy {
        if action.shouldPerformDownload { return .download }
        guard action.targetFrame?.isMainFrame == true, let url = action.request.url else { return .allow }
        if showingStart ? (url.host == Pages.startHost || url.scheme == "about")
            : (origin != nil && Address.origin(of: url.absoluteString) == origin) {
            return .allow
        }
        if action.navigationType == .linkActivated { openExternally(url) }
        return .cancel
    }

    func webView(_ webView: WKWebView, decidePolicyFor response: WKNavigationResponse) async -> WKNavigationResponsePolicy {
        let disposition = (response.response as? HTTPURLResponse)?.value(forHTTPHeaderField: "Content-Disposition") ?? ""
        let attachment = disposition.lowercased().hasPrefix("attachment")
        return attachment || !response.canShowMIMEType ? .download : .allow
    }

    func webView(_ webView: WKWebView, navigationAction: WKNavigationAction, didBecome download: WKDownload) {
        download.delegate = self
    }

    func webView(_ webView: WKWebView, navigationResponse: WKNavigationResponse, didBecome download: WKDownload) {
        download.delegate = self
    }

    func webView(_ webView: WKWebView, didFailProvisionalNavigation navigation: WKNavigation!, withError error: Error) {
        let error = error as NSError
        // Cancelled, or turned into a download.
        if showingStart || error.code == NSURLErrorCancelled || error.domain == "WebKitErrorDomain" { return }
        showStart(error: Str.offline.text)
    }

    func webView(_ webView: WKWebView, didStartProvisionalNavigation navigation: WKNavigation!) {
        setStageFocused(false) // the new page reports for itself
    }

    func webViewWebContentProcessDidTerminate(_ webView: WKWebView) {
        setStageFocused(false)
        let again = Date().timeIntervalSince(lastCrash) < 60
        lastCrash = Date()
        guard again else {
            webView.reload()
            return
        }
        let alert = NSAlert()
        alert.messageText = Str.crashed.text
        alert.informativeText = Str.crashedHint.text
        alert.addButton(withTitle: Str.openInBrowser.text)
        alert.addButton(withTitle: Str.cancel.text)
        alert.beginSheetModal(for: window) { [weak self] response in
            if response == .alertFirstButtonReturn { self?.openInBrowser() }
            self?.window.close()
        }
    }

    func webView(
        _ webView: WKWebView,
        createWebViewWith configuration: WKWebViewConfiguration,
        for action: WKNavigationAction,
        windowFeatures: WKWindowFeatures
    ) -> WKWebView? {
        if let url = action.request.url { openExternally(url) }
        return nil
    }

    private func openExternally(_ url: URL) {
        if Address.origin(of: url.absoluteString) != nil { NSWorkspace.shared.open(url) }
    }

    func webView(
        _ webView: WKWebView,
        runOpenPanelWith parameters: WKOpenPanelParameters,
        initiatedByFrame frame: WKFrameInfo
    ) async -> [URL]? {
        let panel = NSOpenPanel()
        panel.allowsMultipleSelection = parameters.allowsMultipleSelection
        panel.canChooseDirectories = parameters.allowsDirectories
        return await panel.beginSheetModal(for: window) == .OK ? panel.urls : nil
    }

    // MARK: - Downloads

    func download(
        _ download: WKDownload,
        decideDestinationUsing response: URLResponse,
        suggestedFilename: String
    ) async -> URL? {
        let folder = FileManager.default.urls(for: .downloadsDirectory, in: .userDomainMask).first
            ?? FileManager.default.homeDirectoryForCurrentUser
        let name = (suggestedFilename as NSString).lastPathComponent
        let base = (name as NSString).deletingPathExtension
        let suffix = (name as NSString).pathExtension
        var file = folder.appendingPathComponent(name)
        var number = 2
        while FileManager.default.fileExists(atPath: file.path) {
            file = folder.appendingPathComponent("\(base) \(number)" + (suffix.isEmpty ? "" : ".\(suffix)"))
            number += 1
        }
        return file
    }

    func download(_ download: WKDownload, didFailWithError error: Error, resumeData: Data?) {
        NSAlert(error: error).beginSheetModal(for: window, completionHandler: nil)
    }
}
