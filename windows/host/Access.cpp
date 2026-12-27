#include "Access.h"
#include "Json.h"
#include "SettingsStore.h"
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <ctime>

namespace tv {
namespace {
constexpr int kIterations = 600000;
constexpr size_t kMaxTokens = 64;
constexpr size_t kMaxClients = 64;
constexpr int kMaxHashing = 2;         // password checks running at once
constexpr unsigned kFreeFailures = 5;  // wrong passwords before the first wait
constexpr int kFirstWaitSec = 60;
constexpr int kMaxWaitSec = 900;
constexpr uint64_t kForgetSec = 3600;  // failures are forgotten after this long without one
constexpr int kSessionIdleSec = 12 * 3600;

template <size_t N>
bool randomBytes(std::array<uint8_t, N>& out) {
    return BCryptGenRandom(nullptr, out.data(), ULONG(N), BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
}

template <size_t N>
std::string toHex(const std::array<uint8_t, N>& in) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out;
    out.reserve(N * 2);
    for (uint8_t b : in) {
        out.push_back(kDigits[b >> 4]);
        out.push_back(kDigits[b & 15]);
    }
    return out;
}

template <size_t N>
bool fromHex(const std::string& in, std::array<uint8_t, N>& out) {
    if (in.size() != N * 2) return false;
    for (size_t i = 0; i < in.size(); ++i) {
        const char c = in[i];
        int v = 0;
        if (c >= '0' && c <= '9') v = c - '0';
        else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
        else return false;
        out[i / 2] = uint8_t((i & 1) ? (out[i / 2] | v) : (v << 4));
    }
    return true;
}

bool sameHash(const std::array<uint8_t, 32>& a, const std::array<uint8_t, 32>& b) {
    unsigned diff = 0;
    for (size_t i = 0; i < a.size(); ++i) diff |= unsigned(a[i] ^ b[i]);
    return diff == 0;
}

PUCHAR bytes(std::string_view s) { return reinterpret_cast<PUCHAR>(const_cast<char*>(s.data())); }

bool sha256(std::string_view text, std::array<uint8_t, 32>& out) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return false;
    const bool ok = BCryptHash(alg, nullptr, 0, bytes(text), ULONG(text.size()), out.data(), ULONG(out.size())) == 0;
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

bool derive(std::string_view password, const std::array<uint8_t, 16>& salt, int iterations,
            std::array<uint8_t, 32>& out) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG) != 0)
        return false;
    const bool ok = BCryptDeriveKeyPBKDF2(alg, bytes(password), ULONG(password.size()),
                                          const_cast<PUCHAR>(salt.data()), ULONG(salt.size()),
                                          ULONGLONG(iterations), out.data(), ULONG(out.size()), 0) == 0;
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}
} // namespace

Access::~Access() {
    SecureZeroMemory(hash_.data(), hash_.size());
}

uint64_t Access::monoNow() const { return GetTickCount64() / 1000 + skew_; }
int64_t Access::wallNow() const { return int64_t(std::time(nullptr)) + int64_t(skew_); }

bool Access::parse(const std::string& text) {
    const auto doc = JsonDoc::parse(text);
    if (!doc.isObject() || doc.root().i64("version") != 1) return false;
    const auto root = doc.root();
    const int64_t iterations = root.i64("iterations");
    if (iterations < 100000 || iterations > 10000000 || !fromHex(root.str("salt"), salt_) ||
        !fromHex(root.str("hash"), hash_)) return false;
    iterations_ = int(iterations);
    root["tokens"].forEachArray([&](JsonVal item) {
        Token t;
        t.expires = item.i64("expires");
        t.remember = true;
        if (tokens_.size() < kMaxTokens && t.expires > wallNow() && fromHex(item.str("hash"), t.hash))
            tokens_.push_back(t);
    });
    return true;
}

void Access::open(const std::wstring& pathOverride) {
    std::lock_guard lock(mutex_);
    path_ = pathOverride;
    opened_ = true;
    tokens_.clear();
    std::string text;
    const auto state = settings::readAccessFile(text, path_);
    set_ = state != settings::FileState::Missing;
    damaged_ = set_ && (state != settings::FileState::Ok || !parse(text));
}

bool Access::saveLocked(const Salt& salt, const Hash& hash, int iterations, const std::vector<Token>& tokens) const {
    auto doc = MutJsonDoc::object();
    auto root = doc.root();
    root.set("version", 1).set("iterations", iterations).set("salt", toHex(salt)).set("hash", toHex(hash));
    auto list = root.addArr("tokens");
    for (const auto& t : tokens) {
        if (!t.remember || t.expires <= wallNow()) continue;
        list.pushObj().set("hash", toHex(t.hash)).set("expires", t.expires);
    }
    return settings::writeAccessFile(doc.dump(), path_);
}

bool Access::required() const {
    std::lock_guard lock(mutex_);
    return set_;
}

