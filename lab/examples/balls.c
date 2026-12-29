/* Balls that fall, bounce and ring. Play: ten more. Finger: they come to it. */
#include "v1lab.h"

#define N 120
static struct { float x, y, vx, vy, r; unsigned c; } b[N];
static int n;

static void more(int k)
{
    static const unsigned c[] = {0xD03818, 0xF4F0EA, 0xE8A33D, 0x3D8FE8, 0x5BC27A};
    for (; k-- && n < N; n++) {
        b[n].x = 40 + (float)lab_random() * 160, b[n].y = 40;
        b[n].vx = (float)lab_random() * 200 - 100, b[n].vy = 0;
        b[n].r = 4 + (float)lab_random() * 8, b[n].c = c[n % 5];
    }
}

int main(void)
{
    char s[64];
    lab_begin();
    more(10);
    printf("balls: Play for ten more\n");
    while (lab_frame()) {
        int tx, ty, on = lab_touch(&tx, &ty);
        float dt = (float)lab_dt();
        if (dt > 0.05f)
            dt = 0.05f;
        if (lab_pressed('P'))
            more(10), printf("%d balls\n", n);
        gfx_clear(0x181410);
        for (int i = 0; i < n; i++) {
            b[i].vy += 500 * dt;
            if (on)
                b[i].vx += ((float)tx - b[i].x) * 12 * dt, b[i].vy += ((float)ty - b[i].y) * 12 * dt - 500 * dt;
            b[i].x += b[i].vx * dt, b[i].y += b[i].vy * dt;
            if (b[i].x < b[i].r || b[i].x > W - b[i].r)
                b[i].vx *= -0.9f, b[i].x = b[i].x < b[i].r ? b[i].r : W - b[i].r;
            if (b[i].y > H - b[i].r) {
                if (b[i].vy > 150)
                    lab_tone(1600 / b[i].r * 2, 0.3, b[i].vy / 4000);
                b[i].vy *= -0.85f, b[i].y = H - b[i].r;
            }
            gfx_circle((int)b[i].x, (int)b[i].y, (int)b[i].r, b[i].c);
        }
        snprintf(s, sizeof s, "%d balls, %.0f a second", n, 1 / lab_dt());
        gfx_text(&font_g9, 8, 16, s, 0x8A8070, 0);
    }
}
