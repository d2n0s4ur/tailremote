#include "tr_access.h"
#include "tr_json.h"
#include "tr_settings.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

enum {
    ITERATIONS = 600000,
    MAX_TOKENS = 64,
    MAX_CLIENTS = 64,
    MAX_HASHING = 2,           /* password checks running at once */
    FREE_FAILURES = 5,         /* wrong passwords before the first wait */
    FIRST_WAIT_SEC = 60,
    MAX_WAIT_SEC = 900,
    FORGET_SEC = 3600,         /* failures are forgotten after this long without one */
    SESSION_IDLE_SEC = 12 * 3600,
};

typedef struct {
    uint8_t hash[32]; /* SHA-256 of the cookie value */
    int64_t expires;  /* wall clock seconds; 0 = free slot */
    bool remember;    /* kept across restarts */
} token_t;

typedef struct {
    char ip[64];
    unsigned failures;
    uint64_t last;
    uint64_t blocked_until;
} client_t;

struct tr_access {
    pthread_mutex_t mu;
    char path[PATH_MAX];
    bool set;
    bool damaged;
    uint8_t salt[16];
    uint8_t hash[32];
    int iterations;
    token_t tokens[MAX_TOKENS];
    client_t clients[MAX_CLIENTS];
    int hashing;
    uint64_t skew;
    atomic_uint_fast64_t generation;
};

static uint64_t mono_now(const tr_access_t *a) {
    struct timespec ts;
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return (uint64_t)ts.tv_sec + a->skew;
}

static int64_t wall_now(const tr_access_t *a) {
    return (int64_t)time(NULL) + (int64_t)a->skew;
}

static void to_hex(const uint8_t *in, size_t n, char *out) {
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < n; ++i) {
        out[2 * i] = digits[in[i] >> 4];
        out[2 * i + 1] = digits[in[i] & 15];
    }
    out[2 * n] = '\0';
}

static bool from_hex(const char *in, uint8_t *out, size_t n) {
    if (!in || strlen(in) != 2 * n) return false;
    for (size_t i = 0; i < 2 * n; ++i) {
        const char c = in[i];
        int v;
        if (c >= '0' && c <= '9') v = c - '0';
        else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
        else return false;
        out[i / 2] = (uint8_t)((i & 1) ? (out[i / 2] | v) : (v << 4));
    }
    return true;
}

static bool sha256(const char *text, uint8_t out[32]) {
    unsigned len = 0;
    return EVP_Digest(text, strlen(text), out, &len, EVP_sha256(), NULL) == 1 && len == 32;
}

static bool derive(const char *password, const uint8_t salt[16], int iterations, uint8_t out[32]) {
    return PKCS5_PBKDF2_HMAC(password, (int)strlen(password), salt, 16, iterations, EVP_sha256(), 32, out) == 1;
}

bool tr_access_default_path(char *out, size_t cap) {
    char settings[PATH_MAX];
    if (!tr_settings_path(settings, sizeof(settings))) return false;
    char *slash = strrchr(settings, '/');
    const int n = slash ? snprintf(out, cap, "%.*s/access.json", (int)(slash - settings), settings)
                        : snprintf(out, cap, "access.json");
    return n > 0 && (size_t)n < cap;
}

static bool parse(tr_access_t *a, const char *text, size_t len) {
    tr_jv_t *root = tr_json_parse(text, len);
    bool ok = tr_jv_is_obj(root) && tr_jv_i64(tr_jv_get(root, "version"), 0) == 1;
    const int64_t iterations = ok ? tr_jv_i64(tr_jv_get(root, "iterations"), 0) : 0;
    ok = ok && iterations >= 100000 && iterations <= 10000000 &&
         from_hex(tr_jv_str(tr_jv_get(root, "salt"), NULL), a->salt, sizeof(a->salt)) &&
         from_hex(tr_jv_str(tr_jv_get(root, "hash"), NULL), a->hash, sizeof(a->hash));
    if (ok) {
        a->iterations = (int)iterations;
        const tr_jv_t *list = tr_jv_get(root, "tokens");
        const size_t count = tr_jv_is_arr(list) ? tr_jv_len(list) : 0;
        size_t used = 0;
        for (size_t i = 0; i < count && used < MAX_TOKENS; ++i) {
            const tr_jv_t *item = tr_jv_at(list, i);
            token_t t = {.expires = tr_jv_i64(tr_jv_get(item, "expires"), 0), .remember = true};
            if (t.expires > wall_now(a) && from_hex(tr_jv_str(tr_jv_get(item, "hash"), NULL), t.hash, sizeof(t.hash)))
                a->tokens[used++] = t;
        }
    }
    tr_json_free(root);
    return ok;
}

