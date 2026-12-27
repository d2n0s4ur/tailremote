import Foundation
import XCTest
@testable import PeerSeatViewer

final class ViewerTests: XCTestCase {
    private let tab = 48, space = 49, escape = 53, q = 12, v = 9, d = 2, left = 123

    func testOrdinaryKeysAndPasteStayWithTheWebView() {
        var c = KeyCapture()
        for key in [d, tab, space, escape, left] {
            XCTAssertEqual(c.handle(.down, key: key, mods: [], time: 0).verdict, .pass)
            XCTAssertEqual(c.handle(.up, key: key, mods: [], time: 0).verdict, .pass)
        }
        XCTAssertEqual(c.handle(.modifiers, key: 55, mods: .command, time: 0).verdict, .pass)
        XCTAssertEqual(c.handle(.down, key: v, mods: .command, time: 0).verdict, .pass)
        XCTAssertEqual(c.handle(.down, key: d, mods: .control, time: 0).verdict, .pass)
    }

    func testSystemShortcutsAreCapturedUntilReleased() {
        var c = KeyCapture()
        for key in [tab, space, q, d, 20] {
            XCTAssertEqual(c.handle(.down, key: key, mods: .command, time: 0).verdict, .capture)
            XCTAssertEqual(c.handle(.down, key: key, mods: .command, time: 0).verdict, .capture) // repeat
            XCTAssertEqual(c.handle(.up, key: key, mods: [], time: 0).verdict, .capture) // Command let go first
            XCTAssertEqual(c.handle(.up, key: key, mods: [], time: 0).verdict, .pass)
        }
        XCTAssertEqual(c.handle(.down, key: left, mods: .control, time: 0).verdict, .capture)
        XCTAssertEqual(c.handle(.down, key: v, mods: [.command, .option], time: 0).verdict, .capture)
        XCTAssertEqual(c.handle(.down, key: escape, mods: [.command, .option], time: 0).verdict, .pass)
        XCTAssertEqual(c.handle(.down, key: q, mods: [.command, .control], time: 0).verdict, .pass)
        XCTAssertEqual(c.handle(.down, key: 3, mods: [.command, .control], time: 0).verdict, .pass)
    }

    func testTappingControlOptionSwitches() {
        var c = KeyCapture()
        func tap(_ first: KeyCapture.Mods, held: Double = 0.1, clicked: Bool = false) -> Bool {
            _ = c.handle(.modifiers, key: 59, mods: first, time: 1)
            XCTAssertFalse(c.handle(.modifiers, key: 58, mods: [.control, .option], time: 1).toggled)
            let toggled = c.handle(.modifiers, key: 59, mods: first, time: 1 + held, clicked: clicked).toggled
            XCTAssertFalse(c.handle(.modifiers, key: 58, mods: [], time: 1 + held).toggled)
            return toggled
        }
        XCTAssertTrue(tap(.control))
        XCTAssertTrue(c.suspended)
        XCTAssertEqual(c.handle(.down, key: tab, mods: .command, time: 2).verdict, .pass)
        XCTAssertTrue(tap(.option))
        XCTAssertFalse(c.suspended)
        XCTAssertTrue(tap(.control))
        c.reset() // left the viewer and came back
        XCTAssertFalse(c.suspended)
        XCTAssertFalse(tap(.control, held: 2))
        XCTAssertFalse(tap(.control, clicked: true))

        _ = c.handle(.modifiers, key: 59, mods: [.control, .option], time: 5)
        _ = c.handle(.down, key: left, mods: [.control, .option], time: 5)
        _ = c.handle(.up, key: left, mods: [.control, .option], time: 5)
        XCTAssertFalse(c.handle(.modifiers, key: 59, mods: .option, time: 5).toggled)
        _ = c.handle(.modifiers, key: 59, mods: [], time: 5)
        _ = c.handle(.modifiers, key: 59, mods: [.control, .option], time: 6)
        _ = c.handle(.modifiers, key: 55, mods: [.control, .option, .command], time: 6)
        XCTAssertFalse(c.handle(.modifiers, key: 55, mods: [.control, .option], time: 6).toggled)
        XCTAssertFalse(c.suspended)
    }

    func testCodes() {
        XCTAssertEqual(KeyCapture.domCode(tab), "Tab")
        XCTAssertEqual(KeyCapture.domCode(q), "KeyQ")
        XCTAssertEqual(KeyCapture.domCode(23), "Digit5")
        XCTAssertNil(KeyCapture.domCode(55)) // modifiers take the normal path
    }

    func testAddresses() {
        func url(_ text: String) -> String? { Address.normalize(text)?.absoluteString }
        XCTAssertEqual(url(" my-pc.tail1.ts.net. "), "https://my-pc.tail1.ts.net:7443")
        XCTAssertEqual(url("my-pc.ts.net:8443/x"), "https://my-pc.ts.net:8443/x")
        XCTAssertEqual(url("192.168.0.5:7444"), "http://192.168.0.5:7444")
        for bad in ["", "file:///x", "javascript://x", "https://a b/", "https://pc.ts.net@evil.example/"] { XCTAssertNil(url(bad), bad) }
        XCTAssertEqual(Address.origin(of: "HTTPS://Pc.ts.net:7443/a?b"), "https://pc.ts.net:7443")
        XCTAssertEqual(Address.origin(of: "https://pc.ts.net:443/"), Address.origin(of: "https://pc.ts.net"))
        XCTAssertEqual(Address.origin(of: "https://pc.ts.net\\@evil.example/"), "https://pc.ts.net")
    }

    func testStringsAreComplete() {
        for str in Str.allCases {
            XCTAssertEqual(str.translations.count, Str.languages.count, "\(str)")
            XCTAssertTrue(str.translations.allSatisfy { !$0.isEmpty }, "\(str)")
        }
        for str in [Str.title, .connect, .help] {
            XCTAssertTrue(str.translations.allSatisfy { $0.allSatisfy { !"\"'&<".contains($0) } }, "\(str)")
        }
        XCTAssertEqual(Str.languageIndex(["it-IT", "ko-KR"]), 4)
        XCTAssertEqual(Str.languageIndex(["zh-Hant-TW"]), 2)
        XCTAssertEqual(Str.languageIndex(["zh-Hans-CN"]), 1)
        XCTAssertEqual(Str.languageIndex([]), 0)
        XCTAssertTrue(Pages.start(address: "</script>", error: nil).contains(#"\u003c"#))
    }
}
