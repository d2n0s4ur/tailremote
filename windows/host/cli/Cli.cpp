#include "Access.h"
#include "Cli.h"
#include "CliInternal.h"
#include "DirectNetwork.h"
#include "HttpClient.h"
#include "I18n.h"
#include "SettingsStore.h"
#include "Tailnet.h"
#include "WakeOnLAN.h"
#include "updater/Updater.h"
#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>
#include <charconv>
#include <cstdio>

namespace tv {
namespace {
using cli::fail;
using cli::fetchStatus;

std::string utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

void attachParentConsoleIfNeeded() {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE err = GetStdHandle(STD_ERROR_HANDLE);
    auto isRedirected = [](HANDLE h) {
        if (!h || h == INVALID_HANDLE_VALUE) return false;
        DWORD t = GetFileType(h);
        return t == FILE_TYPE_PIPE || t == FILE_TYPE_DISK;
    };
    const bool outRedir = isRedirected(out);
    const bool errRedir = isRedirected(err);
    if (outRedir && errRedir) return;
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE* f = nullptr;
        if (!outRedir) freopen_s(&f, "CONOUT$", "w", stdout);
        if (!errRedir) freopen_s(&f, "CONOUT$", "w", stderr);
    }
}

struct HttpResult {
    DWORD status = 0;
    DWORD winHttpError = 0;
    std::string body;
};

bool isHostNotRunningError(DWORD err) {
    return err == ERROR_WINHTTP_CANNOT_CONNECT;
}

HttpResult localApi(const wchar_t* method, const wchar_t* path, const std::string& body = {}, int receiveTimeoutMs = 3000) {
    std::wstring headers = body.empty()
        ? L"Origin: http://127.0.0.1:17581\r\n"
        : L"Origin: http://127.0.0.1:17581\r\nContent-Type: application/json\r\n";
    if (const std::string localKey = settings::readLocalKey(); !localKey.empty()) {
        headers += settings::kLocalKeyHeaderW;
        headers += L": ";
        headers += i18n::toWide(localKey);
        headers += L"\r\n";
    }
    tv::http::RequestOptions opts;
    opts.method = method;
    opts.path = path;
    opts.headers = headers.c_str();
    opts.body = body;
    opts.maxBytes = 1024 * 1024;
    auto resp = tv::http::requestDirect(L"127.0.0.1", 17581, opts, 1500, 1500, 2000, receiveTimeoutMs);
    HttpResult res;
    res.status = resp.status;
    res.winHttpError = resp.winHttpError;
    res.body = std::move(resp.body);
    return res;
}

void printHelp() {
    std::fputs(
        "PeerSeat - Remote desktop over Tailscale\n"
        "\n"
        "Usage:\n"
        "  peerseat                         Open the PeerSeat desktop window\n"
        "  peerseat start [--headless]      Launch host in background and wait until ready\n"
        "  peerseat stop                    Stop the running PeerSeat host\n"
        "  peerseat status                  Show host status, URL, displays, and online peers\n"
        "  peerseat url                     Print this device's HTTPS remote desktop URL\n"
        "  peerseat update                  Check for updates and install if available\n"
        "  peerseat direct on [--port N]    Enable Direct Network (LAN / VPN) listener\n"
        "  peerseat direct off              Disable Direct Network listener\n"
        "  peerseat direct rotate-token     Generate a new Direct Network passcode\n"
        "  peerseat password set|clear|status\n"
        "                                     Password for devices connecting over Tailscale\n"
        "  peerseat display add [--width W] [--height H] [--hidpi]\n"
        "                                     Create or resize the virtual display\n"
        "  peerseat display remove          Remove the virtual display\n"
        "  peerseat wake <peer|mac>         Send Wake-on-LAN packet to an offline peer or MAC\n"
        "  peerseat --help                  Show this help message\n"
        "\n"
        "Troubleshooting & agent guide: https://github.com/d2n0s4ur/tailremote/blob/main/SKILL.md\n",
        stdout);
    std::fflush(stdout);
}

std::string takeUtf8Line(std::string line) {
    if (line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);
    if (const auto end = line.find_first_of("\r\n"); end != std::string::npos) line.resize(end);
    return line;
}

// Without echo on a console; one line from a pipe or file otherwise. Never taken from the command line,
// where other programs could see it.
bool readPassword(const wchar_t* prompt, std::string& out, bool& console) {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    const DWORD type = in && in != INVALID_HANDLE_VALUE ? GetFileType(in) : FILE_TYPE_UNKNOWN;
    console = type != FILE_TYPE_PIPE && type != FILE_TYPE_DISK;
    constexpr size_t kLimit = 2 * Access::kMaxPassword;
    if (!console) {
        std::string line;
        char c = 0;
        DWORD got = 0;
        while (line.size() <= kLimit && ReadFile(in, &c, 1, &got, nullptr) && got == 1 && c != '\n') line.push_back(c);
        out = takeUtf8Line(std::move(line));
        return true;
    }
    in = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                     OPEN_EXISTING, 0, nullptr);
    if (in == INVALID_HANDLE_VALUE) return false;
    HANDLE screen = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                OPEN_EXISTING, 0, nullptr);
    DWORD mode = 0, written = 0, got = 0;
    wchar_t text[kLimit + 2]{};
    // Without processed input Ctrl+C ends the line as a character, which no password may contain, instead of
    // killing the process with the console's echo still off.
    CONSOLE_READCONSOLE_CONTROL control{sizeof(control), 0, 1u << 3, 0};
    const bool ok = GetConsoleMode(in, &mode) && SetConsoleMode(in, ENABLE_LINE_INPUT) &&
                    WriteConsoleW(screen, prompt, DWORD(wcslen(prompt)), &written, nullptr) &&
                    ReadConsoleW(in, text, DWORD(kLimit), &got, &control);
    if (mode) SetConsoleMode(in, mode);
    WriteConsoleW(screen, L"\r\n", 2, &written, nullptr);
    if (screen != INVALID_HANDLE_VALUE) CloseHandle(screen);
    CloseHandle(in);
    if (ok) out = takeUtf8Line(utf8(std::wstring(text, got)));
    SecureZeroMemory(text, sizeof(text));
    return ok;
}

