/* Deleted files from sticks made here: FAT32 behind a partition table, exFAT, and one
 * whose format is not known. What is still in use is left alone, what is in pieces is
 * not passed off as whole, and the stick is not touched. */
#include <dirent.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/recover.h"
#include "../src/toolbox.h"

static int pass, fail;
#define OK(c, what) do { if (c) pass++; else { fail++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

static uint8_t b[1 << 20];
static size_t n;
static void add(const void *p, size_t k) { memcpy(b + n, p, k); n += k; }
static void be32(uint32_t v) { uint8_t x[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v}; add(x, 4); }
static void le(uint8_t *p, uint64_t v, int k) { for (int i = 0; i < k; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static void noise(size_t k) { static unsigned r = 7; while (k--) { r = r * 1103515245 + 12345; uint8_t c = (uint8_t)(r >> 16); b[n++] = c == 0xff || c == '%' || c == 'P' ? 1 : c; } }

static void jpg(size_t body)
{
    n = 0;
    add("\xff\xd8\xff\xe1\x00\x08" "Exif\0\0", 12);
    add("\xff\xda\x00\x04\x01\x02", 6);
    noise(body);
    add("\xff\x00\xff\xd3", 4);        /* not the end: a stuffed 0, a restart */
    noise(body);
    add("\xff\xd9", 2);
}
static void png(void)
{
    n = 0;
    add("\x89PNG\r\n\x1a\n", 8);
    be32(13), add("IHDR", 4), noise(17);
    be32(5000), add("IDAT", 4), noise(5004);
    be32(0), add("IEND\xae\x42\x60\x82", 8);
}
static void pdf(void)
{
    n = 0;
    add("%PDF-1.4\n", 9), noise(3000), add("%%EOF\n", 6), noise(9000), add("%%EOF\r\n", 7);
}
static void docx(void)
{
    uint8_t e[22] = "PK\5\6";
    n = 0;
    add("PK\3\4", 4), noise(26 + 6000);
    size_t cd = n;
    add("PK\1\2", 4), noise(42), add("word/document.xml", 17);
    le(e + 12, n - cd, 4), le(e + 16, cd, 4);
    add(e, 22);
}
static void mp4(size_t body)
{
    n = 0;
    be32(20), add("ftypisom\0\0\2\0isom", 16);
    be32((uint32_t)body + 8), add("mdat", 4), noise(body);
    be32(108), add("moov", 4), noise(100);
}

static int img;
static uint64_t base;
static void put(uint64_t at, const void *p, size_t k) { if (pwrite(img, p, k, (off_t)(base + at)) != (ssize_t)k) fail++; }

/* What each find was, by its hash, whatever the number it was given. */
static char want[16][65];
static int nwant;
static void expect(void) { v1_sha256_hex(b, n, want[nwant++]); }
static int came_back(const char *dir)
{
    int hit = 0, files = 0;
    DIR *d = opendir(dir);
    for (struct dirent *e; d && (e = readdir(d));) {
        char p[400], h[65];
        if (e->d_name[0] == '.')
            continue;
        files++;
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        if (v1_sha256_file_hex(p, h) != 0)
            continue;
        for (int i = 0; i < nwant; i++)
            hit += strcmp(h, want[i]) == 0;
    }
    if (d)
        closedir(d);
    return files == nwant ? hit : -files;
}

static int told;
static void tell(const rv_info_t *i) { told += i->done <= i->total; }

int main(void)
{
    char top[] = "/tmp/recoverXXXXXX", f[64], out[64], before[65], after[65];
    volatile int stop = 0;
    rv_info_t r;
    if (!mkdtemp(top))
        return 1;

    /* FAT32 in the first partition: 512-byte clusters, 70000 of them */
    snprintf(f, sizeof f, "%s/fat32.img", top);
    img = open(f, O_RDWR | O_CREAT, 0600);
    enum { FSZ = 548, RES = 32, NC = 70000, FHEAP = (RES + 2 * FSZ) * 512 };
    uint8_t s[512] = {0};
    base = 0;
    s[446 + 4] = 0x0c, le(s + 446 + 8, 2048, 4), s[510] = 0x55, s[511] = 0xaa;
    put(0, s, 512);
    base = 2048 * 512;
    memset(s, 0, sizeof s);
    le(s + 11, 512, 2), s[13] = 1, le(s + 14, RES, 2), s[16] = 2, le(s + 32, RES + 2 * FSZ + NC, 4), le(s + 36, FSZ, 4);
    s[510] = 0x55, s[511] = 0xaa;
    put(0, s, 512);
    put(FHEAP + (uint64_t)NC * 512 - 1, "", 1);
#define FC(c) (FHEAP + (uint64_t)((c) - 2) * 512)
#define USED(c) put(RES * 512ull + (c) * 4ull, "\xff\xff\xff\x0f", 4)
    USED(2);
    jpg(3000), expect(), put(FC(100), b, n);
    png(), expect(), put(FC(100 + 13), b, n);            /* right behind it */
    pdf(), expect(), put(FC(400), b, n);
    docx(), expect(), put(FC(900), b, n);
    mp4(700000), expect(), put(FC(2000), b, n);          /* longer than one block */
    jpg(500), expect(), put(FC(69990), b, n);            /* at the very end */
    jpg(3100), put(FC(5000), b, n);                      /* not deleted: still in use */
    for (int c = 5000; c < 5013; c++)
        USED(c);
    jpg(3200), put(FC(6000), b, n), USED(6006);          /* something new lies in it */
    png(), put(FC(7000), b, 2000);                       /* cut short */
    v1_sha256_file_hex(f, before);
    snprintf(out, sizeof out, "%s/a", top);
    OK(rv_scan(f, out, &r, tell, &stop) == 0 && r.state == RV_DONE, "FAT32: to the end");
    OK(!r.all && r.found[RV_JPG] == 2 && r.found[RV_PNG] == 1 && r.found[RV_PDF] == 1 && r.found[RV_ZIP] == 1 && r.found[RV_VID] == 1, "each kind counted");
    OK(came_back(out) == 6, "all six, bit for bit, and nothing else");
    OK(r.broken == 2, "in pieces, or cut: said, not saved");
    OK(r.done == r.total && told > 6 && r.last[0], "it told how far it was");
    v1_sha256_file_hex(f, after);
    OK(strcmp(before, after) == 0, "the stick is as it was");
    snprintf(f, sizeof f, "%s/a/0004.docx", top);
    OK(access(f, F_OK) == 0, "a Word file is called one");
    close(img);

    /* exFAT, no partition table: 4 KB clusters */
    snprintf(f, sizeof f, "%s/exfat.img", top);
    img = open(f, O_RDWR | O_CREAT, 0600);
    base = 0;
    memset(s, 0, sizeof s);
    memcpy(s + 3, "EXFAT   ", 8), le(s + 88, 256, 4), le(s + 92, 1000, 4), le(s + 96, 5, 4), s[108] = 9, s[109] = 3, s[510] = 0x55, s[511] = 0xaa;
    put(0, s, 512);
#define EC(c) (256 * 512ull + (uint64_t)((c) - 2) * 4096)
    uint8_t e[32] = {0x81}, map[125] = {0x0f};
    le(e + 20, 2, 4), le(e + 24, 125, 8);
    put(EC(5), e, 32);
    put(EC(1001), "", 1);
    nwant = 0;
    jpg(20000), expect(), put(EC(50), b, n);
    jpg(21000), put(EC(200), b, n);
    for (int c = 200; c < 212; c++)
        map[(c - 2) / 8] |= (uint8_t)(1 << ((c - 2) % 8));
    put(EC(2), map, sizeof map);
    snprintf(out, sizeof out, "%s/b", top);
    OK(rv_scan(f, out, &r, tell, &stop) == 0 && !r.all && came_back(out) == 1, "exFAT: the deleted one, not the other");
    close(img);

    /* No format known: everything is looked at */
    snprintf(f, sizeof f, "%s/raw.img", top);
    img = open(f, O_RDWR | O_CREAT, 0600);
    put(2 << 20, "", 1);
    nwant = 0;
    pdf(), expect(), put(300 * 4096, b, n);
    snprintf(out, sizeof out, "%s/c", top);
    OK(rv_scan(f, out, &r, tell, &stop) == 0 && r.all && came_back(out) == 1, "an unknown format: all of it");
    stop = 1;
    OK(rv_scan(f, out, &r, tell, &stop) != 0 && r.state == RV_STOPPED, "stops when asked");
    stop = 0;
    OK(rv_scan("/nope", out, &r, tell, &stop) != 0 && r.state == RV_FAILED && strstr(r.why, "stick"), "no stick: says so");
    OK(rv_scan(f, "/dev/null/x", &r, tell, &stop) != 0 && strstr(r.why, "card"), "no card: says so");
    close(img);

    /* What is plugged in */
    char p[200];
    const char *const mk[] = {"sys", "sys/block", "sys/block/sda", "sys/block/sda/device", "sys/block/sdb", "sys/block/mmcblk0"};
    for (int i = 0; i < 6; i++)
        snprintf(p, sizeof p, "%s/%s", top, mk[i]), mkdir(p, 0755);
    const char *const fl[][2] = {{"sda/size", "2000\n"}, {"sda/device/vendor", "SanDisk \n"}, {"sda/device/model", "Ultra   \n"}, {"sdb/size", "0\n"}, {"mmcblk0/size", "9000\n"}};
    for (int i = 0; i < 5; i++) {
        snprintf(p, sizeof p, "%s/sys/block/%s", top, fl[i][0]);
        FILE *h = fopen(p, "w");
        if (h)
            fputs(fl[i][1], h), fclose(h);
    }
    rv_source_t src[4];
    snprintf(p, sizeof p, "%s/sys", top);
    OK(rv_sources(p, "/dev", src, 4) == 1 && strcmp(src[0].name, "SanDisk Ultra") == 0 && strcmp(src[0].dev, "/dev/sda") == 0 && src[0].bytes == 1024000,
       "the stick by its name; never the V1's own card");

    snprintf(p, sizeof p, "rm -rf %s", top);
    if (system(p) != 0)
        fail++;
    printf("recover: %d passed, %d failed\n", pass, fail);
    return fail != 0;
}
