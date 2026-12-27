import CommonCrypto
import Darwin
import Foundation

/// Optional password for connections over Tailscale. Direct Network has its own passcode.
/// Same rules and file format as linux/src/host/tr_access.c.
final class PasswordStore: @unchecked Sendable {
    static let cookieName = "peerseat_session"
    static let minCharacters = 8
    static let maxBytes = 256
    static let rememberSeconds: Int64 = 30 * 24 * 3600

    enum LoginResult: Equatable {
        case ok(token: String)
        case wrong
        case limited(retryAfter: Int)
        case error
    }

    private static let iterations = 600_000
    private static let maxTokens = 64
    private static let maxClients = 64
    private static let maxHashing = 2          // password checks running at once
    private static let freeFailures = 5        // wrong passwords before the first wait
    private static let firstWait: Int64 = 60
    private static let maxWait: Int64 = 900
    private static let forgetAfter: Int64 = 3600
    private static let sessionIdle: Int64 = 12 * 3600

    private struct Token {
        var hash: [UInt8]    // SHA-256 of the cookie value
        var expires: Int64   // wall clock seconds
        var remember: Bool
    }

    private struct Client {
        var failures = 0
        var last: Int64
        var blockedUntil: Int64 = 0
    }

    private let lock = NSLock()
    private let url: URL
    private var isSet = false
    private var damaged = false
    private var salt: [UInt8] = []
    private var hash: [UInt8] = []
    private var rounds = PasswordStore.iterations
    private var tokens: [Token] = []
    private var clients: [String: Client] = [:]
    private var hashing = 0
    private var skew: Int64 = 0
    private var currentGeneration: UInt64 = 1

    static var defaultURL: URL {
        SettingsStore.defaultURL
            .deletingLastPathComponent()
            .appendingPathComponent("access.json")
    }

    /// A missing file means no password. A damaged one blocks every login until the password is set again.
    init(url: URL) {
        self.url = url
        switch Self.readFile(url) {
        case .missing:
            break
        case .unreadable:
            isSet = true
            damaged = true
        case .data(let data):
            isSet = true
            damaged = !parse(data)
        }
    }

    var required: Bool { lock.withLock { isSet } }

    /// Changes whenever the password does; sessions authorised under an older value must not start.
    var generation: UInt64 { lock.withLock { currentGeneration } }

    /// Keyboards can send the same Hangul or accented letter as different code points.
    static func normalize(_ password: String) -> String { password.precomposedStringWithCanonicalMapping }

    static func isValid(_ password: String) -> Bool {
        let scalars = normalize(password).unicodeScalars
        return scalars.count >= minCharacters
            && scalars.allSatisfy { $0.value >= 0x20 && $0.value != 0x7F }
            && normalize(password).utf8.count <= maxBytes
    }

    /// Runs the slow hashing work away from the caller's thread.
    static func run<T: Sendable>(_ operation: @escaping @Sendable () -> T) async -> T {
        await withCheckedContinuation { continuation in
            DispatchQueue.global(qos: .userInitiated).async { continuation.resume(returning: operation()) }
        }
    }

    func set(_ password: String) -> Bool {
        guard Self.isValid(password) else { return false }
        let newSalt = Self.randomBytes(16)
        guard let newHash = Self.derive(password, salt: newSalt, rounds: Self.iterations) else { return false }
        return lock.withLock {
            guard save(salt: newSalt, hash: newHash, rounds: Self.iterations, tokens: []) else { return false }
            salt = newSalt
            hash = newHash
            rounds = Self.iterations
            isSet = true
            reset()
            return true
        }
    }

    func clear() -> Bool {
        lock.withLock {
            guard Darwin.unlink(url.path) == 0 || errno == ENOENT else { return false }
            isSet = false
            reset()
            return true
        }
    }

    func login(ip: String, password: String, remember: Bool) -> LoginResult {
        guard Self.normalize(password).utf8.count <= Self.maxBytes else { return .wrong }
        enum Start {
            case refuse(LoginResult)
            case check(salt: [UInt8], hash: [UInt8], rounds: Int, generation: UInt64)
        }
        let start: Start = lock.withLock {
            guard isSet, !damaged else { return .refuse(.error) }
            let now = monotonicNow()
            var client = clientState(ip, now: now)
            if now < client.blockedUntil { return .refuse(.limited(retryAfter: Int(client.blockedUntil - now))) }
            if hashing >= Self.maxHashing { return .refuse(.limited(retryAfter: 1)) }
            // Counted before checking, so parallel guesses cannot slip past the limit.
            client.last = now
            client.failures += 1
            if client.failures >= Self.freeFailures {
                let doublings = client.failures - Self.freeFailures
                client.blockedUntil = now + (doublings >= 4 ? Self.maxWait : Self.firstWait << Int64(doublings))
            }
            clients[ip] = client
            hashing += 1
            return .check(salt: salt, hash: hash, rounds: rounds, generation: currentGeneration)
        }
        guard case .check(let salt, let want, let rounds, let generation) = start else {
            if case .refuse(let result) = start { return result }
            return .error
        }

        let got = Self.derive(password, salt: salt, rounds: rounds)
        let token = Self.hex(Self.randomBytes(32))
        let tokenHash = Self.sha256(token)
        return lock.withLock {
            hashing -= 1
            guard let got else { return .error }
            guard Self.same(got, want), generation == currentGeneration else { return .wrong }
            clients[ip] = nil
            let now = wallNow()
            tokens.removeAll { $0.expires <= now }
            if tokens.count >= Self.maxTokens,
               let oldest = tokens.indices.min(by: { tokens[$0].expires < tokens[$1].expires }) {
                tokens.remove(at: oldest)
            }
            tokens.append(Token(hash: tokenHash, expires: now + (remember ? Self.rememberSeconds : Self.sessionIdle),
                                remember: remember))
            // If this fails the device only has to log in again after a restart.
            if remember { _ = save(salt: self.salt, hash: hash, rounds: self.rounds, tokens: tokens) }
            return .ok(token: token)
        }
    }

