/* Doom on the V1: doom WAD SAVE_DIR [-rot 90|270] [-nosound] [-time SECONDS] [-- what Doom itself takes] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "blit.h"
#include "doomgeneric.h"
#include "doomkeys.h"
#include "doomstat.h"
#include "i_video.h"
#include "m_controls.h"
#include "main.h"
#include "plat.h"

extern int messageToPrint, saveStringEnter, saveSlot;
extern boolean messageNeedsInput;
extern char savegamestrings[10][24];

static pad_t pad;
static int rot = 90;
static uint16_t pal[256];
static uint32_t t0, frames, limit;

static void context(pad_ctx_t *c)
{
    memset(c, 0, sizeof *c);
    c->question = messageToPrint && messageNeedsInput;
    c->menu = menuactive || gamestate != GS_LEVEL || demoplayback;
    c->naming_empty = menuactive && saveStringEnter && !savegamestrings[saveSlot][0];
    snprintf(c->level, sizeof c->level, "E%dM%d", gameepisode % 10, gamemap % 10);
}

void main_state(char *o, size_t cap)
{
    player_t *p = &players[consoleplayer];
    snprintf(o, cap, "state=%s menu=%d e=%d m=%d x=%d y=%d weapon=%d health=%d ammo=%d",
             gamestate == GS_LEVEL ? demoplayback ? "DEMO" : "LEVEL" : gamestate == GS_DEMOSCREEN ? "DEMOSCREEN" : "OTHER", menuactive ? 1 : 0,
             gameepisode, gamemap, p->mo ? p->mo->x >> 16 : 0, p->mo ? p->mo->y >> 16 : 0, (int)p->readyweapon, p->health, p->ammo[am_clip]);
}

static void bye(void)
{
    static int once;
    if (once++)
        return;
    plat_close();
    if (frames && plat_ms() > t0 + 1000) {
        uint32_t ms = plat_ms() - t0;
        fprintf(stderr, "doom: %u pictures in %u.%u s, %u.%u a second; %u steps of the game, %u.%u a second\n", frames, ms / 1000,
                ms / 100 % 10, frames * 1000 / ms, (uint32_t)((uint64_t)frames * 10000 / ms % 10), (unsigned)gametic,
                (unsigned)gametic * 1000 / ms, (unsigned)((uint64_t)gametic * 10000 / ms % 10));
    }
}

void DG_Init(void) {}
void DG_SetWindowTitle(const char *t) { (void)t; }
void DG_SleepMs(uint32_t ms) { plat_wait(ms); }
uint32_t DG_GetTicksMs(void) { return plat_ms(); }

void DG_DrawFrame(void)
{
    if (palette_changed) {
        palette_changed = false;
        for (int i = 0; i < 256; i++)
            pal[i] = (uint16_t)((colors[i].r >> 3) << 11 | (colors[i].g >> 2) << 5 | colors[i].b >> 3);
    }
    int stride;
    uint16_t *to = plat_page(&stride);
    if (!frames++)
        t0 = plat_ms();
    blit_panel(to, stride, DG_ScreenBuffer, pal, rot);
    plat_show();
}

int DG_GetKey(int *pressed, unsigned char *key)
{
    pad_ctx_t c;
    context(&c);
    plat_input(&pad, &c);
    pad_tick(&pad, plat_ms());
    return pad_get(&pad, pressed, key);
}

int main(int argc, char **argv)
{
    static char *a[24];
    int n = 0, sound = 1;
    char wad[1024];
    if (argc < 3 || !realpath(argv[1], wad)) {
        fprintf(stderr, "usage: doom WAD SAVE_DIR [-rot 90|270] [-nosound] [-time SECONDS] [-- ...]\n");
        return 2;
    }
    int own = argc;
    for (int i = 3; i < argc; i++) {
        if (strcmp(argv[i], "--") == 0) {
            own = i + 1;
            break;
        }
        if (strcmp(argv[i], "-rot") == 0 && i + 1 < argc)
            rot = atoi(argv[++i]) == 270 ? 270 : 90;
        else if (strcmp(argv[i], "-time") == 0 && i + 1 < argc)
            limit = (uint32_t)atoi(argv[++i]) * 1000;
        else if (strcmp(argv[i], "-nosound") == 0)
            sound = 0;
    }
    mkdir(argv[2], 0755);
    if (chdir(argv[2]) != 0) {
        perror("doom: the save folder");
        return 3;
    }
    pad_init(&pad, rot);
    if (plat_open() != 0)
        return 3;
    atexit(bye);
    key_nextweapon = PAD_KEY_NEXTWEAPON;
    key_prevweapon = PAD_KEY_PREVWEAPON;
    a[n++] = "doom", a[n++] = "-iwad", a[n++] = wad, a[n++] = "-nogui";
    if (!sound)
        a[n++] = "-nosound";
    for (int i = own; i < argc && n < 24; i++)
        a[n++] = argv[i];
    doomgeneric_Create(n, a);
    for (;;) {
        doomgeneric_Tick();
        pad_cmd_t c = pad_command(&pad);
        if (c == PAD_QUIT || (limit && plat_ms() - t0 >= limit))
            exit(0);
        if (c == PAD_SLEEP) {
            pad_release_all(&pad);
            doomgeneric_Tick();        /* so that it sees the keys go up */
            plat_sleep();
        }
    }
}