static void load(tr_access_t *a) {
    const int fd = open(a->path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) {
        a->set = a->damaged = errno != ENOENT;
        return;
    }
    a->set = true;
    a->damaged = true;
    struct stat st;
    char *text = NULL;
    if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == geteuid() && st.st_size > 0 &&
        st.st_size <= 65536 && (text = malloc((size_t)st.st_size))) {
        (void)fchmod(fd, 0600);
        size_t got = 0;
        while (got < (size_t)st.st_size) {
            const ssize_t n = read(fd, text + got, (size_t)st.st_size - got);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            got += (size_t)n;
        }
        a->damaged = got != (size_t)st.st_size || !parse(a, text, got);
    }
    free(text);
    close(fd);
}

static bool save_locked(tr_access_t *a, const uint8_t salt[16], const uint8_t hash[32], int iterations,
                        const token_t *tokens) {
    char hex[65];
    tr_jb_t jb;
    tr_jb_init(&jb, 1024);
    tr_jb_obj_begin(&jb);
    tr_jb_kv_int(&jb, "version", 1);
    tr_jb_kv_int(&jb, "iterations", iterations);
    to_hex(salt, 16, hex);
    tr_jb_kv_str(&jb, "salt", hex);
    to_hex(hash, 32, hex);
    tr_jb_kv_str(&jb, "hash", hex);
    tr_jb_kv_arr_begin(&jb, "tokens");
    for (int i = 0; tokens && i < MAX_TOKENS; ++i) {
        if (!tokens[i].remember || tokens[i].expires <= wall_now(a)) continue;
        tr_jb_obj_begin(&jb);
        to_hex(tokens[i].hash, 32, hex);
        tr_jb_kv_str(&jb, "hash", hex);
        tr_jb_kv_int(&jb, "expires", tokens[i].expires);
        tr_jb_obj_end(&jb);
    }
    tr_jb_arr_end(&jb);
    tr_jb_obj_end(&jb);
    size_t len = 0;
    char *json = tr_jb_take(&jb, &len);
    const bool ok = json && tr_settings_write_atomic_0600(a->path, json, len);
    free(json);
    return ok;
}

tr_access_t *tr_access_open(const char *path) {
    tr_access_t *a = calloc(1, sizeof(*a));
    if (!a) return NULL;
    const int n = path ? snprintf(a->path, sizeof(a->path), "%s", path) : -1;
    if (path ? (n <= 0 || (size_t)n >= sizeof(a->path)) : !tr_access_default_path(a->path, sizeof(a->path))) {
        free(a);
        return NULL;
    }
    pthread_mutex_init(&a->mu, NULL);
    atomic_init(&a->generation, 1);
    load(a);
    return a;
}

void tr_access_free(tr_access_t *a) {
    if (!a) return;
    pthread_mutex_destroy(&a->mu);
    OPENSSL_cleanse(a, sizeof(*a));
    free(a);
}

bool tr_access_required(tr_access_t *a) {
    if (!a) return true;
    pthread_mutex_lock(&a->mu);
    const bool set = a->set;
    pthread_mutex_unlock(&a->mu);
    return set;
}

uint64_t tr_access_generation(tr_access_t *a) {
    return a ? atomic_load(&a->generation) : 0;
}

bool tr_access_password_valid(const char *password) {
    if (!password || strlen(password) > TR_ACCESS_MAX_PASSWORD) return false;
    int characters = 0;
    for (const unsigned char *p = (const unsigned char *)password; *p; ++p) {
        if (*p < 0x20 || *p == 0x7F) return false;
        if ((*p & 0xC0) != 0x80) characters++;
    }
    return characters >= TR_ACCESS_MIN_PASSWORD;
}

static void reset_locked(tr_access_t *a) {
    memset(a->tokens, 0, sizeof(a->tokens));
    memset(a->clients, 0, sizeof(a->clients));
    a->damaged = false;
    atomic_fetch_add(&a->generation, 1);
}

bool tr_access_set(tr_access_t *a, const char *password) {
    uint8_t salt[16], hash[32];
    if (!a || !tr_access_password_valid(password) || RAND_bytes(salt, sizeof(salt)) != 1 ||
        !derive(password, salt, ITERATIONS, hash)) return false;
    pthread_mutex_lock(&a->mu);
    const bool ok = save_locked(a, salt, hash, ITERATIONS, NULL);
    if (ok) {
        memcpy(a->salt, salt, sizeof(salt));
        memcpy(a->hash, hash, sizeof(hash));
        a->iterations = ITERATIONS;
        a->set = true;
        reset_locked(a);
    }
    pthread_mutex_unlock(&a->mu);
    OPENSSL_cleanse(hash, sizeof(hash));
    return ok;
}

bool tr_access_clear(tr_access_t *a) {
    if (!a) return false;
    pthread_mutex_lock(&a->mu);
    const bool ok = unlink(a->path) == 0 || errno == ENOENT;
    if (ok) {
        a->set = false;
        reset_locked(a);
    }
    pthread_mutex_unlock(&a->mu);
    return ok;
}

