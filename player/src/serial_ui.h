/*
 * serial_ui.h — USB-Serial (CDC-ACM / UART) 115200-baud Pocket Console.
 *
 * Read-only log/UART tailer + fixed-format diagnostic status beacon for
 * headless boards and routers. Strictly allowlists device nodes (/dev/ttyACM0,
 * /dev/ttyUSB0, /dev/ttyGS0) and strips control/ANSI bytes before LCD display.
 */
#ifndef PLAYER_SERIAL_UI_H
#define PLAYER_SERIAL_UI_H

#include <stddef.h>
#include <stdint.h>

#define V1_SERIAL_MAX_LINES 64
#define V1_SERIAL_LINE_MAX  80

typedef struct {
    int baud;
    int frozen;
    int connected;
    int rx_lines;
    int beacons_sent;
    int scroll;
    char port[24];
    char lines[V1_SERIAL_MAX_LINES][V1_SERIAL_LINE_MAX];
    int count;
    int head; /* oldest line index when full */
} v1_serial_console_t;

void v1_serial_init(v1_serial_console_t *c);
int  v1_serial_set_baud(v1_serial_console_t *c, int baud);
int  v1_serial_cycle_baud(v1_serial_console_t *c);
void v1_serial_toggle_freeze(v1_serial_console_t *c);
void v1_serial_clear(v1_serial_console_t *c);

/* Append a raw line, sanitizing control/ANSI escape bytes into clean ASCII. */
void v1_serial_push_line(v1_serial_console_t *c, const char *raw);

/* Emit a fixed-format diagnostic beacon line (never accepts arbitrary shell input). */
int  v1_serial_send_beacon(v1_serial_console_t *c, const char *device_name, unsigned uptime_sec);

/* Seed realistic read-only headless board UART boot/status lines in simulator mode. */
void v1_serial_seed_sim(v1_serial_console_t *c);

/* Retrieve chronological line idx (0 = oldest, count-1 = newest). */
const char *v1_serial_get_line(const v1_serial_console_t *c, int idx);

/* Hardware poll (no-op on host simulator; non-blocking O_RDONLY read on V1). */
void v1_serial_poll(v1_serial_console_t *c);

/* Check if a device path is strictly within the CDC-ACM/UART allowlist. */
int  v1_serial_valid_port(const char *path);

#endif /* PLAYER_SERIAL_UI_H */
