#include "cover.h"

#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "library.h"
#include "tags.h"

static const char *const cover_names[] = {"cover", "folder", "front", "album", "albumart", "albumartsmall"};

int cover_find(const char *track_path, char *out, size_t size)
{
    char dir[LIB_PATH];
    snprintf(dir, sizeof dir, "%s", track_path);
    char *slash = strrchr(dir, '/');
    if (!slash)
        return 0;
    *slash = '\0';
    DIR *d = opendir(dir[0] ? dir : "/");
    if (!d)
        return 0;
    int best = -1;
    char best_name[256] = "";
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        const char *n = e->d_name;
        const char *dot = strrchr(n, '.');
        if (!dot || n[0] == '.')
            continue;
        if (strcasecmp(dot, ".jpg") != 0 && strcasecmp(dot, ".jpeg") != 0 && strcasecmp(dot, ".png") != 0)
            continue;
        size_t stem = (size_t)(dot - n);
        for (int i = 0; i < (int)(sizeof cover_names / sizeof cover_names[0]); i++) {
            if (strlen(cover_names[i]) == stem && strncasecmp(n, cover_names[i], stem) == 0 &&
                (best < 0 || i < best || (i == best && strcmp(n, best_name) < 0))) {
                best = i;
                snprintf(best_name, sizeof best_name, "%s", n);
            }
        }
    }
    closedir(d);
    if (best < 0)
        return 0;
    return snprintf(out, size, "%s/%s", dir, best_name) < (int)size;
}

void cover_fit(int src_w, int src_h, int box_w, int box_h, int *w, int *h)
{
    if (src_w <= 0 || src_h <= 0 || box_w <= 0 || box_h <= 0) {
        *w = *h = 0;
        return;
    }
    /* Compare src_w/src_h with box_w/box_h without division. */
    if ((long long)src_w * box_h >= (long long)src_h * box_w) {
        *w = box_w;
        *h = (int)(((long long)src_h * box_w + src_w / 2) / src_w);
    } else {
        *h = box_h;
        *w = (int)(((long long)src_w * box_h + src_h / 2) / src_h);
    }
    if (*w < 1)
        *w = 1;
    if (*h < 1)
        *h = 1;
}

void cover_scale(const uint32_t *src, int sw, int sh, uint32_t *dst, int dw, int dh)
{
    for (int y = 0; y < dh; y++) {
        /* Source rows [y0, y1) for this row; at least one. */
        int y0 = (int)((long long)y * sh / dh), y1 = (int)((long long)(y + 1) * sh / dh);
        if (y1 <= y0)
            y1 = y0 + 1;
        for (int x = 0; x < dw; x++) {
            int x0 = (int)((long long)x * sw / dw), x1 = (int)((long long)(x + 1) * sw / dw);
            if (x1 <= x0)
                x1 = x0 + 1;
            unsigned long r = 0, g = 0, b = 0, n = 0;
            for (int yy = y0; yy < y1; yy++) {
                const uint32_t *row = src + (size_t)yy * sw;
                for (int xx = x0; xx < x1; xx++) {
                    uint32_t c = row[xx];
                    r += (c >> 16) & 0xFF;
                    g += (c >> 8) & 0xFF;
                    b += c & 0xFF;
                    n++;
                }
            }
            dst[(size_t)y * dw + x] = (uint32_t)(((r + n / 2) / n) << 16 | ((g + n / 2) / n) << 8 |
                                                 ((b + n / 2) / n));
        }
    }
}

void cover_free(cover_img_t *img)
{
    if (img) {
        free(img->px);
        img->px = NULL;
        img->w = img->h = 0;
    }
}

/* ---- background loading ---- */

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static pthread_t thread;
static int running, stopping;
static cover_decoder_t decoder;
static cover_mem_decoder_t mem_decoder;

static char want_path[LIB_PATH];
static int want_w, want_h;
static unsigned want_gen, done_gen;

/* Made by the thread, not yet taken. */
static int have_result;
static cover_img_t result;
static int result_status;

/* Taken by the main thread. */
static cover_img_t cur;
static int cur_status = COVER_NONE;

/* The thread's last answer, so a track in the same folder costs nothing. */
static char last_file[LIB_PATH];
static int last_w, last_h, last_valid;

void cover_set_decoder(cover_decoder_t d)
{
    pthread_mutex_lock(&mu);
    decoder = d;
    last_valid = 0;
    pthread_mutex_unlock(&mu);
}

void cover_set_mem_decoder(cover_mem_decoder_t d)
{
    pthread_mutex_lock(&mu);
    mem_decoder = d;
    last_valid = 0;
    pthread_mutex_unlock(&mu);
}

