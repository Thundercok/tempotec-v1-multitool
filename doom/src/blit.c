#include "blit.h"

void blit_panel(uint16_t *dst, int stride, const uint8_t *src, const uint16_t pal[256], int rot)
{
    for (int py = 0; py < 320; py++, dst += stride) {
        const uint8_t *s = src + (rot == 90 ? py : 319 - py);
        uint16_t *d = rot == 90 ? dst + 239 : dst;
        const int step = rot == 90 ? -1 : 1;
        for (int i = 0; i < 40; i++, s += 5 * 320, d += 6 * step) {      /* 5 rows become 6 */
            const uint16_t a = pal[s[0]];
            d[0] = a;
            d[step] = a;
            d[2 * step] = pal[s[320]];
            d[3 * step] = pal[s[640]];
            d[4 * step] = pal[s[960]];
            d[5 * step] = pal[s[1280]];
        }
    }
}

void blit_unrotate(int px, int py, int rot, int *x, int *y)
{
    *x = rot == 90 ? py : 319 - py;
    *y = rot == 90 ? 239 - px : px;
}
