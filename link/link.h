/* Client side of the V1 <-> ESP32-S3 line protocol (docs/protocol.md).
 * Plain C99, no allocation. Works on any byte stream file descriptor. */
#ifndef V1_LINK_H
#define V1_LINK_H

#include <stddef.h>

#define LINK_LINE_MAX 511   /* longest line, without the newline */
#define LINK_KEY_MAX 15
#define LINK_VAL_MAX 255
#define LINK_FIELDS_MAX 16

/* A parsed message. Strings point into `buf`, valid until the next parse. */
typedef struct {
    char buf[LINK_LINE_MAX + 1];
    int n;
    struct { const char *key; const char *val; int is_str; } f[LINK_FIELDS_MAX];
} link_msg;

/* Parse one line (no newline) into m. Returns 0, or -1 if it is not a valid
 * flat object or breaks a limit. */
int link_msg_parse(link_msg *m, const char *line, size_t len);

/* Value of a key, or NULL. For a number or bool the text is returned as is
 * ("42", "true"). */
const char *link_msg_get(const link_msg *m, const char *key);
long link_msg_int(const link_msg *m, const char *key, long def);

/* Build a message. Add fields, then link_build_end() appends "}\n".
 * An overflow is remembered and link_build_end() then returns -1. */
typedef struct { char *out; size_t cap, len; int fields, bad; } link_build;

void link_build_begin(link_build *b, char *out, size_t cap);
void link_build_str(link_build *b, const char *key, const char *val);
void link_build_int(link_build *b, const char *key, long val);
void link_build_bool(link_build *b, const char *key, int val);
int link_build_end(link_build *b);   /* length with the newline, or -1 */

/* Stream: collects bytes into lines. */
typedef struct {
    int fd;
    char in[2048];              /* bytes read, not yet taken as lines */
    size_t in_n;
    int skipping;               /* inside an overlong line */
    unsigned long dropped;      /* invalid or overlong lines */
} link_t;

void link_init(link_t *l, int fd);

/* Write all of buf. Returns 0, or -1 on error. */
int link_write(link_t *l, const char *buf, size_t len);

/* Read what is available (one read call) and return the next complete valid
 * message in m: 1 = got one, 0 = none yet, -1 = stream closed or failed.
 * Call again while it returns 1: more lines may be waiting. */
int link_poll(link_t *l, link_msg *m);

#endif
