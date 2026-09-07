/*
 * serial_ui.c — USB-Serial (CDC-ACM / UART) 115200-baud Pocket Console.
 */
#include "serial_ui.h"

#include <stdio.h>
#include <string.h>
#ifdef PLAYER_DEVICE
#include <fcntl.h>
#include <unistd.h>
#endif

static const int k_bauds[] = { 9600, 57600, 115200, 921600 };
#define N_BAUDS ((int)(sizeof k_bauds / sizeof k_bauds[0]))

int v1_serial_valid_port(const char *path)
{
    if (!path) return 0;
    return strcmp(path, "/dev/ttyACM0") == 0 ||
           strcmp(path, "/dev/ttyUSB0") == 0 ||
           strcmp(path, "/dev/ttyGS0") == 0;
}

void v1_serial_init(v1_serial_console_t *c)
{
    if (!c) return;
    memset(c, 0, sizeof *c);
    c->baud = 115200;
    snprintf(c->port, sizeof c->port, "/dev/ttyGS0");
}

int v1_serial_set_baud(v1_serial_console_t *c, int baud)
{
    if (!c) return -1;
    for (int i = 0; i < N_BAUDS; i++) {
        if (k_bauds[i] == baud) {
            c->baud = baud;
            return 0;
        }
    }
    return -1;
}

int v1_serial_cycle_baud(v1_serial_console_t *c)
{
    if (!c) return 115200;
    for (int i = 0; i < N_BAUDS; i++) {
        if (k_bauds[i] == c->baud) {
            c->baud = k_bauds[(i + 1) % N_BAUDS];
            return c->baud;
        }
    }
    c->baud = 115200;
    return c->baud;
}

void v1_serial_toggle_freeze(v1_serial_console_t *c)
{
    if (!c) return;
    c->frozen = !c->frozen;
}

void v1_serial_clear(v1_serial_console_t *c)
{
    if (!c) return;
    c->count = 0;
    c->head = 0;
    c->scroll = 0;
}

static void sanitize_line(const char *raw, char *out, size_t cap)
{
    if (!out || cap == 0) return;
    size_t w = 0;
    int in_esc = 0;
    for (const unsigned char *p = (const unsigned char *)(raw ? raw : ""); *p && w + 1 < cap; p++) {
        unsigned char ch = *p;
        if (in_esc) {
            /* Skip CSI ANSI escape sequence until final letter */
            if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z'))
                in_esc = 0;
            continue;
        }
        if (ch == 0x1B) {
            in_esc = 1;
            continue;
        }
        if (ch == '\r' || ch == '\n')
            continue;
        if (ch == '\t') {
            out[w++] = ' ';
            continue;
        }
        if (ch >= 0x20 && ch <= 0x7E) {
            out[w++] = (char)ch;
        }
    }
    out[w] = '\0';
}

void v1_serial_push_line(v1_serial_console_t *c, const char *raw)
{
    if (!c || !raw) return;
    char clean[V1_SERIAL_LINE_MAX];
    sanitize_line(raw, clean, sizeof clean);
    if (!clean[0]) return;

    int slot;
    if (c->count < V1_SERIAL_MAX_LINES) {
        slot = (c->head + c->count) % V1_SERIAL_MAX_LINES;
        c->count++;
    } else {
        slot = c->head;
        c->head = (c->head + 1) % V1_SERIAL_MAX_LINES;
    }
    snprintf(c->lines[slot], sizeof c->lines[slot], "%s", clean);
    c->rx_lines++;
    if (!c->frozen)
        c->scroll = 0;
}

const char *v1_serial_get_line(const v1_serial_console_t *c, int idx)
{
    if (!c || idx < 0 || idx >= c->count)
        return "";
    int slot = (c->head + idx) % V1_SERIAL_MAX_LINES;
    return c->lines[slot];
}

int v1_serial_send_beacon(v1_serial_console_t *c, const char *device_name, unsigned uptime_sec)
{
    if (!c) return -1;
    char safe_name[20];
    sanitize_line(device_name && device_name[0] ? device_name : "V1", safe_name, sizeof safe_name);
    if (!safe_name[0])
        snprintf(safe_name, sizeof safe_name, "V1");

    char line[V1_SERIAL_LINE_MAX];
    c->beacons_sent++;
    snprintf(line, sizeof line, "TX> [%s] BEACON #%d %d 8N1 up=%us",
             safe_name, c->beacons_sent, c->baud, uptime_sec);

#ifdef PLAYER_DEVICE
    if (v1_serial_valid_port(c->port)) {
        int fd = open(c->port, O_WRONLY | O_NOCTTY | O_NONBLOCK);
        if (fd >= 0) {
            char wire[V1_SERIAL_LINE_MAX + 4];
            int n = snprintf(wire, sizeof wire, "%s\r\n", line);
            if (n > 0)
                (void)write(fd, wire, (size_t)n);
            close(fd);
            c->connected = 1;
        }
    }
#endif
    v1_serial_push_line(c, line);
    return 0;
}

void v1_serial_seed_sim(v1_serial_console_t *c)
{
    if (!c) return;
    v1_serial_clear(c);
    c->connected = 1;
    snprintf(c->port, sizeof c->port, "/dev/ttyGS0");
    v1_serial_push_line(c, "[0.000] U-Boot SPL 2024.04 (MIPS32r2 X1600)");
    v1_serial_push_line(c, "[0.412] usb_gadget: cdc_acm g_serial bound 115200 8N1");
    v1_serial_push_line(c, "[1.088] eth0: link up 1000Mbps full-duplex");
    v1_serial_push_line(c, "[1.540] dnsmasq: DHCPACK(br-lan) 192.168.1.42");
    v1_serial_push_line(c, "[2.205] kernel: temp=38.4C vbat=4.09V status=OK");
    v1_serial_push_line(c, "READY> RO UART tailer active (ttyGS0 @ 115200)");
}

void v1_serial_poll(v1_serial_console_t *c)
{
    if (!c || c->frozen) return;
#ifdef PLAYER_DEVICE
    static const char *const k_ports[] = { "/dev/ttyGS0", "/dev/ttyACM0", "/dev/ttyUSB0" };
    for (int p = 0; p < 3; p++) {
        if (!v1_serial_valid_port(k_ports[p]))
            continue;
        int fd = open(k_ports[p], O_RDONLY | O_NOCTTY | O_NONBLOCK);
        if (fd < 0)
            continue;
        snprintf(c->port, sizeof c->port, "%s", k_ports[p]);
        c->connected = 1;
        char buf[256];
        ssize_t n = read(fd, buf, sizeof buf - 1);
        close(fd);
        if (n > 0) {
            buf[n] = '\0';
            char *cur = buf;
            while (cur && *cur) {
                char *nl = strchr(cur, '\n');
                if (nl) *nl = '\0';
                v1_serial_push_line(c, cur);
                cur = nl ? nl + 1 : NULL;
            }
        }
        return;
    }
    c->connected = 0;
#else
    (void)c;
#endif
}
