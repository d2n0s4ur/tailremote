import Foundation
import XCTest
@testable import TailRemote

final class PasswordStoreTests: XCTestCase {
    private let password = "correct horse"
    private var url: URL!

    override func setUpWithError() throws {
        let dir = FileManager.default.temporaryDirectory.appendingPathComponent("PeerSeat-password-\(UUID())")
        try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        url = dir.appendingPathComponent("access.json")
    }

    override func tearDown() {
        try? FileManager.default.removeItem(at: url.deletingLastPathComponent())
    }

    private func token(_ store: PasswordStore, ip: String = "100.64.0.1", remember: Bool = false) throws -> String {
        guard case .ok(let token) = store.login(ip: ip, password: password, remember: remember) else {
            throw PlatformError("login failed", status: 401)
        }
        return token
    }

    func testValidation() {
        XCTAssertFalse(PasswordStore.isValid("1234567"))
        XCTAssertFalse(PasswordStore.isValid("비밀번호"))
        XCTAssertTrue(PasswordStore.isValid("비밀번호여덟글자"))
        // Decomposed Hangul counts as the letters it shows, not as its parts.
        XCTAssertFalse(PasswordStore.isValid("비밀번호".decomposedStringWithCanonicalMapping))
        XCTAssertFalse(PasswordStore.isValid("line\nbreak"))
        XCTAssertFalse(PasswordStore.isValid(String(repeating: "a", count: 257)))
    }

    func testTokensSurviveRestartOnlyWhenRemembered() throws {
        let store = PasswordStore(url: url)
        XCTAssertFalse(store.required)
        XCTAssertFalse(store.set("short"))
        let generation = store.generation
        XCTAssertTrue(store.set(password))
        XCTAssertTrue(store.required)
        XCTAssertNotEqual(store.generation, generation)
        let mode = try FileManager.default.attributesOfItem(atPath: url.path)[.posixPermissions] as? NSNumber
        XCTAssertEqual(mode?.intValue, 0o600)

        XCTAssertEqual(store.login(ip: "100.64.0.1", password: "wrong horse", remember: false), .wrong)
        let kept = try token(store, remember: true)
        let brief = try token(store)
        XCTAssertTrue(store.check(kept))
        XCTAssertTrue(store.check(brief))
        XCTAssertFalse(store.check(""))
        XCTAssertFalse(store.check(String(repeating: "a", count: 64)))
        let text = try String(contentsOf: url, encoding: .utf8)
        XCTAssertFalse(text.contains(password))
        XCTAssertFalse(text.contains(kept))

        let restarted = PasswordStore(url: url)
        XCTAssertTrue(restarted.check(kept))
        XCTAssertFalse(restarted.check(brief))

        let session = try token(restarted)
        restarted.testAdvance(11 * 3600)
        XCTAssertTrue(restarted.check(session))
        restarted.testAdvance(13 * 3600)
        XCTAssertFalse(restarted.check(session))
        XCTAssertTrue(restarted.check(kept))
        restarted.testAdvance(30 * 24 * 3600)
        XCTAssertFalse(restarted.check(kept))
    }

    func testWaitsGrowPerDevice() throws {
        let store = PasswordStore(url: url)
        XCTAssertTrue(store.set(password))
        for _ in 0..<5 {
            XCTAssertEqual(store.login(ip: "100.64.0.2", password: "bad guess", remember: false), .wrong)
        }
        func limited() -> Bool {
            if case .limited(let wait) = store.login(ip: "100.64.0.2", password: password, remember: false) { return wait > 0 }
            return false
        }
        XCTAssertTrue(limited())
        _ = try token(store, ip: "100.64.0.3")
        store.testAdvance(61)
        XCTAssertEqual(store.login(ip: "100.64.0.2", password: "bad guess", remember: false), .wrong)
        store.testAdvance(61)
        XCTAssertTrue(limited())
        store.testAdvance(60)
        _ = try token(store, ip: "100.64.0.2")
    }

    func testChangingThePasswordSignsEveryoneOut() throws {
        let store = PasswordStore(url: url)
        XCTAssertTrue(store.set("비밀번호여덟글자"))
        guard case .ok(let old) = store.login(
            ip: "100.64.0.1", password: "비밀번호여덟글자".decomposedStringWithCanonicalMapping, remember: true
        ) else { return XCTFail("The same Hangul must match however it is encoded") }
        let generation = store.generation
        XCTAssertTrue(store.set(password))
        XCTAssertNotEqual(store.generation, generation)
        XCTAssertFalse(store.check(old))
        XCTAssertTrue(store.clear())
        XCTAssertFalse(store.required)
        XCTAssertFalse(FileManager.default.fileExists(atPath: url.path))
    }

    func testDamagedFileKeepsTheDeviceClosed() throws {
        for damaged in ["{", "{}", "", #"{"version":1,"iterations":1,"salt":"","hash":""}"#] {
            try Data(damaged.utf8).write(to: url)
            let store = PasswordStore(url: url)
            XCTAssertTrue(store.required)
            XCTAssertEqual(store.login(ip: "100.64.0.1", password: password, remember: false), .error)
        }
        let store = PasswordStore(url: url)
        XCTAssertTrue(store.set(password))
        _ = try token(store)
    }

    /// The same file must work on Linux, Windows and macOS (PBKDF2-HMAC-SHA256).
    func testReadsAFileWrittenByLinux() throws {
        try Data(Self.linuxFile.utf8).write(to: url)
        _ = try token(PasswordStore(url: url))
    }
    private static let linuxFile = #"""
    {"version": 1, "iterations": 600000, "salt": "5ea55c1c59f5c87dc8087a327e4abee1",
     "hash": "e4eb1282db6684c87a4fff03fd38270c08934fc68c3366f8d3cf85850ac2ba67", "tokens": []}
    """#
}
