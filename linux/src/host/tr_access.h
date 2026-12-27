#pragma once

/* Optional password for connections over Tailscale. Direct Network has its own passcode. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TR_ACCESS_COOKIE "peerseat_session"
#define TR_ACCESS_TOKEN_HEX 64
#define TR_ACCESS_MIN_PASSWORD 8   /* characters */
#define TR_ACCESS_MAX_PASSWORD 256 /* bytes */
#define TR_ACCESS_REMEMBER_SEC (30 * 24 * 3600)

typedef struct tr_access tr_access_t;

typedef enum {
    TR_ACCESS_OK = 0,
    TR_ACCESS_WRONG,
    TR_ACCESS_LIMITED, /* retry_after is set */
    TR_ACCESS_ERROR,   /* stored password unreadable, or out of resources */
} tr_access_result_t;

/* access.json next to settings.json */
bool tr_access_default_path(char *out, size_t cap);

/* A missing file means no password. A damaged one blocks every login until the password is set again. */
tr_access_t *tr_access_open(const char *path);
void tr_access_free(tr_access_t *a);

bool tr_access_required(tr_access_t *a);
/* Changes whenever the password does; sessions authorised under an older value must not start. */
uint64_t tr_access_generation(tr_access_t *a);

bool tr_access_password_valid(const char *password);
bool tr_access_set(tr_access_t *a, const char *password);
bool tr_access_clear(tr_access_t *a);

tr_access_result_t tr_access_login(tr_access_t *a, const char *ip, const char *password, bool remember,
                                   char token[TR_ACCESS_TOKEN_HEX + 1], int *retry_after);
bool tr_access_check(tr_access_t *a, const char *token);

/* Tests only: moves this store's clock forward. */
void tr_access_test_advance(tr_access_t *a, uint64_t seconds);
