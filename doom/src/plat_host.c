/* A stand-in without a screen: the clock only moves when Doom waits, the keys come from a
 * script (DOOM_SCRIPT), pictures go to DOOM_OUT.
 *   MS press KEY HOLD_MS | MS touch X Y | MS lift | MS state | MS shot NAME | MS loud | MS end */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "main.h"
#include "mix.h"
#include "plat.h"

static uint16_t page[240 * 320];
static uint32_t now, up_at[PK_N];
static int sound;
static struct { uint32_t at; char what[12], a[40]; int b, c; } s[128];
static int n, cur;

int plat_open(void)
{
    char l[128];
    FILE *f = fopen(getenv("DOOM_SCRIPT") ? getenv("DOOM_SCRIPT") : "", "r");
    while (f && n < 128 && fgets(l, sizeof l, f))
        if (sscanf(l, "%u %11s %39s %d", &s[n].at, s[n].what, s[n].a, &s[n].b) >= 2)
            n++;
    if (f)
        fclose(f);
    return n ? 0 : -1;
}
void plat_close(void) {}
uint32_t plat_ms(void) { return now; }
void plat_wait(uint32_t ms) { now += ms; }
uint16_t *plat_page(int *stride) { *stride = 240; return page; }
void plat_show(void)
{
    static int16_t b[735 * 2];
    now += 5;
    if (sound)
        mix_render(b, 735);
}
void plat_sleep(void) { now += 1000; }
int plat_sound(void) { sound = 1; return 0; }

void plat_input(pad_t *p, const pad_ctx_t *c)
{
    static const char *const key[PK_N] = {"play", "next", "prev", "volup", "voldown", "power"};
    for (int k = 0; k < PK_N; k++)
        if (up_at[k] && now >= up_at[k])
            pad_button(p, (pad_key_t)k, 0, now, c), up_at[k] = 0;
    for (; cur < n && now >= s[cur].at; cur++) {
        char l[200];
        if (strcmp(s[cur].what, "press") == 0) {
            for (int k = 0; k < PK_N; k++)
                if (strcmp(key[k], s[cur].a) == 0)
                    pad_button(p, (pad_key_t)k, 1, now, c), up_at[k] = now + (uint32_t)s[cur].b;
            cur++;
            return;                    /* the next sees what this one did */
        } else if (strcmp(s[cur].what, "touch") == 0) {
            pad_touch(p, 1, atoi(s[cur].a), s[cur].b, now);
        } else if (strcmp(s[cur].what, "lift") == 0) {
            pad_touch(p, 0, 0, 0, now);
        } else if (strcmp(s[cur].what, "state") == 0) {
            main_state(l, sizeof l);
            printf("%s\n", l);
        } else if (strcmp(s[cur].what, "loud") == 0) {
            printf("loud=%d\n", mix_loudest());
        } else if (strcmp(s[cur].what, "shot") == 0) {
            snprintf(l, sizeof l, "%s/%s.raw", getenv("DOOM_OUT"), s[cur].a);
            FILE *f = fopen(l, "wb");
            if (f)
                fwrite(page, sizeof page, 1, f), fclose(f);
        } else if (strcmp(s[cur].what, "end") == 0) {
            fflush(stdout);
            exit(0);
        }
    }
}