int applyPassword(const std::string* password) {
    auto doc = MutJsonDoc::object();
    if (password) doc.root().set("password", *password);
    else doc.root().set("clear", true);
    const auto res = localApi(L"POST", L"/api/password", doc.dump(), 15000);
    if (res.status == 0 && isHostNotRunningError(res.winHttpError)) {
        Access access;
        access.open();
        if (!(password ? access.set(*password) : access.clear())) return fail("Could not save the password.");
    } else if (res.status != 200) {
        const auto parsed = JsonDoc::parse(res.body);
        const std::string err = parsed.isObject() ? parsed.root().str("error") : "";
        return fail(err.empty() ? "Could not communicate with PeerSeat host." : err);
    }
    std::fputs(password ? "Password set. Every device must log in again.\n"
                        : "Password removed. Any device on your tailnet can connect.\n", stdout);
    std::fflush(stdout);
    return 0;
}

int runUrl() {
    auto status = fetchStatus();
    if (!status) {
        return fail("PeerSeat is not running. Run `peerseat start` first.");
    }
    auto url = status->root().str("url");
    if (url.empty()) {
        auto reason = status->root().str("networkError");
        return fail(reason.empty() ? "Tailscale HTTPS URL is not ready yet." : reason);
    }
    std::fprintf(stdout, "%s\n", url.c_str());
    std::fflush(stdout);
    return 0;
}

int runUpdate() {
    auto checkRes = localApi(L"POST", L"/api/update/check", R"({"manual":true})", 15000);
    if (checkRes.status == 0) {
        if (isHostNotRunningError(checkRes.winHttpError)) {
            return fail("PeerSeat is not running. Run `peerseat start` first.");
        }
        return fail(checkRes.winHttpError == ERROR_WINHTTP_TIMEOUT
                        ? "Timed out waiting for PeerSeat host to check for updates."
                        : ("Could not communicate with PeerSeat host (WinHTTP error " +
                           std::to_string(checkRes.winHttpError) + ")."));
    }
    auto checkDoc = JsonDoc::parse(checkRes.body);
    if (checkRes.status != 200 || !checkDoc.isObject()) {
        std::string err = checkDoc.isObject() ? checkDoc.root().str("error") : "";
        return fail(err.empty() ? "Could not check for updates." : err);
    }
    auto root = checkDoc.root();
    if (!root.boolean("ok", true)) {
        std::string err = root.str("error");
        return fail(err.empty() ? "Could not check for updates." : err);
    }
    auto updateObj = root["update"];
    std::string current = root.str("currentVersion");
    if (current.empty()) current = updateObj.str("current");
    const bool updateAvailable = root.boolean("updateAvailable", false);
    std::string latest = updateObj.str("available");
    if (!updateAvailable || latest.empty() || latest == current) {
        if (current.empty()) {
            std::fputs("Up to date.\n", stdout);
        } else {
            std::fprintf(stdout, "Up to date (%s).\n", current.c_str());
        }
        std::fflush(stdout);
        return 0;
    }

    std::fprintf(stdout, "Update available: %s -> %s\nDownload: %ls\n", current.c_str(), latest.c_str(),
                 updater::kReleasesUrl);
    std::fflush(stdout);
    return 0;
}