static int fit_and_scale(cover_img_t *big, int bw, int bh, cover_img_t *out)
{
    if (big->w <= 0 || big->h <= 0 || !big->px) {
        cover_free(big);
        return COVER_BAD;
    }
    int w, h;
    cover_fit(big->w, big->h, bw, bh, &w, &h);
    out->px = malloc((size_t)w * h * sizeof *out->px);
    if (!out->px) {
        cover_free(big);
        return COVER_BAD;
    }
    out->w = w;
    out->h = h;
    cover_scale(big->px, big->w, big->h, out->px, w, h);
    cover_free(big);
    return COVER_OK;
}

static int load_file(int bw, int bh, cover_decoder_t dec, const char *file, cover_img_t *out)
{
    cover_img_t big = {0, 0, NULL};
    if (!dec || dec(file, bw, bh, &big) != 0) {
        cover_free(&big);
        return COVER_BAD;
    }
    return fit_and_scale(&big, bw, bh, out);
}

static int load_embedded(const char *track, int bw, int bh, cover_mem_decoder_t mdec,
                         cover_img_t *out)
{
    unsigned char *data = NULL;
    unsigned dsize = 0;
    if (tags_cover(track, &data, &dsize) != 1 || !data || !dsize) {
        free(data);
        return COVER_NONE;
    }
    cover_img_t big = {0, 0, NULL};
    int rc = mdec(data, dsize, bw, bh, &big);
    free(data);
    if (rc != 0) {
        cover_free(&big);
        return COVER_BAD;
    }
    return fit_and_scale(&big, bw, bh, out);
}

static void *run(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&mu);
    for (;;) {
        while (!stopping && done_gen == want_gen)
            pthread_cond_wait(&cv, &mu);
        if (stopping)
            break;
        unsigned gen = want_gen;
        char track[LIB_PATH];
        snprintf(track, sizeof track, "%s", want_path);
        int bw = want_w, bh = want_h;
        cover_decoder_t dec = decoder;
        cover_mem_decoder_t mdec = mem_decoder;
        char prev[LIB_PATH];
        snprintf(prev, sizeof prev, "%s", last_file);
        int prev_ok = last_valid && bw == last_w && bh == last_h;
        pthread_mutex_unlock(&mu);

        char file[LIB_PATH] = "";
        int found = cover_find(track, file, sizeof file);
        const char *key = found ? file : track;
        int same = prev_ok && strcmp(key, prev) == 0;
        cover_img_t img = {0, 0, NULL};
        int status = COVER_NONE;
        if (!same) {
            if (found) {
                status = load_file(bw, bh, dec, file, &img);
                if (status != COVER_OK) {
                    key = track;
                    if (mdec && track[0]) {
                        int es = load_embedded(track, bw, bh, mdec, &img);
                        if (es == COVER_OK)
                            status = COVER_OK;
                    }
                }
            } else if (mdec && track[0]) {
                status = load_embedded(track, bw, bh, mdec, &img);
            }
        }

        pthread_mutex_lock(&mu);
        if (gen == want_gen && !same) {
            cover_free(&result);
            result = img;
            result_status = status;
            have_result = 1;
            snprintf(last_file, sizeof last_file, "%s", key);
            last_w = bw;
            last_h = bh;
            last_valid = 1;
        } else {
            cover_free(&img);
        }
        done_gen = gen;
        pthread_cond_broadcast(&cv);
    }
    pthread_mutex_unlock(&mu);
    return NULL;
}

void cover_want(const char *track_path, int box_w, int box_h)
{
    pthread_mutex_lock(&mu);
    snprintf(want_path, sizeof want_path, "%s", track_path);
    want_w = box_w;
    want_h = box_h;
    want_gen++;
    stopping = 0;
    if (!running && pthread_create(&thread, NULL, run, NULL) == 0)
        running = 1;
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
}

int cover_poll(void)
{
    pthread_mutex_lock(&mu);
    int took = have_result;
    if (took) {
        cover_free(&cur);
        cur = result;
        cur_status = result_status;
        result.px = NULL;
        result.w = result.h = 0;
        have_result = 0;
    }
    pthread_mutex_unlock(&mu);
    return took;
}

const cover_img_t *cover_current(void)
{
    return cur.px ? &cur : NULL;
}

int cover_status(void)
{
    return cur_status;
}

int cover_busy(void)
{
    pthread_mutex_lock(&mu);
    int b = running && done_gen != want_gen;
    pthread_mutex_unlock(&mu);
    return b;
}

void cover_wait(void)
{
    pthread_mutex_lock(&mu);
    while (running && done_gen != want_gen)
        pthread_cond_wait(&cv, &mu);
    pthread_mutex_unlock(&mu);
}

void cover_stop(void)
{
    pthread_mutex_lock(&mu);
    int r = running;
    stopping = 1;
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
    if (r)
        pthread_join(thread, NULL);
    pthread_mutex_lock(&mu);
    running = 0;
    stopping = 0;
    done_gen = want_gen;
    cover_free(&result);
    have_result = 0;
    last_valid = 0;
    pthread_mutex_unlock(&mu);
    cover_free(&cur);
    cur_status = COVER_NONE;
}
