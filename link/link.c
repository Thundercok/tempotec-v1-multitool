#include "link.h"

#include <errno.h>
#include <string.h>
#include <unistd.h>

/* ---------- parse ---------- */

static char *skip_ws(char *p)
{
    while (*p == ' ' || *p == '\t') p++;
    return p;
}

/* Read a quoted string at p (on the opening quote), unescaping in place.
 * Returns the position after the closing quote, or NULL. */
static char *parse_string(char *p, char **out, size_t max)
{
    char *w, *start;
    if (*p != '"') return NULL;
    p++;
    start = w = p;
    for (;;) {
        char c = *p;
        if (c == '\0') return NULL;
        if (c == '"') { p++; break; }
        if (c == '\\') {
            p++;
            if (*p == '"') c = '"';
            else if (*p == '\\') c = '\\';
            else if (*p == 'n') c = '\n';
            else return NULL;
        }
        if ((size_t)(w - start) >= max) return NULL;
        *w++ = c;
        p++;
    }
    *w = '\0';
    *out = start;
    return p;
}

static int valid_number_or_bool(const char *s)
{
    const char *d;
    if (!strcmp(s, "true") || !strcmp(s, "false")) return 1;
    d = s + (*s == '-');
    if (!*d || strlen(d) > 18) return 0;
    for (; *d; d++)
        if (*d < '0' || *d > '9') return 0;
    return 1;
}

int link_msg_parse(link_msg *m, const char *line, size_t len)
{
    char *p;
    int nf = 0;

    m->n = 0;
    if (len > LINK_LINE_MAX) return -1;
    memcpy(m->buf, line, len);
    m->buf[len] = '\0';
    if (strlen(m->buf) != len) return -1;      /* embedded NUL */

    p = skip_ws(m->buf);
    if (*p != '{') return -1;
    p = skip_ws(p + 1);
    if (*p == '}') {
        p = skip_ws(p + 1);
        return *p == '\0' ? 0 : -1;
    }
    for (;;) {
        char *key, *val, term = 0;
        int is_str;

        if (nf >= LINK_FIELDS_MAX) return -1;
        p = parse_string(p, &key, LINK_KEY_MAX);
        if (!p) return -1;
        p = skip_ws(p);
        if (*p != ':') return -1;
        p = skip_ws(p + 1);

        if (*p == '"') {
            p = parse_string(p, &val, LINK_VAL_MAX);
            if (!p) return -1;
            is_str = 1;
        } else {
            val = p;
            while (*p && *p != ',' && *p != '}' && *p != ' ' && *p != '\t') p++;
            if (p == val) return -1;
            term = *p;
            if (!term) return -1;               /* no closing brace */
            *p = '\0';
            if (!valid_number_or_bool(val)) return -1;
            p++;                                /* past the terminator */
            is_str = 0;
        }

        m->f[nf].key = key;
        m->f[nf].val = val;
        m->f[nf].is_str = is_str;
        nf++;

        /* A string leaves p on what follows; a number consumed its
         * terminator, which may be the comma or brace we need now. */
        if (term == ',' || term == '}') {
            if (term == '}') {
                p = skip_ws(p);
                if (*p != '\0') return -1;
                break;
            }
            p = skip_ws(p);
            continue;
        }
        p = skip_ws(p);
        if (*p == ',') { p = skip_ws(p + 1); continue; }
        if (*p == '}') {
            p = skip_ws(p + 1);
            if (*p != '\0') return -1;
            break;
        }
        return -1;
    }
    m->n = nf;
    return 0;
}

const char *link_msg_get(const link_msg *m, const char *key)
{
    int i;
    for (i = 0; i < m->n; i++)
        if (!strcmp(m->f[i].key, key)) return m->f[i].val;
    return NULL;
}

long link_msg_int(const link_msg *m, const char *key, long def)
{
    const char *v = link_msg_get(m, key);
    long r = 0;
    int neg = 0, i;
    if (!v) return def;
    if (!strcmp(v, "true")) return 1;
    if (!strcmp(v, "false")) return 0;
    if (*v == '-') { neg = 1; v++; }
    if (!*v) return def;
    for (i = 0; v[i]; i++) {
        if (v[i] < '0' || v[i] > '9') return def;
        r = r * 10 + (v[i] - '0');
    }
    return neg ? -r : r;
}

/* ---------- build ---------- */