    func check(_ token: String) -> Bool {
        guard token.utf8.count == 64 else { return false }
        let wanted = Self.sha256(token)
        return lock.withLock {
            guard isSet, !damaged else { return false }
            let now = wallNow()
            guard let index = tokens.firstIndex(where: { $0.expires > now && Self.same($0.hash, wanted) }) else {
                return false
            }
            if !tokens[index].remember { tokens[index].expires = now + Self.sessionIdle }
            return true
        }
    }

    /// Tests only: moves this store's clock forward.
    func testAdvance(_ seconds: Int64) { lock.withLock { skew += seconds } }

    // MARK: - Locked helpers

    private func reset() {
        tokens = []
        clients = [:]
        damaged = false
        currentGeneration += 1
    }

    private func clientState(_ ip: String, now: Int64) -> Client {
        clients = clients.filter { now - $0.value.last < Self.forgetAfter }
        if let known = clients[ip] { return known }
        if clients.count >= Self.maxClients, let oldest = clients.min(by: { $0.value.last < $1.value.last })?.key {
            clients[oldest] = nil
        }
        return Client(last: now)
    }

    private func monotonicNow() -> Int64 {
        var ts = timespec()
        clock_gettime(CLOCK_MONOTONIC, &ts)
        return Int64(ts.tv_sec) + skew
    }

    private func wallNow() -> Int64 { Int64(Date().timeIntervalSince1970) + skew }

    // MARK: - File

    private enum FileContent {
        case missing
        case unreadable
        case data(Data)
    }

    private static func readFile(_ url: URL) -> FileContent {
        let fd = Darwin.open(url.path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC)
        guard fd >= 0 else { return errno == ENOENT ? .missing : .unreadable }
        defer { _ = Darwin.close(fd) }
        var info = stat()
        guard fstat(fd, &info) == 0, (info.st_mode & S_IFMT) == S_IFREG, info.st_uid == geteuid(),
              info.st_size > 0, info.st_size <= 65536 else { return .unreadable }
        _ = fchmod(fd, 0o600)
        let size = Int(info.st_size)
        var bytes = [UInt8](repeating: 0, count: size)
        var total = 0
        while total < size {
            let n = bytes.withUnsafeMutableBytes { Darwin.read(fd, $0.baseAddress! + total, size - total) }
            if n < 0 && errno == EINTR { continue }
            guard n > 0 else { return .unreadable }
            total += n
        }
        return .data(Data(bytes))
    }

    private func parse(_ data: Data) -> Bool {
        guard let root = try? JSONSerialization.jsonObject(with: data) as? [String: Any],
              (root["version"] as? NSNumber)?.intValue == 1,
              let rounds = (root["iterations"] as? NSNumber)?.intValue, (100_000...10_000_000).contains(rounds),
              let salt = Self.unhex(root["salt"], count: 16),
              let hash = Self.unhex(root["hash"], count: 32) else { return false }
        self.salt = salt
        self.hash = hash
        self.rounds = rounds
        let now = wallNow()
        for item in (root["tokens"] as? [[String: Any]] ?? []) where tokens.count < Self.maxTokens {
            guard let expires = (item["expires"] as? NSNumber)?.int64Value, expires > now,
                  let hash = Self.unhex(item["hash"], count: 32) else { continue }
            tokens.append(Token(hash: hash, expires: expires, remember: true))
        }
        return true
    }

    private func save(salt: [UInt8], hash: [UInt8], rounds: Int, tokens: [Token]) -> Bool {
        let now = wallNow()
        let kept: [[String: Any]] = tokens.filter { $0.remember && $0.expires > now }
            .map { ["hash": Self.hex($0.hash), "expires": $0.expires] }
        let root: [String: Any] = [
            "version": 1, "iterations": rounds, "salt": Self.hex(salt), "hash": Self.hex(hash), "tokens": kept
        ]
        do {
            try FileManager.default.createDirectory(
                at: url.deletingLastPathComponent(),
                withIntermediateDirectories: true,
                attributes: [.posixPermissions: 0o700]
            )
            try writeAtomicPrivateFile(try JSONSerialization.data(withJSONObject: root), to: url)
            return true
        } catch {
            return false
        }
    }