std::optional<int> parseIntStrict(std::string_view s) {
    if (s.empty()) return std::nullopt;
    int v = 0;
    auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc{} || end != s.data() + s.size()) return std::nullopt;
    return v;
}

std::optional<int> intFlag(const std::string& name, const std::vector<std::string>& args) {
    for (size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == name) {
            return parseIntStrict(args[i + 1]);
        }
    }
    return std::nullopt;
}

int runDirect(const std::vector<std::string>& args) {
    if (args.size() < 3) {
        return fail("Usage: peerseat direct on [--port N] | off | rotate-token");
    }
    const std::string& action = args[2];
    auto payloadDoc = MutJsonDoc::object();
    std::optional<bool> setEnabled;
    std::optional<int> setPort;
    bool rotateToken = false;
    if (action == "on") {
        setEnabled = true;
        payloadDoc.root().set("enabled", true);
        if (auto port = intFlag("--port", args)) {
            setPort = *port;
            payloadDoc.root().set("port", *port);
        }
    } else if (action == "off") {
        setEnabled = false;
        payloadDoc.root().set("enabled", false);
    } else if (action == "rotate-token") {
        rotateToken = true;
        payloadDoc.root().set("rotateToken", true);
    } else {
        return fail("Unknown direct subcommand: " + action);
    }

    auto res = localApi(L"POST", L"/api/direct", payloadDoc.dump(), 10000);
    if (res.status == 0) {
        if (!isHostNotRunningError(res.winHttpError)) {
            return fail(res.winHttpError == ERROR_WINHTTP_TIMEOUT
                            ? "Timed out waiting for PeerSeat host to update Direct Network settings."
                            : ("Could not communicate with PeerSeat host (WinHTTP error " +
                               std::to_string(res.winHttpError) + ")."));
        }
        DirectConfig cfg = loadDirectConfig();
        if (setEnabled) cfg.enabled = *setEnabled;
        if (setPort) {
            if (!isValidDirectPort(*setPort))
                return fail("Direct port must be between 1024 and 65535 (excluding 7443 and 17581).");
            cfg.port = static_cast<uint16_t>(*setPort);
        }
        if (rotateToken || (cfg.enabled && cfg.token.empty())) {
            std::string tokErr;
            cfg.token = generateDirectToken(&tokErr);
            if (cfg.token.empty()) return fail(tokErr.empty() ? "Failed to generate random token" : tokErr);
        }
        std::string saveErr;
        if (!saveDirectConfig(cfg, &saveErr)) {
            return fail(saveErr.empty() ? "Could not save Direct Network settings." : saveErr);
        }
        std::fprintf(stdout, "Direct:   %s (port %d; starts on next `peerseat start`)\n",
                     cfg.enabled ? "enabled" : "disabled", cfg.port);
        if (cfg.enabled && !cfg.token.empty()) {
            auto ifaces = listDirectInterfaces();
            if (!ifaces.empty()) {
                std::fputs("URLs:\n", stdout);
                for (const auto& iface : ifaces) {
                    auto u = directShareURL(iface.address, cfg.port, cfg.token);
                    std::fprintf(stdout, "  - %s\n", u.c_str());
                }
            }
        }
        std::fflush(stdout);
        return 0;
    }

    auto parsed = JsonDoc::parse(res.body);
    if (res.status != 200 || !parsed.isObject()) {
        std::string err = parsed.isObject() ? parsed.root().str("error") : "";
        return fail(err.empty() ? "Could not update Direct Network settings." : err);
    }
    bool enabled = parsed.root().boolean("enabled", false);
    int port = parsed.root().i32("port", int(DirectConfig::kDefaultPort));
    std::fprintf(stdout, "Direct:   %s (port %d)\n", enabled ? "enabled" : "disabled", port);
    if (enabled && parsed["urls"].isArray() && parsed["urls"].size() > 0) {
        std::fputs("URLs:\n", stdout);
        parsed["urls"].forEachArray([](JsonVal u) {
            if (u.isString()) std::fprintf(stdout, "  - %s\n", u.str().c_str());
        });
    }
    std::fflush(stdout);
    return 0;
}