bool Access::passwordValid(std::string_view password) {
    if (password.size() > kMaxPassword) return false;
    size_t characters = 0;
    for (const char raw : password) {
        const auto c = static_cast<unsigned char>(raw);
        if (c < 0x20 || c == 0x7F) return false;
        if ((c & 0xC0) != 0x80) ++characters;
    }
    return characters >= kMinPassword;
}

void Access::resetLocked() {
    tokens_.clear();
    clients_.clear();
    damaged_ = false;
    ++generation_;
}

bool Access::set(std::string_view password) {
    Salt salt{};
    Hash hash{};
    if (!passwordValid(password) || !randomBytes(salt) || !derive(password, salt, kIterations, hash)) return false;
    std::lock_guard lock(mutex_);
    const bool ok = opened_ && saveLocked(salt, hash, kIterations, {});
    if (ok) {
        salt_ = salt;
        hash_ = hash;
        iterations_ = kIterations;
        set_ = true;
        resetLocked();
    }
    SecureZeroMemory(hash.data(), hash.size());
    return ok;
}

bool Access::clear() {
    std::lock_guard lock(mutex_);
    if (!opened_ || !settings::removeAccessFile(path_)) return false;
    set_ = false;
    resetLocked();
    return true;
}

Access::Client& Access::clientLocked(const std::string& ip, uint64_t now) {
    std::erase_if(clients_, [&](const Client& c) { return now - c.last >= kForgetSec; });
    for (auto& c : clients_)
        if (c.ip == ip) return c;
    if (clients_.size() >= kMaxClients) {
        clients_.erase(std::min_element(clients_.begin(), clients_.end(),
                                        [](const Client& a, const Client& b) { return a.last < b.last; }));
    }
    Client c;
    c.ip = ip;
    c.last = now;
    clients_.push_back(std::move(c));
    return clients_.back();
}

Access::Login Access::login(const std::string& ip, std::string_view password, bool remember) {
    Login out;
    if (password.size() > kMaxPassword) {
        out.result = Result::Wrong;
        return out;
    }
    Hash raw{};
    if (!randomBytes(raw)) return out;

    Salt salt{};
    Hash want{};
    int iterations = 0;
    uint64_t generation = 0;
    {
        std::lock_guard lock(mutex_);
        if (!set_ || damaged_) return out;
        const uint64_t now = monoNow();
        auto& c = clientLocked(ip, now);
        if (now < c.blockedUntil || hashing_ >= kMaxHashing) {
            out.result = Result::Limited;
            out.retryAfter = now < c.blockedUntil ? int(c.blockedUntil - now) : 1;
            return out;
        }
        // Counted before checking, so parallel guesses cannot slip past the limit.
        c.last = now;
        if (++c.failures >= kFreeFailures) {
            const unsigned doublings = c.failures - kFreeFailures;
            c.blockedUntil = now + uint64_t(doublings >= 4 ? kMaxWaitSec : kFirstWaitSec << doublings);
        }
        ++hashing_;
        salt = salt_;
        want = hash_;
        iterations = iterations_;
        generation = generation_.load();
    }

    Hash got{}, tokenHash{};
    const std::string token = toHex(raw);
    const bool worked = derive(password, salt, iterations, got) && sha256(token, tokenHash);
    const bool match = worked && sameHash(got, want);
    SecureZeroMemory(got.data(), got.size());
    SecureZeroMemory(want.data(), want.size());

    std::lock_guard lock(mutex_);
    --hashing_;
    if (!worked) return out;
    if (!match || generation != generation_.load()) {
        out.result = Result::Wrong;
        return out;
    }
    std::erase_if(clients_, [&](const Client& c) { return c.ip == ip; });
    const int64_t now = wallNow();
    std::erase_if(tokens_, [&](const Token& t) { return t.expires <= now; });
    if (tokens_.size() >= kMaxTokens) {
        tokens_.erase(std::min_element(tokens_.begin(), tokens_.end(),
                                       [](const Token& a, const Token& b) { return a.expires < b.expires; }));
    }
    tokens_.push_back({tokenHash, now + (remember ? kRememberSec : kSessionIdleSec), remember});
    // If this fails the device only has to log in again after a restart.
    if (remember) saveLocked(salt_, hash_, iterations_, tokens_);
    out.result = Result::Ok;
    out.token = token;
    return out;
}

bool Access::check(std::string_view token) {
    Hash hash{};
    if (token.size() != hash.size() * 2 || !sha256(token, hash)) return false;
    std::lock_guard lock(mutex_);
    if (!set_ || damaged_) return false;
    const int64_t now = wallNow();
    for (auto& t : tokens_) {
        if (t.expires <= now || !sameHash(t.hash, hash)) continue;
        if (!t.remember) t.expires = now + kSessionIdleSec;
        return true;
    }
    return false;
}

void Access::testAdvance(uint64_t seconds) {
    std::lock_guard lock(mutex_);
    skew_ += seconds;
}

} // namespace tv