    // MARK: - Crypto

    private static func randomBytes(_ count: Int) -> [UInt8] {
        var generator = SystemRandomNumberGenerator() // cryptographically secure on Apple platforms
        return (0..<count).map { _ in UInt8.random(in: .min ... .max, using: &generator) }
    }

    private static func derive(_ password: String, salt: [UInt8], rounds: Int) -> [UInt8]? {
        let text = normalize(password).utf8.map { CChar(bitPattern: $0) }
        var out = [UInt8](repeating: 0, count: 32)
        let status = CCKeyDerivationPBKDF(
            CCPBKDFAlgorithm(kCCPBKDF2), text, text.count, salt, salt.count,
            CCPseudoRandomAlgorithm(kCCPRFHmacAlgSHA256), UInt32(rounds), &out, out.count
        )
        return status == Int32(kCCSuccess) ? out : nil
    }

    private static func sha256(_ text: String) -> [UInt8] {
        let bytes = Array(text.utf8)
        var out = [UInt8](repeating: 0, count: 32)
        _ = CC_SHA256(bytes, CC_LONG(bytes.count), &out)
        return out
    }

    private static func same(_ a: [UInt8], _ b: [UInt8]) -> Bool {
        guard a.count == b.count else { return false }
        return zip(a, b).reduce(UInt8(0)) { $0 | ($1.0 ^ $1.1) } == 0
    }

    private static func hex(_ bytes: [UInt8]) -> String {
        let digits = Array("0123456789abcdef".utf8)
        return String(decoding: bytes.flatMap { [digits[Int($0 >> 4)], digits[Int($0 & 15)]] }, as: UTF8.self)
    }

    private static func unhex(_ value: Any?, count: Int) -> [UInt8]? {
        guard let text = value as? String else { return nil }
        let digits = text.utf8.compactMap { c -> UInt8? in
            switch c {
            case 0x30...0x39: return c - 0x30
            case 0x61...0x66: return c - 0x61 + 10
            default: return nil
            }
        }
        guard digits.count == count * 2, text.utf8.count == count * 2 else { return nil }
        return stride(from: 0, to: digits.count, by: 2).map { digits[$0] << 4 | digits[$0 + 1] }
    }
}

// MARK: - Login over HTTP

struct PasswordChanged: Error {}

extension HostResponse {
    static func passwordRequired(_ message: String = "Password required.") -> HostResponse {
        .error(message, status: 401, code: "password-required", authRequired: true)
    }
}

extension PasswordStore {
    /// What a device may ask before logging in: discovery, wake relay, and ending its own connection.
    static func isAllowedWithoutLogin(_ request: HTTPRequest) -> Bool {
        guard request.path.hasPrefix("/api/") else { return true }
        switch (request.method, request.path) {
        case ("GET", "/api/device"), ("GET", "/api/control-state"), ("POST", "/api/control-state"),
             ("POST", "/api/wake"):
            return true
        default:
            return false
        }
    }

    func isLoggedIn(_ request: HTTPRequest) -> Bool {
        guard required else { return true }
        for part in (request.headers["cookie"] ?? "").split(separator: ";") {
            let pair = part.trimmingCharacters(in: .whitespaces)
            if pair.hasPrefix(Self.cookieName + "=") {
                return check(String(pair.dropFirst(Self.cookieName.count + 1)))
            }
        }
        return false
    }

    func handleLogin(_ request: HTTPRequest, ip: String) async -> HostResponse {
        guard let data = try? await request.readBodyData(maxBytes: 4096),
              let body = try? JSONObject.decode(data) else {
            return .error("Invalid request body.", status: 400)
        }
        let password = body["password"] as? String ?? ""
        let remember = JSONObject.bool(body, "remember") == true
        switch await Self.run({ self.login(ip: ip, password: password, remember: remember) }) {
        case .ok(let token):
            var cookie = "\(Self.cookieName)=\(token); HttpOnly; Secure; SameSite=Strict; Path=/"
            if remember { cookie += "; Max-Age=\(Self.rememberSeconds)" }
            return HostResponse(status: 200, type: "application/json", body: Data("{}".utf8),
                                extraHeaders: ["Set-Cookie": cookie])
        case .wrong:
            return .error("Incorrect password.", status: 401, code: "password-wrong", authRequired: true)
        case .limited(let retryAfter):
            return .error("Too many wrong passwords. Try again later.", status: 429, code: "password-limited",
                          authRequired: true, extraHeaders: ["Retry-After": String(retryAfter)])
        case .error:
            return .error("The password on this device must be set again.", status: 503, code: "password-error",
                          authRequired: true)
        }
    }
}