int runDisplay(const std::vector<std::string>& args) {
    if (args.size() < 3) {
        return fail("Usage: peerseat display <add|remove> [--width W] [--height H] [--hidpi]");
    }
    const auto& action = args[2];
    if (action == "remove") {
        auto res = localApi(L"DELETE", L"/api/displays/virtual", {}, 15000);
        if (res.status == 0) {
            return fail("PeerSeat is not running. Run `peerseat start` first.");
        }
        auto parsed = JsonDoc::parse(res.body);
        if (res.status != 200) {
            std::string err = parsed.isObject() ? parsed.root().str("error") : "";
            return fail(err.empty() ? "Could not remove virtual display." : err);
        }
        std::fputs("Display:  removed\n", stdout);
        std::fflush(stdout);
        return 0;
    }
    if (action != "add") {
        return fail("Unknown display action `" + action + "`. Expected `add` or `remove`.");
    }

    int width = 1920, height = 1080;
    bool hiDPI = false;
    for (size_t i = 3; i < args.size(); ++i) {
        if (args[i] == "--hidpi") { hiDPI = true; continue; }
        if ((args[i] == "--width" || args[i] == "--height") && i + 1 < args.size()) {
            const bool isW = (args[i] == "--width");
            int val = parseIntStrict(args[++i]).value_or(0);
            if (val < 640 || val > 32768) {
                return fail("Invalid display dimension. Expected an integer between 640 and 32768.");
            }
            if (isW) width = val; else height = val;
        } else {
            return fail("Unknown option `" + args[i] + "`.");
        }
    }

    auto payloadDoc = MutJsonDoc::object();
    payloadDoc.root().set("width", width).set("height", height).set("hiDPI", hiDPI);
    auto res = localApi(L"POST", L"/api/displays", payloadDoc.dump(), 15000);
    if (res.status == 0) {
        return fail("PeerSeat is not running. Run `peerseat start` first.");
    }
    auto parsed = JsonDoc::parse(res.body);
    if (res.status != 200 || !parsed.isObject()) {
        std::string err = parsed.isObject() ? parsed.root().str("error") : "";
        return fail(err.empty() ? "Could not create virtual display." : err);
    }
    std::fprintf(stdout, "Display:  %dx%d (%dx%d px)\n",
                 parsed.root().i32("width", width), parsed.root().i32("height", height),
                 parsed.root().i32("pixelWidth", width), parsed.root().i32("pixelHeight", height));
    std::fflush(stdout);
    return 0;
}

