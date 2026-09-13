/*
 * test_serial.c — Unit tests for USB-Serial (CDC-ACM) Pocket Console.
 */
#include <stdio.h>
#include <string.h>

#include "serial_ui.h"

static int fails = 0;

static void check(int cond, const char *msg)
{
    if (cond) printf("PASS %s\n", msg);
    else { printf("FAIL %s\n", msg); fails++; }
}

int main(void)
{
    v1_serial_console_t c;
    v1_serial_init(&c);
    check(c.baud == 115200 && c.count == 0, "init defaults to 115200 8N1 empty buffer");
    check(v1_serial_set_baud(&c, 9600) == 0 && c.baud == 9600, "accepts allowlisted baud 9600");
    check(v1_serial_set_baud(&c, 12345) != 0 && c.baud == 9600, "rejects invalid baud 12345");
    check(v1_serial_cycle_baud(&c) == 57600 && v1_serial_cycle_baud(&c) == 115200, "cycles baud presets cleanly");

    /* Port allowlist enforcement */
    check(v1_serial_valid_port("/dev/ttyGS0") == 1, "allows /dev/ttyGS0");
    check(v1_serial_valid_port("/dev/ttyACM0") == 1, "allows /dev/ttyACM0");
    check(v1_serial_valid_port("/etc/passwd") == 0, "rejects non-serial path /etc/passwd");
    check(v1_serial_valid_port("/dev/ttyACM0;rm") == 0, "rejects shell metachars in port");

    /* ANSI escape & control byte stripping */
    v1_serial_push_line(&c, "\x1b[31mERROR\x1b[0m\tboot\x07ok\r\n");
    check(c.count == 1 && strcmp(v1_serial_get_line(&c, 0), "ERROR bootok") == 0,
          "strips ANSI CSI escapes and control bytes safely");

    /* Beacon emission */
    check(v1_serial_send_beacon(&c, "V1 MULTITOOL", 42) == 0 && c.beacons_sent == 1,
          "emits fixed-format diagnostic beacon");
    check(strstr(v1_serial_get_line(&c, c.count - 1), "BEACON #1 115200 8N1 up=42s") != NULL,
          "beacon line includes counter, baud, and uptime");

    /* Ring wrap */
    for (int i = 0; i < V1_SERIAL_MAX_LINES + 10; i++) {
        char buf[32];
        snprintf(buf, sizeof buf, "line-%d", i);
        v1_serial_push_line(&c, buf);
    }
    check(c.count == V1_SERIAL_MAX_LINES, "ring buffer caps cleanly at V1_SERIAL_MAX_LINES");
    check(strcmp(v1_serial_get_line(&c, c.count - 1), "line-73") == 0, "newest line preserved after wrap");

    printf("serial_ui: %s\n", fails == 0 ? "all checks OK" : "FAILED");
    return fails ? 1 : 0;
}
