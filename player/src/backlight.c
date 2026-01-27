#include "backlight.h"

#ifdef PLAYER_DEVICE
#include <stdio.h>

#define BRIGHTNESS "/sys/class/backlight/backlight_pwm0/brightness"
#define BRIGHT_DEFAULT 30

static int saved = BRIGHT_DEFAULT;
static int lit = 1;

static int read_value(int *v)
{
    FILE *f = fopen(BRIGHTNESS, "r");
    if (!f)
        return -1;
    int n = fscanf(f, "%d", v);
    fclose(f);
    return n == 1 ? 0 : -1;
}

static void write_value(int v)
{
    FILE *f = fopen(BRIGHTNESS, "w");
    if (!f)
        return;
    fprintf(f, "%d\n", v);
    fclose(f);
}

void backlight_init(void)
{
    int v;
    if (read_value(&v) == 0 && v > 0)
        saved = v;
}

void backlight_set(int on)
{
    if (on == lit)
        return;
    lit = on;
    write_value(on ? saved : 0);
}

void backlight_close(void)
{
    if (!lit)
        backlight_set(1);
}
#else
void backlight_init(void) {}
void backlight_set(int on) { (void)on; }
void backlight_close(void) {}
#endif
