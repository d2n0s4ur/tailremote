#include "Access.h"
#include <windows.h>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

using tv::Access;
using Result = Access::Result;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL: %s (%s:%d)\n", #cond, __FILE__, __LINE__); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

static const std::string PW = "correct horse";
static std::wstring path;

static bool writeFile(const std::string& text) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0;
    const bool ok = WriteFile(f, text.data(), DWORD(text.size()), &n, nullptr) && n == text.size();
    CloseHandle(f);
    return ok;
}

static std::string readFile() {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return {};
    std::string text(8192, '\0');
    DWORD n = 0;
    ReadFile(f, text.data(), DWORD(text.size()), &n, nullptr);
    CloseHandle(f);
    text.resize(n);
    return text;
}

static int run() {
    CHECK(!Access::passwordValid("1234567") && !Access::passwordValid("\xEB\xB9\x84\xEB\xB0\x80\xEB\xB2\x88\xED\x98\xB8"));
    CHECK(Access::passwordValid("12345678") && !Access::passwordValid("line\nbreak"));
    CHECK(!Access::passwordValid(std::string(257, 'a')));

    std::string kept, brief;
    {
        Access closed; // never opened: no password, and none can be set
        CHECK(!closed.required() && !closed.set(PW));

        Access a;
        a.open(path);
        CHECK(!a.required() && !a.set("short") && !a.required());
        const auto generation = a.generation();
        CHECK(a.set(PW) && a.required() && a.generation() != generation);
        CHECK(a.login("100.64.0.1", "wrong horse", false).result == Result::Wrong);
        kept = a.login("100.64.0.1", PW, true).token;
        brief = a.login("100.64.0.1", PW, false).token;
        CHECK(kept.size() == 64 && brief.size() == 64 && kept != brief);
        CHECK(a.check(kept) && a.check(brief) && !a.check("") && !a.check(std::string(64, 'a')));

        // Neither the password nor a usable cookie is on disk.
        const auto text = readFile();
        CHECK(!text.empty() && text.find(PW) == std::string::npos && text.find(kept) == std::string::npos);
    }

    Access a; // restart: remembered devices stay, others log in again
    a.open(path);
    CHECK(a.required() && a.check(kept) && !a.check(brief));

    // Expiry: 12 idle hours, or 30 days when remembered.
    brief = a.login("100.64.0.1", PW, false).token;
    a.testAdvance(11 * 3600);
    CHECK(a.check(brief));
    a.testAdvance(11 * 3600);
    CHECK(a.check(brief));
    a.testAdvance(13 * 3600);
    CHECK(!a.check(brief) && a.check(kept));
    a.testAdvance(30 * 24 * 3600);
    CHECK(!a.check(kept));

    // Five free guesses, then waits that grow; other devices are not affected.
    for (int i = 0; i < 5; ++i) CHECK(a.login("100.64.0.2", "bad guess", false).result == Result::Wrong);
    const auto limited = a.login("100.64.0.2", PW, false);
    CHECK(limited.result == Result::Limited && limited.retryAfter > 0 && limited.token.empty());
    CHECK(a.login("100.64.0.3", PW, false).result == Result::Ok);
    a.testAdvance(61);
    CHECK(a.login("100.64.0.2", "bad guess", false).result == Result::Wrong);
    a.testAdvance(61);
    CHECK(a.login("100.64.0.2", PW, false).result == Result::Limited);
    a.testAdvance(60);
    CHECK(a.login("100.64.0.2", PW, false).result == Result::Ok);

    // Parallel guesses cannot exceed the limit.
    std::atomic<int> wrong{0}, passed{0};
    for (int round = 0; round < 3; ++round) {
        std::vector<std::thread> threads;
        for (int i = 0; i < 12; ++i) threads.emplace_back([&] {
            const auto result = a.login("100.64.0.9", "not this one", false).result;
            if (result == Result::Wrong) ++wrong;
            if (result == Result::Ok) ++passed;
        });
        for (auto& t : threads) t.join();
    }
    CHECK(passed == 0 && wrong > 0 && wrong <= 5);

    // A new password signs everyone out.
    kept = a.login("100.64.0.3", PW, true).token;
    const auto generation = a.generation();
    CHECK(a.set("another horse") && a.generation() != generation && !a.check(kept));
    CHECK(a.login("100.64.0.3", PW, false).result == Result::Wrong);
    CHECK(a.clear() && !a.required() && GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES);

    // A damaged file keeps the device closed, and can be repaired by setting the password again.
    for (const char* damaged : {"{", "{}", "", R"({"version":1,"iterations":1,"salt":"","hash":""})"}) {
        CHECK(writeFile(damaged));
        Access broken;
        broken.open(path);
        CHECK(broken.required() && broken.login("100.64.0.1", PW, false).result == Result::Error);
    }
    Access repaired;
    repaired.open(path);
    CHECK(repaired.set(PW) && repaired.login("100.64.0.1", PW, false).result == Result::Ok && repaired.clear());
    return 0;
}

int main() {
    wchar_t temp[MAX_PATH]{};
    if (!GetTempPathW(MAX_PATH, temp)) return 1;
    const std::wstring dir = std::wstring(temp) + L"peerseat-access-" + std::to_wstring(GetCurrentProcessId());
    if (!CreateDirectoryW(dir.c_str(), nullptr)) return 1;
    path = dir + L"\\access.json";
    const int rc = run();
    DeleteFileW(path.c_str());
    RemoveDirectoryW(dir.c_str());
    if (rc == 0) std::puts("test_access: PASS");
    return rc;
}
