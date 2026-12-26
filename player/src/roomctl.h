/* Room Audio-Throw & Power Deck (UI-independent, 100% V1-controlled).
 *
 * Lets the V1 act directly on devices in the room over Wi-Fi with zero phone
 * or companion app required:
 *   1. UPnP / DLNA MediaRenderer discovery (SSDP M-SEARCH + XML parser with
 *      strict RFC1918/link-local LAN-only URL validation).
 *   2. 1-Press Audio Throw: sends AVTransport SetAVTransportURI + Play to beam
 *      the V1's own live cast.c WAV stream ("http://<v1>:8080/live") onto any
 *      smart TV or wireless speaker in the room.
 *   3. Direct V1 button transport & volume control: Play, Pause, Stop, Mute,
 *      GetVolume, SetVolume (0..100) via SOAP RenderingControl.
 *   4. Wake-on-LAN deck: parses saved targets from <card>/targets.txt, builds
 *      102-byte magic packets, broadcasts them on UDP, and checks wake state. */
#ifndef PLAYER_ROOMCTL_H
#define PLAYER_ROOMCTL_H

#include <stddef.h>
#include <stdint.h>

#define ROOM_MAX_RENDERERS 8
#define ROOM_MAX_TARGETS   16
#define ROOM_WOL_LEN       102

typedef struct {
    char     name[48];            /* friendlyName, e.g. "Living Room TV" */
    char     host[32];            /* IPv4 string, e.g. "192.168.1.42" */
    uint16_t port;                /* HTTP port */
    char     avt_path[128];       /* AVTransport:1 control path */
    char     rc_path[128];        /* RenderingControl:1 control path */
    int      has_avt;
    int      has_rc;
    int      volume;              /* 0..100 cached, -1 unknown */
    int      muted;               /* 0/1 cached, -1 unknown */
} room_renderer_t;

typedef struct {
    char    name[40];             /* e.g. "Workbench NAS" */
    uint8_t mac[6];
    char    mac_str[18];          /* "AA:BB:CC:DD:EE:FF" */
    char    ip[20];               /* optional IPv4 for wake check, or "" */
    int     awake;                /* -1 unknown, 0 asleep, 1 online */
} room_wol_target_t;

/* ---- LAN-only safety & SSDP / UPnP XML parsers (pure, host-testable) ---- */

/* Returns 1 iff ipv4 is private LAN (10/8, 172.16/12, 192.168/16, 169.254/16)
 * or loopback (127/8, when allow_loopback != 0 for local unit tests). */
int room_is_lan_ipv4(const char *ipv4, int allow_loopback);

/* Extracts LOCATION http://<host>:<port>/<path> from an SSDP HTTP response.
 * Rejects non-HTTP or non-LAN addresses. Returns 0 on success. */
int room_parse_ssdp_location(const char *pkt, int allow_loopback,
                             char *host, size_t hcap, uint16_t *port,
                             char *path, size_t pcap);

/* Parses a UPnP root device description XML, populating friendlyName and
 * resolved AVTransport:1 / RenderingControl:1 control paths.
 * Returns 0 if at least one usable media service was found. */
int room_parse_device_xml(const char *xml, const char *base_path,
                          room_renderer_t *out);

/* ---- Live UPnP Discovery & SOAP Transport / Volume Actions ---- */

/* Broadcasts SSDP M-SEARCH on 239.255.255.250:1900 for `timeout_ms` (200..3000)
 * and fetches discovered MediaRenderer descriptions. Returns renderer count. */
int room_discover_upnp(room_renderer_t *out, int max_out, unsigned timeout_ms);

/* Fetches a single UPnP description XML directly from http://host:port/path. */
int room_probe_upnp_url(const char *host, uint16_t port, const char *path,
                        int allow_loopback, unsigned timeout_ms,
                        room_renderer_t *out);

/* Beams `stream_url` (e.g. "http://192.168.1.5:8080/live") to `r` via
 * SetAVTransportURI + Play. Returns 0 on HTTP 200 SOAP acceptance. */
int room_throw_audio(const room_renderer_t *r, const char *stream_url,
                     const char *title, unsigned timeout_ms);

int room_play(const room_renderer_t *r, unsigned timeout_ms);
int room_pause(const room_renderer_t *r, unsigned timeout_ms);
int room_stop(const room_renderer_t *r, unsigned timeout_ms);

int room_get_volume(room_renderer_t *r, unsigned timeout_ms);
int room_set_volume(room_renderer_t *r, int vol_0_100, unsigned timeout_ms);
int room_set_mute(room_renderer_t *r, int mute_on, unsigned timeout_ms);

/* ---- Wake-on-LAN ---- */

/* Parses "AA:BB:CC:DD:EE:FF" (or '-' separator) into 6 bytes. 0 on success. */
int room_parse_mac(const char *s, uint8_t out[6]);

/* Builds a 102-byte Wake-on-LAN magic packet (6x FF + 16x MAC). */
void room_build_wol_packet(const uint8_t mac[6], uint8_t out[ROOM_WOL_LEN]);

/* Sends a WoL magic packet to `bcast_ip`:`port` (NULL/0 -> 255.255.255.255:9). */
int room_send_wol(const uint8_t mac[6], const char *bcast_ip, uint16_t port);

/* Parses `targets.txt` content ("Name | AA:BB:CC:DD:EE:FF | 192.168.1.10" or
 * tab/comma separated; '#' comments). Returns count parsed. */
int room_parse_targets(const char *text, room_wol_target_t *out, int max_out);
int room_load_targets_file(const char *path, room_wol_target_t *out, int max_out);

/* Quick TCP probe (ports 22, 445, 80, or custom) to check if target woke up. */
int room_check_target_awake(room_wol_target_t *t, uint16_t probe_port,
                            unsigned timeout_ms);

#endif
