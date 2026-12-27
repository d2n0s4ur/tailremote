#include "host/tr_access.h"

#undef NDEBUG
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define PW "correct horse"

static char path[512];

static tr_access_result_t login(tr_access_t *a, const char *ip, const char *pw, bool remember, char *token) {
    char local[TR_ACCESS_TOKEN_HEX + 1];
    int retry = 0;
    const tr_access_result_t r = tr_access_login(a, ip, pw, remember, token ? token : local, &retry);
    assert((r == TR_ACCESS_LIMITED) == (retry > 0));
    return r;
}

typedef struct { tr_access_t *a; tr_access_result_t result; } guess_t;
static void *guess(void *arg) {
    guess_t *g = arg;
    g->result = login(g->a, "100.64.0.9", "not this one", false, NULL);
    return NULL;
}

static void write_file(const char *text) {
    FILE *f = fopen(path, "w");
    assert(f && fputs(text, f) >= 0 && fclose(f) == 0);
}

int main(void) {
    char dir[] = "/tmp/tr-access-XXXXXX";
    assert(mkdtemp(dir));
    snprintf(path, sizeof(path), "%s/access.json", dir);
    char kept[TR_ACCESS_TOKEN_HEX + 1], brief[TR_ACCESS_TOKEN_HEX + 1];

    assert(!tr_access_password_valid(NULL) && !tr_access_password_valid("1234567") && !tr_access_password_valid("비밀번호"));
    assert(tr_access_password_valid("12345678") && tr_access_password_valid("비밀번호여덟글자"));
    assert(!tr_access_password_valid("line\nbreak"));

    tr_access_t *a = tr_access_open(path);
    assert(a && !tr_access_required(a));
    assert(!tr_access_set(a, "short") && !tr_access_required(a));
    uint64_t generation = tr_access_generation(a);
    assert(tr_access_set(a, PW) && tr_access_required(a) && tr_access_generation(a) != generation);
    struct stat st;
    assert(stat(path, &st) == 0 && (st.st_mode & 0777) == 0600);

    assert(login(a, "100.64.0.1", "wrong horse", false, NULL) == TR_ACCESS_WRONG);
    assert(login(a, "100.64.0.1", PW, true, kept) == TR_ACCESS_OK);
    assert(login(a, "100.64.0.1", PW, false, brief) == TR_ACCESS_OK);
    assert(strcmp(kept, brief) != 0);
    assert(tr_access_check(a, kept) && tr_access_check(a, brief));
    assert(!tr_access_check(a, "") && !tr_access_check(a, NULL));
    kept[0] = kept[0] == 'a' ? 'b' : 'a';
    assert(!tr_access_check(a, kept));
    assert(login(a, "100.64.0.1", PW, true, kept) == TR_ACCESS_OK);

    /* Neither the password nor a usable cookie is on disk. */
    FILE *f = fopen(path, "r");
    char text[8192];
    const size_t n = fread(text, 1, sizeof(text) - 1, f);
    fclose(f);
    text[n] = '\0';
    assert(!strstr(text, PW) && !strstr(text, kept));

    /* Restart: remembered devices stay, others log in again. */
    tr_access_free(a);
    a = tr_access_open(path);
    assert(tr_access_required(a) && tr_access_check(a, kept) && !tr_access_check(a, brief));

    /* Expiry: 12 idle hours, or 30 days when remembered. */
    assert(login(a, "100.64.0.1", PW, false, brief) == TR_ACCESS_OK);
    tr_access_test_advance(a, 11 * 3600);
    assert(tr_access_check(a, brief));
    tr_access_test_advance(a, 11 * 3600);
    assert(tr_access_check(a, brief));
    tr_access_test_advance(a, 13 * 3600);
    assert(!tr_access_check(a, brief) && tr_access_check(a, kept));
    tr_access_test_advance(a, 30 * 24 * 3600);
    assert(!tr_access_check(a, kept));

    /* Five free guesses, then waits that grow; other devices are not affected. */
    for (int i = 0; i < 5; ++i) assert(login(a, "100.64.0.2", "bad guess", false, NULL) == TR_ACCESS_WRONG);
    assert(login(a, "100.64.0.2", PW, false, NULL) == TR_ACCESS_LIMITED);
    assert(login(a, "100.64.0.3", PW, false, NULL) == TR_ACCESS_OK);
    tr_access_test_advance(a, 61);
    assert(login(a, "100.64.0.2", "bad guess", false, NULL) == TR_ACCESS_WRONG);
    tr_access_test_advance(a, 61);
    assert(login(a, "100.64.0.2", PW, false, NULL) == TR_ACCESS_LIMITED);
    tr_access_test_advance(a, 60);
    assert(login(a, "100.64.0.2", PW, false, NULL) == TR_ACCESS_OK);
    assert(login(a, "100.64.0.2", "bad guess", false, NULL) == TR_ACCESS_WRONG);
    assert(login(a, "100.64.0.2", PW, false, NULL) == TR_ACCESS_OK);

    /* Parallel guesses cannot exceed the limit. */
    int wrong = 0;
    for (int round = 0; round < 3; ++round) {
        pthread_t threads[12];
        guess_t guesses[12];
        for (int i = 0; i < 12; ++i) {
            guesses[i].a = a;
            assert(pthread_create(&threads[i], NULL, guess, &guesses[i]) == 0);
        }
        for (int i = 0; i < 12; ++i) {
            pthread_join(threads[i], NULL);
            assert(guesses[i].result != TR_ACCESS_OK);
            wrong += guesses[i].result == TR_ACCESS_WRONG;
        }
    }
    assert(wrong > 0 && wrong <= 5);

    /* A new password signs everyone out. */
    assert(login(a, "100.64.0.3", PW, true, kept) == TR_ACCESS_OK);
    generation = tr_access_generation(a);
    assert(tr_access_set(a, "another horse") && tr_access_generation(a) != generation);
    assert(!tr_access_check(a, kept) && login(a, "100.64.0.3", PW, false, NULL) == TR_ACCESS_WRONG);
    assert(tr_access_clear(a) && !tr_access_required(a) && access(path, F_OK) != 0);
    tr_access_free(a);

    /* A damaged file keeps the device closed, and can be repaired by setting the password again. */
    static const char *const damaged[] = {"{", "{}", "", "{\"version\":1,\"iterations\":1,\"salt\":\"\",\"hash\":\"\"}"};
    for (size_t i = 0; i < sizeof(damaged) / sizeof(damaged[0]); ++i) {
        write_file(damaged[i]);
        a = tr_access_open(path);
        assert(tr_access_required(a) && login(a, "100.64.0.1", PW, false, NULL) == TR_ACCESS_ERROR);
        tr_access_free(a);
    }
    a = tr_access_open(path);
    assert(tr_access_set(a, PW) && login(a, "100.64.0.1", PW, false, NULL) == TR_ACCESS_OK);
    assert(tr_access_clear(a));
    tr_access_free(a);
    char lock[600];
    snprintf(lock, sizeof(lock), "%s.lock", path);
    (void)unlink(lock);
    assert(rmdir(dir) == 0);
    puts("PASS access");
    return 0;
}
