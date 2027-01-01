/* Wi-Fi listen link: while on, the V1 serves what it plays as an HTTP stream
 * on port CAST_PORT. Open the link in the state file (cast=URL, which ends in
 * ?k=KEY; http://<V1 address>:8080/?k=KEY) in a phone or computer
 * browser: a page with a player, which reads /live (16-bit stereo WAV, no
 * length, so it plays until the browser stops).
 *
 * The same page has play/pause, next, prev, volume and seek buttons. They call
 * /api, which forwards the line to the player's control FIFO (remote.h).
 *
 * The page, /live and /api all want the key in the link and answer 403
 * without it, so others on the same Wi-Fi cannot listen in. The page passes
 * its key on. The sound itself is not encrypted.
 *
 * Off by default (nothing is listening). One listener at a time; a second gets 503.
 *
 * The engine calls cast_feed with the samples the DAC gets. It never waits:
 * with no listener it returns at once, with one it copies into a ring and
 * drops the oldest audio if the network is slow. A track with another sample
 * rate closes the stream; the page reconnects by itself. While nothing plays
 * the stream carries silence, so the browser keeps the connection. */
#ifndef PLAYER_CAST_H
#define PLAYER_CAST_H

#include <stddef.h>
#include <stdint.h>

#define CAST_PORT 8080
#define CAST_IFACE "wlan0"

/* What a request line asks for. */
typedef enum { CAST_REQ_BAD = 0, CAST_REQ_PAGE, CAST_REQ_LIVE, CAST_REQ_API } cast_req_t;

/* Parses "GET /live HTTP/1.1" (a query string is ignored). Anything but GET
 * on / or /live is CAST_REQ_BAD. */
cast_req_t cast_parse_request(const char *line);

/* "GET /api?k=KEY&c=vol%20%2B HTTP/1.1": copies the percent-decoded k and c.
 * Returns 0 when both are present and fit. */
int cast_parse_api(const char *line, char *key, size_t kcap, char *cmd, size_t ccap);

/* 1 when the line is a command a browser may send: toggle, play, pause, next,
 * prev, vol +|-|N, seek N, status. Everything else (screen, cast, eq...)
 * stays a shell-only command. */
int cast_cmd_allowed(const char *cmd);

/* Control key, new at every enable; cast_url carries it as ?k=KEY. The page,
 * /live and /api all refuse a request that does not carry this key. */
const char *cast_key(void);

/* Tests: where /api sends commands and reads the answer (default RC_FIFO_PATH
 * and RC_STATE_PATH). */
void cast_set_ctl_paths(const char *fifo, const char *state);

/* The 44-byte WAV header for an endless 16-bit stereo stream. */
void cast_wav_header(uint8_t out[44], unsigned rate);

/* Starts or stops the server thread. Returns 0, or -1 if the port cannot be
 * bound (then it stays off). Safe to call when already in that state. */
int cast_set_enabled(int on);
int cast_enabled(void);

/* 1 while a browser is listening. */
int cast_listening(void);

/* Engine thread: the samples just written to the DAC. */
void cast_feed(const int16_t *buf, unsigned frames, unsigned rate);
void cast_rate(unsigned rate);     /* instead, while nobody listens: what a stream would begin with */

/* "http://192.168.1.5:8080/?k=KEY" for the address of CAST_IFACE; returns 0, or -1
 * when the interface has no IPv4 address. */
int cast_url(char *out, size_t cap);
int cast_link_iface(const char *iface, char *out, size_t cap);
/* The same without the key. */
int cast_url_iface(const char *iface, char *out, size_t cap);

/* Tests: choose the port before cast_set_enabled (0: any free one), and read
 * the port actually bound. */
void cast_set_port(unsigned short p);
unsigned short cast_port(void);

#endif
