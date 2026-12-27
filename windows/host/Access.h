#pragma once

// Optional password for connections over Tailscale. Direct Network has its own passcode.
// Same rules and file format as linux/src/host/tr_access.c.

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace tv {

class Access {
public:
    static constexpr const char* kCookie = "peerseat_session";
    static constexpr size_t kMinPassword = 8;   // characters
    static constexpr size_t kMaxPassword = 256; // UTF-8 bytes
    static constexpr int kRememberSec = 30 * 24 * 3600;

    enum class Result { Ok, Wrong, Limited, Error };
    struct Login {
        Result result = Result::Error;
        std::string token;
        int retryAfter = 0;
    };

    Access() = default;
    ~Access();
    Access(const Access&) = delete;
    Access& operator=(const Access&) = delete;

    // Loads access.json next to settings.json. A missing file means no password; a damaged one blocks
    // every login until the password is set again. Without open() there is no password.
    void open(const std::wstring& pathOverride = {});

    bool required() const;
    // Changes whenever the password does; sessions authorised under an older value must not start.
    uint64_t generation() const { return generation_.load(); }

    static bool passwordValid(std::string_view password);
    bool set(std::string_view password);
    bool clear();
    Login login(const std::string& ip, std::string_view password, bool remember);
    bool check(std::string_view token);

    // Tests only: moves this store's clock forward.
    void testAdvance(uint64_t seconds);

private:
    using Hash = std::array<uint8_t, 32>;
    using Salt = std::array<uint8_t, 16>;
    struct Token {
        Hash hash{};         // SHA-256 of the cookie value
        int64_t expires = 0; // wall clock seconds
        bool remember = false;
    };
    struct Client {
        std::string ip;
        unsigned failures = 0;
        uint64_t last = 0;
        uint64_t blockedUntil = 0;
    };

    uint64_t monoNow() const;
    int64_t wallNow() const;
    bool parse(const std::string& text);
    bool saveLocked(const Salt& salt, const Hash& hash, int iterations, const std::vector<Token>& tokens) const;
    void resetLocked();
    Client& clientLocked(const std::string& ip, uint64_t now);

    mutable std::mutex mutex_;
    std::wstring path_;
    bool opened_ = false;
    bool set_ = false;
    bool damaged_ = false;
    Salt salt_{};
    Hash hash_{};
    int iterations_ = 0;
    std::vector<Token> tokens_;
    std::vector<Client> clients_;
    int hashing_ = 0;
    uint64_t skew_ = 0;
    std::atomic<uint64_t> generation_{1};
};

} // namespace tv
