import Foundation

/// Turns what the user typed (or the PeerSeat window passed) into the address the viewer may open.
/// Same rules as windows/viewer/Address.h.
enum Address {
    /// "https://host:port", lower case. Nil if the text is not a plain http(s) address.
    static func origin(of text: String) -> String? {
        let lower = text.lowercased()
        let scheme: String
        if lower.hasPrefix("https://") { scheme = "https://" } else if lower.hasPrefix("http://") { scheme = "http://" } else { return nil }
        var host = String(lower.dropFirst(scheme.count).prefix { !"/?#\\".contains($0) })
        // Also refuses user:password@host.
        let allowed = Set("abcdefghijklmnopqrstuvwxyz0123456789.-_:[]")
        guard !host.isEmpty, host.allSatisfy(allowed.contains) else { return nil }
        let port = scheme == "https://" ? ":443" : ":80"
        if host.count > port.count, !host.hasPrefix("["), host.hasSuffix(port) { host.removeLast(port.count) }
        return scheme + host
    }

    static func normalize(_ typed: String) -> URL? {
        var text = typed.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !text.isEmpty else { return nil }
        if !text.contains("://") {
            let slash = text.firstIndex(of: "/") ?? text.endIndex
            var host = String(text[..<slash])
            while host.hasSuffix(".") { host.removeLast() }
            if !host.contains(":") { host += ":7443" }
            // LAN / VPN mode is plain HTTP; 7444 is its default port.
            text = (host.hasSuffix(":7444") ? "http://" : "https://") + host + String(text[slash...])
        }
        return origin(of: text) == nil ? nil : URL(string: text)
    }
}