int runWake(const std::vector<std::string>& args) {
    std::string target;
    std::string broadcastOverride;
    for (size_t i = 2; i < args.size(); ++i) {
        const auto& arg = args[i];
        if (arg == "--broadcast") {
            if (i + 1 >= args.size()) return fail("Missing IPv4 address after --broadcast.");
            broadcastOverride = args[++i];
        } else if (arg == "--help" || arg == "-h") {
            std::fputs("Usage: peerseat wake <peer|mac> [--broadcast <ip>]\n", stdout);
            std::fflush(stdout);
            return 0;
        } else if (!arg.empty() && arg[0] == '-') {
            return fail("Unknown flag: " + arg);
        } else if (target.empty()) {
            target = arg;
        } else {
            return fail("Unexpected argument: " + arg);
        }
    }
    if (target.empty()) {
        return fail("Usage: peerseat wake <peer|mac> [--broadcast <ip>]");
    }
    if (!broadcastOverride.empty() && !wol::isValidBroadcastIPv4(broadcastOverride)) {
        return fail("Invalid broadcast IPv4 address: " + broadcastOverride);
    }

    auto cached = wol::findCachedPeer(target);
    auto targetInterfaces = wol::resolveInterfaces(target, cached ? &*cached : nullptr);
    auto rawMac = wol::normalizeMac(target);
    if (targetInterfaces.empty()) {
        if (rawMac) {
            std::string err;
            if (!wol::sendMagicPacket(*rawMac, broadcastOverride, &err)) {
                return fail(err.empty() ? "Could not send Wake-on-LAN packet." : err);
            }
            std::fprintf(stdout, "Wake packet sent via %s (%s).\n", deviceName().c_str(), rawMac->c_str());
            std::fflush(stdout);
            return 0;
        }
        return fail("No cached MAC address found for '" + target +
                    "'. Run `peerseat status` while the peer is online first, or pass a MAC address (XX:XX:XX:XX:XX:XX).");
    }

    std::vector<TailnetPeer> onlinePeers;
    const auto localLans = wol::activeLanInterfaces();
    bool hasLocalMatch = false;
    for (const auto& iface : targetInterfaces) {
        if (wol::matchesSubnet(localLans, iface.subnet, iface.ip)) {
            hasLocalMatch = true;
            break;
        }
    }
    if (!hasLocalMatch) {
        auto ts = readTailnet();
        if (ts.ok()) {
            onlinePeers = availableDesktops(ts.net.peers);
        }
    }

    auto wr = wol::wakeInterfaces(targetInterfaces, broadcastOverride, onlinePeers, deviceName(), &localLans);
    if (!wr.ok) {
        return fail(wr.error.empty() ? "Could not send Wake-on-LAN packet." : wr.error);
    }
    std::fprintf(stdout, "Wake packet sent via %s (%s).\n", wr.via.c_str(), wr.mac.c_str());
    std::fflush(stdout);
    return 0;
}

} // namespace

namespace cli {
int fail(const std::string& msg) {
    std::fprintf(stderr, "Error: %s\n", msg.c_str());
    std::fflush(stderr);
    return 1;
}

std::optional<JsonDoc> fetchStatus() {
    auto res = localApi(L"GET", L"/api/status");
    if (res.status != 200) return std::nullopt;
    auto parsed = JsonDoc::parse(res.body);
    if (!parsed.isObject()) return std::nullopt;
    return parsed;
}
} // namespace cli

std::vector<std::string> commandLineArgs() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::string> out;
    if (argv) {
        out.reserve(argc);
        for (int i = 0; i < argc; ++i) out.push_back(utf8(argv[i]));
        LocalFree(argv);
    }
    return out;
}

bool isCliCommand(const std::vector<std::string>& args) {
    if (args.size() < 2) return false;
    const auto& cmd = args[1];
    return cmd == "start" || cmd == "stop" || cmd == "url" || cmd == "status" ||
           cmd == "update" || cmd == "direct" || cmd == "password" || cmd == "display" || cmd == "wake" ||
           cmd == "help" || cmd == "--help" || cmd == "-h";
}

int cli::runPassword(const std::vector<std::string>& args) {
    const std::string action = args.size() == 3 ? args[2] : std::string{};
    if (action == "clear") return applyPassword(nullptr);
    if (action == "status") {
        Access access;
        access.open();
        std::fputs(access.required() ? "Password: set\n" : "Password: not set\n", stdout);
        std::fflush(stdout);
        return 0;
    }
    if (action != "set") return fail("Usage: peerseat password set | clear | status");
    std::string first, second;
    bool console = false;
    if (!readPassword(L"New password (at least 8 characters): ", first, console) || !Access::passwordValid(first))
        return fail("Use a password of at least 8 characters.");
    if (console && (!readPassword(L"Repeat password: ", second, console) || first != second))
        return fail("The passwords do not match.");
    return applyPassword(&first);
}

int runCli(const std::vector<std::string>& args, bool attachConsole) {
    if (attachConsole) attachParentConsoleIfNeeded();
    SetConsoleOutputCP(CP_UTF8);
    if (args.size() < 2) {
        printHelp();
        return 0;
    }
    const auto& cmd = args[1];
    if (cmd == "help" || cmd == "--help" || cmd == "-h") {
        printHelp();
        return 0;
    }
    if (cmd == "start") return cli::runStart();
    if (cmd == "stop") return cli::runStop();
    if (cmd == "url") return runUrl();
    if (cmd == "status") return cli::runStatus();
    if (cmd == "update") return runUpdate();
    if (cmd == "direct") return runDirect(args);
    if (cmd == "password") return cli::runPassword(args);
    if (cmd == "display") return runDisplay(args);
    if (cmd == "wake") return runWake(args);
    printHelp();
    return 2;
}
} // namespace tv