static void put(link_build *b, const char *s, size_t n)
{
    /* keep room for "}\n" and a NUL, and respect the line limit */
    if (b->bad || b->len + n + 3 > b->cap || b->len + n + 1 > LINK_LINE_MAX) {
        b->bad = 1;
        return;
    }
    memcpy(b->out + b->len, s, n);
    b->len += n;
}

static void put_quoted(link_build *b, const char *s)
{
    put(b, "\"", 1);
    for (; *s && !b->bad; s++) {
        if (*s == '"') put(b, "\\\"", 2);
        else if (*s == '\\') put(b, "\\\\", 2);
        else if (*s == '\n') put(b, "\\n", 2);
        else if ((unsigned char)*s < 0x20) put(b, " ", 1);
        else put(b, s, 1);
    }
    put(b, "\"", 1);
}

static void put_key(link_build *b, const char *key)
{
    if (b->fields++ >= LINK_FIELDS_MAX || strlen(key) > LINK_KEY_MAX) {
        b->bad = 1;
        return;
    }
    if (b->fields > 1) put(b, ",", 1);
    put_quoted(b, key);
    put(b, ":", 1);
}

void link_build_begin(link_build *b, char *out, size_t cap)
{
    b->out = out;
    b->cap = cap;
    b->len = 0;
    b->fields = 0;
    b->bad = 0;
    put(b, "{", 1);
}

void link_build_str(link_build *b, const char *key, const char *val)
{
    if (strlen(val) > LINK_VAL_MAX) { b->bad = 1; return; }
    put_key(b, key);
    put_quoted(b, val);
}

void link_build_int(link_build *b, const char *key, long val)
{
    char t[24];
    int n = 0, i;
    unsigned long u = val < 0 ? 0UL - (unsigned long)val : (unsigned long)val;
    char r[24];
    put_key(b, key);
    do { r[n++] = (char)('0' + u % 10); u /= 10; } while (u);
    i = 0;
    if (val < 0) t[i++] = '-';
    while (n) t[i++] = r[--n];
    put(b, t, (size_t)i);
}

void link_build_bool(link_build *b, const char *key, int val)
{
    put_key(b, key);
    if (val) put(b, "true", 4);
    else put(b, "false", 5);
}

int link_build_end(link_build *b)
{
    if (b->bad || b->len + 3 > b->cap) return -1;
    b->out[b->len++] = '}';
    b->out[b->len++] = '\n';
    b->out[b->len] = '\0';
    return (int)b->len;
}

/* ---------- stream ---------- */

void link_init(link_t *l, int fd)
{
    l->fd = fd;
    l->in_n = 0;
    l->skipping = 0;
    l->dropped = 0;
}

int link_write(link_t *l, const char *buf, size_t len)
{
    while (len) {
        ssize_t w = write(l->fd, buf, len);
        if (w < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        buf += w;
        len -= (size_t)w;
    }
    return 0;
}

/* Take one line out of the buffer. Returns 1 and fills m, 0 if no complete
 * line is buffered. Invalid and overlong lines are counted and skipped. */
static int take_line(link_t *l, link_msg *m)
{
    for (;;) {
        char *nl = memchr(l->in, '\n', l->in_n);
        size_t len, used;

        if (!nl) {
            /* +1: a full-length line may wait for its \n after its \r */
            if (l->skipping || l->in_n > LINK_LINE_MAX + 1) { /* too long, no end yet */
                if (!l->skipping) l->dropped++;
                l->skipping = 1;
                l->in_n = 0;
            }
            return 0;
        }
        len = (size_t)(nl - l->in);
        used = len + 1;
        if (l->skipping) {                      /* tail of an overlong line */
            l->skipping = 0;
        } else {
            if (len && l->in[len - 1] == '\r') len--;
            if (len > LINK_LINE_MAX) {
                l->dropped++;
            } else if (len) {
                if (link_msg_parse(m, l->in, len) == 0) {
                    memmove(l->in, l->in + used, l->in_n - used);
                    l->in_n -= used;
                    return 1;
                }
                l->dropped++;
            }
        }
        memmove(l->in, l->in + used, l->in_n - used);
        l->in_n -= used;
    }
}

int link_poll(link_t *l, link_msg *m)
{
    ssize_t r;

    if (take_line(l, m)) return 1;
    for (;;) {
        r = read(l->fd, l->in + l->in_n, sizeof l->in - l->in_n);
        if (r < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) return 0;
            return -1;
        }
        break;
    }
    if (r == 0) return -1;
    l->in_n += (size_t)r;
    return take_line(l, m);
}
