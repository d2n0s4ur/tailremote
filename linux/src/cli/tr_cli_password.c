#include "cli/tr_cli.h"
#include "host/tr_access.h"

#include <openssl/crypto.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#define USAGE "Usage: peerseat password set | clear | status"

/* Without echo on a terminal; one line from a pipe otherwise. Never taken from the command line, where
 * other users could see it. */
static bool read_password(const char *prompt, char *out, size_t cap) {
    const bool tty = isatty(STDIN_FILENO);
    struct termios saved;
    sigset_t block, previous;
    sigemptyset(&block);
    sigaddset(&block, SIGINT);
    sigaddset(&block, SIGTSTP);
    if (tty) {
        if (tcgetattr(STDIN_FILENO, &saved) != 0) return false;
        sigprocmask(SIG_BLOCK, &block, &previous); /* never leave the terminal without echo */
        struct termios quiet = saved;
        quiet.c_lflag &= ~(tcflag_t)ECHO;
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &quiet);
        fputs(prompt, stderr);
        fflush(stderr);
    }
    const bool ok = fgets(out, (int)cap, stdin) != NULL;
    if (tty) {
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &saved);
        fputc('\n', stderr);
        sigprocmask(SIG_SETMASK, &previous, NULL);
    }
    if (!ok) return false;
    const size_t len = strcspn(out, "\r\n");
    if (out[len] == '\0' && len + 1 == cap) return false; /* longer than any valid password */
    out[len] = '\0';
    return true;
}

static int apply(const char *password) {
    tr_jb_t jb;
    tr_jb_init(&jb, 128);
    tr_jb_obj_begin(&jb);
    if (password) tr_jb_kv_str(&jb, "password", password);
    else tr_jb_kv_bool(&jb, "clear", true);
    tr_jb_obj_end(&jb);
    char *payload = tr_jb_take(&jb, NULL);
    if (!payload) return tr_cli_fail("Out of memory.");

    int status = 0;
    char *reply = NULL;
    size_t reply_len = 0;
    const tr_cli_http_err_t err = tr_cli_local_http(tr_cli_host_port(), "POST", "/api/password", payload, 15000,
                                                    &status, &reply, &reply_len);
    OPENSSL_cleanse(payload, strlen(payload));
    free(payload);
    if (err == TR_CLI_HTTP_NOT_RUNNING) {
        free(reply);
        tr_access_t *access = tr_access_open(NULL);
        const bool ok = access && (password ? tr_access_set(access, password) : tr_access_clear(access));
        tr_access_free(access);
        if (!ok) return tr_cli_fail("Could not save the password.");
    } else if (err != TR_CLI_HTTP_OK || status != 200) {
        char msg[256] = {0};
        if (err == TR_CLI_HTTP_OK) tr_cli_extract_error(reply, reply_len, msg, sizeof(msg));
        free(reply);
        return tr_cli_fail(msg[0] ? msg : "Could not communicate with local PeerSeat host.");
    } else {
        free(reply);
    }
    puts(password ? "Password set. Every device must log in again."
                  : "Password removed. Any device on your tailnet can connect.");
    return 0;
}

int tr_cli_cmd_password(int argc, char **argv) {
    const char *action = argc == 1 ? argv[0] : "";
    if (strcmp(action, "--help") == 0 || strcmp(action, "-h") == 0) {
        puts(USAGE);
        return 0;
    }
    if (strcmp(action, "clear") == 0) return apply(NULL);
    if (strcmp(action, "status") == 0) {
        tr_access_t *access = tr_access_open(NULL);
        if (!access) return tr_cli_fail("Could not read the password settings.");
        puts(tr_access_required(access) ? "Password: set" : "Password: not set");
        tr_access_free(access);
        return 0;
    }
    if (strcmp(action, "set") != 0) return tr_cli_fail(USAGE);

    char first[TR_ACCESS_MAX_PASSWORD + 3], second[TR_ACCESS_MAX_PASSWORD + 3];
    int result;
    if (!read_password("New password (at least 8 characters): ", first, sizeof(first)) ||
        !tr_access_password_valid(first)) {
        result = tr_cli_fail("Use a password of at least 8 characters.");
    } else if (isatty(STDIN_FILENO) &&
               (!read_password("Repeat password: ", second, sizeof(second)) || strcmp(first, second) != 0)) {
        result = tr_cli_fail("The passwords do not match.");
    } else {
        result = apply(first);
    }
    OPENSSL_cleanse(first, sizeof(first));
    OPENSSL_cleanse(second, sizeof(second));
    return result;
}
