#include "safe.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "settings.h"

#define SEAL "0"                       /* no secret: see safe.h */

static ks_entry_t login[KS_MAX], login_was[KS_MAX];
static ks_pk_t pk[KS_PK_MAX], pk_was[KS_PK_MAX];
static int n_login, n_pk, n_login_was, n_pk_was;
static int loaded, broken;             /* broken: a file is there that does not open; never written over */
static char text[KS_TEXT_MAX];
static uint8_t file[KS_TEXT_MAX + KS_OVER];

static void path_of(char *p, unsigned cap) { settings_path(p, cap, "safe"); }

int safe_exists(void)
{
    char p[320];
    path_of(p, sizeof p);
    return access(p, F_OK) == 0;
}

static void load(void)
{
    char p[320];
    if (loaded)
        return;
    loaded = 1;
    broken = n_login = n_pk = 0;
    path_of(p, sizeof p);
    FILE *f = fopen(p, "rb");
    if (!f)
        return;
    size_t n = fread(file, 1, sizeof file, f);
    fclose(f);
    if (ks_open(file, n, SEAL, text, sizeof text) < 0) {
        broken = 1;
        return;
    }
    n_login = ks_parse(text, 0, login, 0, KS_MAX);
    n_pk = ks_pk_parse(text, pk, KS_PK_MAX);
    ks_wipe(text, sizeof text);
}

static int put_file(const uint8_t *b, size_t n)
{
    char p[320], t[330];
    path_of(p, sizeof p);
    snprintf(t, sizeof t, "%s.new", p);
    int fd = open(t, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0)
        return -1;
    int rc = write(fd, b, n) == (ssize_t)n && fsync(fd) == 0 ? 0 : -1;
    if (close(fd) != 0 || (rc == 0 && rename(t, p) != 0))
        rc = -1;
    if (rc != 0)
        unlink(t);
    return rc;
}

/* Before a change: as it is now, to go back to when it cannot be written. */
static int begin(void)
{
    load();
    if (broken)
        return -1;
    memcpy(login_was, login, sizeof login);
    memcpy(pk_was, pk, sizeof pk);
    n_login_was = n_login;
    n_pk_was = n_pk;
    return 0;
}

static int commit(void)
{
    uint8_t rnd[28];
    int rc = -1, a = ks_format(login, n_login, text, sizeof text);
    int b = a < 0 ? -1 : ks_pk_format(pk, n_pk, text + a, sizeof text - (size_t)a);
    int fd = open("/dev/urandom", O_RDONLY);
    if (b >= 0 && fd >= 0 && read(fd, rnd, sizeof rnd) == (ssize_t)sizeof rnd)
        rc = put_file(file, ks_seal(text, (size_t)(a + b), SEAL, 1, rnd, file));
    if (fd >= 0)
        close(fd);
    if (rc != 0) {
        memcpy(login, login_was, sizeof login);
        memcpy(pk, pk_was, sizeof pk);
        n_login = n_login_was;
        n_pk = n_pk_was;
    }
    ks_wipe(text, sizeof text);
    ks_wipe(login_was, sizeof login_was);
    ks_wipe(pk_was, sizeof pk_was);
    return rc;
}

int safe_count(void) { load(); return n_login; }
const ks_entry_t *safe_get(int i) { load(); return i >= 0 && i < n_login ? &login[i] : NULL; }
int safe_pk_count(void) { load(); return n_pk; }
const ks_pk_t *safe_pk_get(int i) { load(); return i >= 0 && i < n_pk ? &pk[i] : NULL; }

int safe_add(const ks_entry_t *e, int n)
{
    int full = 0;
    if (begin() != 0)
        return -1;
    for (int i = 0; i < n; i++) {
        int k = 0;
        while (k < n_login && strcmp(login[k].name, e[i].name) != 0)
            k++;
        if (k == KS_MAX) {
            full = 1;
            continue;
        }
        login[k] = e[i];
        n_login += k == n_login;
    }
    return commit() != 0 || full ? -1 : 0;
}

int safe_pk_add(const ks_pk_t *p)
{
    int k = 0;
    if (begin() != 0)
        return -1;
    while (k < n_pk && (strcmp(pk[k].site, p->site) != 0 || pk[k].uid_n != p->uid_n ||
                        memcmp(pk[k].uid, p->uid, (size_t)p->uid_n) != 0))
        k++;
    if (k == KS_PK_MAX)
        return -1;
    pk[k] = *p;
    n_pk += k == n_pk;
    return commit();
}

int safe_pk_remove(int i)
{
    if (begin() != 0 || i < 0 || i >= n_pk)
        return -1;
    n_pk--;
    memmove(&pk[i], &pk[i + 1], (size_t)(n_pk - i) * sizeof *pk);
    ks_wipe(&pk[n_pk], sizeof pk[n_pk]);
    return commit();
}

void safe_forget(void)
{
    ks_wipe(login, sizeof login);
    ks_wipe(pk, sizeof pk);
    n_login = n_pk = loaded = 0;
}