static client_t *client_locked(tr_access_t *a, const char *ip, uint64_t now) {
    client_t *slot = NULL;
    for (int i = 0; i < MAX_CLIENTS; ++i) {
        client_t *c = &a->clients[i];
        if (c->ip[0] && now - c->last >= FORGET_SEC) memset(c, 0, sizeof(*c));
        if (c->ip[0] && strcmp(c->ip, ip) == 0) return c;
        if (!slot || (slot->ip[0] && (!c->ip[0] || c->last < slot->last))) slot = c;
    }
    memset(slot, 0, sizeof(*slot));
    snprintf(slot->ip, sizeof(slot->ip), "%s", ip);
    slot->last = now;
    return slot;
}

static void issue_locked(tr_access_t *a, const uint8_t hash[32], bool remember) {
    const int64_t now = wall_now(a);
    token_t *slot = &a->tokens[0];
    for (int i = 0; i < MAX_TOKENS; ++i) {
        token_t *t = &a->tokens[i];
        if (t->expires <= now) { slot = t; break; }
        if (t->expires < slot->expires) slot = t;
    }
    memcpy(slot->hash, hash, 32);
    slot->remember = remember;
    slot->expires = now + (remember ? TR_ACCESS_REMEMBER_SEC : SESSION_IDLE_SEC);
    /* If this fails the device only has to log in again after a restart. */
    if (remember) (void)save_locked(a, a->salt, a->hash, a->iterations, a->tokens);
}

tr_access_result_t tr_access_login(tr_access_t *a, const char *ip, const char *password, bool remember,
                                   char token[TR_ACCESS_TOKEN_HEX + 1], int *retry_after) {
    uint8_t raw[32], token_hash[32], salt[16], want[32], got[32];
    token[0] = '\0';
    *retry_after = 0;
    if (!a || !password || strlen(password) > TR_ACCESS_MAX_PASSWORD) return TR_ACCESS_WRONG;
    if (RAND_bytes(raw, sizeof(raw)) != 1) return TR_ACCESS_ERROR;

    pthread_mutex_lock(&a->mu);
    if (!a->set || a->damaged) {
        pthread_mutex_unlock(&a->mu);
        return TR_ACCESS_ERROR;
    }
    const uint64_t now = mono_now(a);
    client_t *c = client_locked(a, ip, now);
    if (now < c->blocked_until || a->hashing >= MAX_HASHING) {
        *retry_after = now < c->blocked_until ? (int)(c->blocked_until - now) : 1;
        pthread_mutex_unlock(&a->mu);
        return TR_ACCESS_LIMITED;
    }
    /* Counted before checking, so parallel guesses cannot slip past the limit. */
    c->last = now;
    if (++c->failures >= FREE_FAILURES) {
        const unsigned doublings = c->failures - FREE_FAILURES;
        const int wait = doublings >= 4 ? MAX_WAIT_SEC : FIRST_WAIT_SEC << doublings;
        c->blocked_until = now + (uint64_t)wait;
    }
    a->hashing++;
    const int iterations = a->iterations;
    const uint64_t generation = atomic_load(&a->generation);
    memcpy(salt, a->salt, sizeof(salt));
    memcpy(want, a->hash, sizeof(want));
    pthread_mutex_unlock(&a->mu);

    const bool derived = derive(password, salt, iterations, got);
    const bool match = derived && CRYPTO_memcmp(got, want, sizeof(want)) == 0;
    char hex[TR_ACCESS_TOKEN_HEX + 1];
    to_hex(raw, sizeof(raw), hex);
    const bool hashed = sha256(hex, token_hash);
    OPENSSL_cleanse(got, sizeof(got));
    OPENSSL_cleanse(want, sizeof(want));

    pthread_mutex_lock(&a->mu);
    a->hashing--;
    tr_access_result_t result = !derived || !hashed ? TR_ACCESS_ERROR : TR_ACCESS_WRONG;
    if (match && hashed && generation == atomic_load(&a->generation)) {
        c = client_locked(a, ip, mono_now(a));
        memset(c, 0, sizeof(*c));
        issue_locked(a, token_hash, remember);
        memcpy(token, hex, sizeof(hex));
        result = TR_ACCESS_OK;
    }
    pthread_mutex_unlock(&a->mu);
    return result;
}

bool tr_access_check(tr_access_t *a, const char *token) {
    uint8_t hash[32];
    if (!a || !token || strlen(token) != TR_ACCESS_TOKEN_HEX || !sha256(token, hash)) return false;
    bool ok = false;
    pthread_mutex_lock(&a->mu);
    const int64_t now = wall_now(a);
    for (int i = 0; i < MAX_TOKENS && a->set && !a->damaged; ++i) {
        token_t *t = &a->tokens[i];
        if (t->expires <= now || CRYPTO_memcmp(t->hash, hash, sizeof(hash)) != 0) continue;
        if (!t->remember) t->expires = now + SESSION_IDLE_SEC;
        ok = true;
        break;
    }
    pthread_mutex_unlock(&a->mu);
    return ok;
}

void tr_access_test_advance(tr_access_t *a, uint64_t seconds) {
    pthread_mutex_lock(&a->mu);
    a->skew += seconds;
    pthread_mutex_unlock(&a->mu);
}
