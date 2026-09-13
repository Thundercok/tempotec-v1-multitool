/* The first thing on the screen of our own OS (docs/own-os.md): the picture of
 * Home that the player saved when it was switched off, and a line that grows
 * with the real steps of the start-up. No logo.
 *
 *   v1-boot SAVED SPARE
 *
 * SAVED  the player's picture on userdata; used when it is there in time
 * SPARE  the empty Home in the image, for the first start
 *
 * A picture is the panel's pixels, RGB565, rows from the top; the player adds
 * the colour of the line as two more bytes. rcS writes "step of" to
 * /run/v1-step. This ends when step = of, or after 20 s; it never holds up the
 * start. It writes nothing but the screen, the backlight and two marks in /run.
 *
 * Built by build.sh for the V1. V1_ROOT is a fake root for the tests; there
 * /dev/fb0 is a plain file of 240 x 320. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <linux/fb.h>
#endif

#define LINE_Y 294              /* the upper edge of the help bar */
#define LINE_H 2
#define TICK_MS 20
#define SCREEN_WAIT_MS 5000     /* the panel's driver loads late */
#define SAVED_WAIT_MS 300       /* userdata, once the panel is there */
#define GIVE_UP_MS 20000

static const char *root;
static int fb = -1, w = 240, h = 320, stride = 480, real;
static uint8_t *px;
static size_t px_len;

static const char *at(const char *p)
{
    static char s[512];
    snprintf(s, sizeof s, "%s%s", root, p);
    return s;
}

static void nap(int ms)
{
    struct timespec t = {ms / 1000, (ms % 1000) * 1000000L};
    nanosleep(&t, NULL);
}

static int put(const char *path, const char *text)
{
    int fd = open(at(path), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return -1;
    int ok = write(fd, text, strlen(text)) == (ssize_t)strlen(text);
    close(fd);
    return ok ? 0 : -1;
}

/* Maps the panel. -1: not there yet, or not one we know. */
static int panel(void)
{
    fb = open(at("/dev/fb0"), O_RDWR);
    if (fb < 0)
        return -1;
    px_len = (size_t)stride * h;
#ifdef __linux__
    struct fb_var_screeninfo var;
    struct fb_fix_screeninfo fix;
    if (ioctl(fb, FBIOGET_VSCREENINFO, &var) == 0 && ioctl(fb, FBIOGET_FSCREENINFO, &fix) == 0) {
        if (var.bits_per_pixel != 16 || var.red.offset != 11 || var.green.length != 6)
            exit(1);
        real = 1;
        w = (int)var.xres;
        h = (int)var.yres;
        stride = (int)fix.line_length;
        px_len = fix.smem_len;
    }
#endif
    if (!real && ftruncate(fb, (off_t)px_len) != 0)
        exit(1);
    px = mmap(NULL, px_len, PROT_READ | PROT_WRITE, MAP_SHARED, fb, 0);
    if (px == MAP_FAILED || (size_t)stride * h > px_len)
        exit(1);
    return 0;
}

/* The panel only shows what it is told to. */
static void show(void)
{
#ifdef __linux__
    struct fb_var_screeninfo var;
    if (real && ioctl(fb, FBIOGET_VSCREENINFO, &var) == 0) {
        var.yoffset = 0;
        ioctl(fb, FBIOPAN_DISPLAY, &var);
    }
#endif
}

/* Copies the picture; *line gets its last two bytes when they are there. */
static int picture(const char *path, uint16_t *line)
{
    size_t want = (size_t)w * h * 2, n = 0;
    uint8_t *b = malloc(want + 2);
    int fd = open(at(path), O_RDONLY);
    ssize_t k;
    struct stat st;
    if (!b || fd < 0 || fstat(fd, &st) != 0 || ((size_t)st.st_size != want && (size_t)st.st_size != want + 2)) {
        free(b);
        if (fd >= 0)
            close(fd);
        return -1;
    }
    while (n < want + 2 && (k = read(fd, b + n, want + 2 - n)) > 0)
        n += (size_t)k;
    close(fd);
    if (n < want) {
        free(b);
        return -1;
    }
    for (int y = 0; y < h; y++)
        memcpy(px + (size_t)y * stride, b + (size_t)y * w * 2, (size_t)w * 2);
    if (n == want + 2)
        *line = (uint16_t)(b[want] | b[want + 1] << 8);
    free(b);
    return 0;
}

int main(int argc, char **argv)
{
    uint16_t line = 0xD1C3;                      /* the red of the Paper style */
    int waited = 0, drawn = 0;
    if (argc != 3) {
        fprintf(stderr, "usage: v1-boot SAVED SPARE\n");
        return 2;
    }
    root = getenv("V1_ROOT");
    if (!root)
        root = "";
    for (; panel() != 0; waited += TICK_MS) {
        if (waited >= SCREEN_WAIT_MS)
            return 1;
        nap(TICK_MS);
    }
    /* rcS makes v1-data-done when userdata is mounted, or will not be. */
    for (int i = 0; i < SAVED_WAIT_MS && access(at("/run/v1-data-done"), F_OK) != 0; i += TICK_MS)
        nap(TICK_MS);
    if (picture(argv[1], &line) != 0 && picture(argv[2], &line) != 0)
        return 1;
    show();
    put("/run/v1-picture", "1\n");               /* the player: draw no start screen of your own */
    nap(real ? 100 : 0);                         /* the panel takes the picture before it is lit */
    put("/sys/class/backlight/backlight_pwm0/brightness", "60\n");

    for (int ms = 0; ms < GIVE_UP_MS; ms += TICK_MS) {
        int step = 0, of = 0;
        FILE *f = fopen(at("/run/v1-step"), "r");
        if (f) {
            if (fscanf(f, "%d %d", &step, &of) != 2)
                of = 0;
            fclose(f);
        }
        if (of > 0) {
            int to = step >= of ? w : step > 0 ? w * step / of : 0;
            if (to > drawn) {
                for (int y = LINE_Y; y < LINE_Y + LINE_H && y < h; y++)
                    for (int x = drawn; x < to; x++)
                        memcpy(px + (size_t)y * stride + x * 2, &line, 2);
                drawn = to;
                show();
            }
            if (step >= of)
                break;
        }
        nap(TICK_MS);
    }
    return 0;
}
