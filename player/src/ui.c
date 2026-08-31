#include "ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "backlight.h"
#include "engine.h"
#include "gfx.h"
#include "index.h"
#include "library.h"
#include "settings.h"
#include "tags.h"
#include "tools_ui.h"

#define SCREEN_W 240
#define SCREEN_H 320

/* Screens: Home (tiles), the library, Now Playing, Favourites, the queue,
 * Artists / Albums / their tracks, Search, Recent, Most played, the
 * two settings pages, and the Multitool deck. */
typedef enum { MODE_HOME, MODE_BROWSE, MODE_NOW, MODE_FAVS, MODE_SETTINGS, MODE_QUEUE,
               MODE_ARTISTS, MODE_ALBUMS, MODE_TRACKS, MODE_SEARCH, MODE_RECENT,
               MODE_TOP, MODE_USB, MODE_GROUP, MODE_TOOLS } mode_t_;
typedef enum { PAGE_PLAYBACK, PAGE_SETTINGS } page_t;

/* Reload palette, from the theme prototype (THEME_PRESETS "reload" in
 * prototype/src/data/v1ReferenceData.ts). 0xRRGGBB. */
#define C_BG      RGB(0x05, 0x08, 0x11)
#define C_CAVITY  RGB(0x08, 0x0D, 0x1B)
#define C_SCAN    RGB(0x0B, 0x12, 0x25)
#define C_SURF    RGB(0x0C, 0x14, 0x28)
#define C_SURFHI  RGB(0x13, 0x21, 0x42)
#define C_HAIR    RGB(0x1D, 0x2D, 0x52)
#define C_ACCENT  RGB(0x25, 0x63, 0xEB)
#define C_SECOND  RGB(0x38, 0xBD, 0xF8)
#define C_HOT     RGB(0xFA, 0xCC, 0x15)
#define C_FG      RGB(0xF4, 0xF7, 0xFC)
#define C_MUTED   RGB(0x98, 0xAE, 0xCB)
#define C_DIM     RGB(0x5C, 0x73, 0x96)
#define C_TRACK   RGB(0x19, 0x29, 0x4B)

#define HDR_H 34     /* list header with the slanted ribbon */
#define BAR_H 18     /* count bar under it */
#define LIST_Y (HDR_H + BAR_H)
#define ROW_H 46     /* two-line rows */
#define MINI_H 34    /* mini Now Playing bar at the bottom of lists */
#define SET_ROW_H 34 /* settings rows */
#define VOL_SHOW_MS 1500
#define TOAST_MS 1600
#define BATT_POLL_MS 30000
#define POS_SAVE_MS 30000   /* how often the resume position is written */
#define SKIP_WAIT_MS 420    /* Next/Prev in Now Playing: a hold seeks instead */
#define FAV_MAX 256
#define Q_MAX 512
#define N_TILES 10  /* screens reached from Home, numbered 1-10 (open_tile) */
#define N_HOME 5    /* Home: Now Playing card (0), 4 music cards (1-4), Multitool (5) */
#define HOME_SHUFFLE 3
#define HOME_TOOLS 5

/* Home cards 1, 2 and 4 open a short list (a group) of the screens 1-10. */
typedef struct { const char *name; int n; int tiles[4]; } hgroup_t;
static const hgroup_t hgroups[] = {
    {"LIBRARY", 4, {1, 2, 3, 4}},     /* Folders, Artists, Albums, Search */
    {"LISTS", 4, {5, 6, 8, 7}},       /* Recent, Top plays, Favourites, Queue */
    {"SETTINGS", 2, {9, 10}},         /* Playback, Settings */
};
static int home_group = -1;           /* the group open (or left for a screen), -1 none */
static int grp_cursor;

enum { REP_OFF, REP_ALL, REP_ONE };

static char root[LIB_PATH];
static char dir[LIB_PATH];           /* folder being browsed */
static lib_entry_t ents[LIB_MAX];
static int nents;
static int cursor, top;

/* What is playing: the files of one folder, or a list of paths (the
 * favourites, an artist, an album). order[] is the play order (shuffled or
 * not); pidx is the position in it. */
enum { SRC_FOLDER, SRC_PATHS };
static int psrc = SRC_FOLDER;
static lib_entry_t plist[LIB_MAX];   /* SRC_FOLDER: files of pdir */
static char ppaths[LIB_MAX][LIB_PATH]; /* SRC_PATHS: the paths, copied */
static int nplist;
static int order[LIB_MAX];
static int pidx = -1;
static int queued = -1;              /* position the engine will move to next */
static char pdir[LIB_PATH];

/* The play queue: tracks to play before the list goes on. "Play next"
 * puts one at the front, "Add to queue" at the end. */
static char uq[Q_MAX][LIB_PATH];
static int nq, q_cursor, q_top;
static int from_queue;               /* the loaded track came from the queue */
static int q_dirty;                  /* changed since it was last saved */
static mode_t_ q_back = MODE_HOME;   /* where Back leaves the queue to */
enum { NX_NONE, NX_SAME, NX_QUEUE, NX_LIST };
static int next_kind;                /* what the engine will move to next */
static char next_ui_path[LIB_PATH];

/* Play hold opens a small menu of what can be done with the entry. */
typedef enum { M_PLAY_NEXT, M_ADD_QUEUE, M_FAV, M_ADD_FOLDER, M_SHOW_QUEUE,
               M_PLAY_NOW, M_MOVE_TOP, M_REMOVE, M_CLEAR, M_ADD_ALL,
               M_SHUFFLE, M_DELETE, M_DEL_YES, M_DEL_NO } mitem_t;
static int menu_on, menu_cursor, menu_n, menu_index;
static int menu_confirm;             /* the menu asks "delete?" */
static mode_t_ menu_mode;            /* the screen the menu opened on */
static mitem_t menu_items[8];
static char menu_path[LIB_PATH];

static char favs[FAV_MAX][LIB_PATH];
static int nfav, fav_cursor, fav_top;

static mode_t_ mode = MODE_BROWSE;
static mode_t_ now_back = MODE_BROWSE;   /* where Back leaves Now Playing to */
static page_t page;
static int home_cursor, set_cursor;
static int dirty = 1;
static int screen_on = 1;           /* 0: backlight off, nothing is drawn */
static long last_key_ms;            /* time of the last key */
static long now_cache;              /* last ui_tick time */
static long vol_until_ms;           /* show the volume until then */
static int vol_shown;
static int batt_pct = -1, batt_charging;   /* -1: no battery info */
static long batt_next_ms;
static int key_repeats;             /* of the action being handled */
static long jump_until_ms;
#define JUMP_SHOW_MS 700
#define LETTER_REPEATS 20   /* a key held this long jumps a letter at a time */

/* Scrolling titles: text too wide for its box waits, then scrolls left
 * and comes round again, a few times per title. */
#define MARQ_WAIT_MS 1200
#define MARQ_PX_S 32
#define MARQ_GAP 36
#define MARQ_LOOPS 3
#define ANIM_FRAME_MS 33   /* redraw rate while something moves */
enum { MQ_ROW, MQ_NOW, MQ_HOME, MQ_MINI, MQ_N };
static struct { char key[LIB_PATH]; long since; } marq[MQ_N];
static int marq_moving;              /* a title moved in the last draw */
static long marq_wake;               /* a title starts moving then (0: none) */
static long drawn_at;                /* now_cache of the last draw */

/* Lists slide by one row when they scroll by one. */
#define SLIDE_MS 110
static int slide_from;               /* pixels the rows start off by */
static long slide_at;
static char toast[64];
static long toast_until;
static int skip_pending;            /* +1 / -1: a skip waiting to see if the key is held */
static long skip_at;
static long pos_save_at;

/* Settings, saved one per file in the settings folder. */
static int opt_shuffle, opt_repeat, opt_resume = 1, opt_timeout = 1, opt_bright = 3, opt_sleep;
static const int timeout_ms[] = {15000, SCREEN_TIMEOUT_MS, 60000, 120000, 300000, 0};
static const char *const timeout_names[] = {"15 s", "30 s", "1 min", "2 min", "5 min", "Never"};
#define N_TIMEOUT 6
static const int bright_values[] = {8, 18, 30, 45, 70, 101};
#define N_BRIGHT 6
static const int sleep_min[] = {0, 15, 30, 45, 60, 90};
#define N_SLEEP 6
static long sleep_until;            /* 0: no sleep timer */

/* Auto power off: after this long with nothing playing and no key, and only
 * on battery (never while charging, so a cable or ADB session keeps the V1
 * on). Off by default. The last 30 s show a warning; any key cancels. */
static int opt_autooff;
static int opt_rg = 1;      /* ReplayGain: 0 off, 1 track, 2 album */
static int opt_lock = 1;    /* with the screen off, only Power acts (wakes it) */
static const char *const rg_names[] = {"Off", "Track", "Album"};
static const int autooff_min[] = {0, 10, 20, 30, 60};
static const char *const autooff_names[] = {"Off", "10 min", "20 min", "30 min", "60 min"};
#define N_AUTOOFF 5
#define AUTOOFF_WARN_MS 30000
static long active_ms;              /* last time something played */
static int powering_off;

/* USB storage: the card goes to the computer over the cable (v1-usbdisk adds
 * a disk to the ADB gadget), and comes back when the computer ejects it. */
enum { USB_OFF, USB_STARTING, USB_ON, USB_ENDING };
static int usb_state;
static char usb_msg[64];
static long usb_force_until;        /* a second Back before then ends it anyway */
static long usb_poll_at;

static char resume_path[LIB_PATH];  /* the last track at start, and where it was */
/* Tracks deleted this run: dropped again from each newer index, which may
 * have been read before they went. */
#define DEL_MAX 64
static char deleted[DEL_MAX][LIB_PATH];
static int ndeleted;
static unsigned long long resume_ms;

void ui_set_repeat(int n)
{
    key_repeats = n;
}

void ui_set_lock(int on)
{
    opt_lock = on;
}

static void show_toast(const char *msg)
{
    snprintf(toast, sizeof toast, "%s", msg);
    toast_until = last_key_ms + TOAST_MS;
    dirty = 1;
}

/* Rows to move for one Next/Prev: 1, then faster while the key is held. */
static int scroll_step(void)
{
    if (key_repeats >= 40)
        return 25;
    if (key_repeats >= 20)
        return 8;
    if (key_repeats >= 8)
        return 3;
    return 1;
}

/* Lists show a mini Now Playing bar while a track is loaded. */
static char cur_path[LIB_PATH];      /* the track now loaded */

static int mini_on(void)
{
    return cur_path[0] && engine_state() != ENG_STOPPED;
}

static int rows(void)
{
    return (SCREEN_H - LIST_Y - (mini_on() ? MINI_H : 0)) / ROW_H;
}

static const char *base_name(const char *path)
{
    const char *s = strrchr(path, '/');
    return s ? s + 1 : path;
}

static void reload(const char *select_name)
{
    nents = lib_scan(dir, ents, LIB_MAX);
    if (nents < 0)
        nents = 0;
    cursor = 0;
    top = 0;
    if (select_name) {
        for (int i = 0; i < nents; i++) {
            if (strcmp(ents[i].name, select_name) == 0) {
                cursor = i;
                break;
            }
        }
        if (cursor >= rows())
            top = cursor - rows() + 1;
    }
    dirty = 1;
}

/* ---- favourites: one path a line in the settings folder ---- */

static void favs_load(void)
{
    char p[1024];
    settings_path(p, sizeof p, "favorites");
    nfav = 0;
    FILE *f = fopen(p, "r");
    if (!f)
        return;
    while (nfav < FAV_MAX && fgets(favs[nfav], LIB_PATH, f)) {
        favs[nfav][strcspn(favs[nfav], "\r\n")] = '\0';
        if (favs[nfav][0])
            nfav++;
    }
    fclose(f);
}

static void favs_save(void)
{
    static char text[FAV_MAX * (LIB_PATH + 1) + 1];
    size_t n = 0;
    text[0] = '\0';
    for (int i = 0; i < nfav; i++)
        n += (size_t)snprintf(text + n, sizeof text - n, "%s\n", favs[i]);
    settings_write("favorites", text);
}

static int fav_index(const char *path)
{
    for (int i = 0; i < nfav; i++)
        if (strcmp(favs[i], path) == 0)
            return i;
    return -1;
}

static void fav_toggle(const char *path)
{
    int i = fav_index(path);
    if (i >= 0) {
        memmove(favs[i], favs[i + 1], (size_t)(nfav - i - 1) * LIB_PATH);
        nfav--;
        if (fav_cursor >= nfav && fav_cursor > 0)
            fav_cursor = nfav - 1;
        show_toast("Removed from favourites");
    } else if (nfav < FAV_MAX) {
        snprintf(favs[nfav++], LIB_PATH, "%s", path);
        show_toast("Added to favourites");
    } else {
        show_toast("Favourites are full");
    }
    favs_save();
}

/* ---- history: recently played and play counts, in the settings folder ----
 * A track counts once it has played PLAY_COUNT_MS, or half of it if it is
 * shorter, so skipping through a list does not fill the history. */
#define RECENT_MAX 100
#define PLAYS_MAX 500
#define TOP_MAX 100
#define PLAY_COUNT_MS 30000

static char recent[RECENT_MAX][LIB_PATH];   /* newest first */
static int nrecent, rec_cursor, rec_top;
static struct {
    char path[LIB_PATH];
    int n;
} plays[PLAYS_MAX];
static int nplays;
static int top_ids[TOP_MAX], ntop, top_cursor, top_top;   /* plays[], most first */
static int counted;                  /* the loaded track has been counted */

static int under_root(const char *p)
{
    size_t rl = strlen(root);
    return strncmp(p, root, rl) == 0 && p[rl] == '/' && strlen(p) < LIB_PATH;
}

static void recent_load(void)
{
    char p[1024], line[LIB_PATH + 2];
    settings_path(p, sizeof p, "recent");
    nrecent = rec_cursor = rec_top = 0;
    FILE *f = fopen(p, "r");
    if (!f)
        return;
    while (nrecent < RECENT_MAX && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (under_root(line))   /* shorter than LIB_PATH */
            memcpy(recent[nrecent++], line, strlen(line) + 1);
    }
    fclose(f);
}

static void recent_save(void)
{
    static char text[RECENT_MAX * (LIB_PATH + 1) + 1];
    size_t n = 0;
    text[0] = '\0';
    for (int i = 0; i < nrecent; i++)
        n += (size_t)snprintf(text + n, sizeof text - n, "%s\n", recent[i]);
    settings_write("recent", text);
}

static int cmp_top(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;
    if (plays[x].n != plays[y].n)
        return plays[x].n > plays[y].n ? -1 : 1;
    return strcasecmp(base_name(plays[x].path), base_name(plays[y].path));
}

static void build_top(void)
{
    static int ids[PLAYS_MAX];
    for (int i = 0; i < nplays; i++)
        ids[i] = i;
    qsort(ids, (size_t)nplays, sizeof ids[0], cmp_top);
    ntop = nplays < TOP_MAX ? nplays : TOP_MAX;
    memcpy(top_ids, ids, (size_t)ntop * sizeof ids[0]);
    if (top_cursor >= ntop)
        top_cursor = ntop > 0 ? ntop - 1 : 0;
    if (top_top > top_cursor)
        top_top = top_cursor;
}

/* "plays": one "count<TAB>path" a line. */
static void plays_load(void)
{
    char p[1024], line[LIB_PATH + 16];
    settings_path(p, sizeof p, "plays");
    nplays = top_cursor = top_top = 0;
    FILE *f = fopen(p, "r");
    if (f) {
        while (nplays < PLAYS_MAX && fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = '\0';
            char *tab = strchr(line, '\t');
            int n = atoi(line);
            if (tab && n > 0 && under_root(tab + 1)) {
                memcpy(plays[nplays].path, tab + 1, strlen(tab + 1) + 1);
                plays[nplays++].n = n;
            }
        }
        fclose(f);
    }
    build_top();
}

static void plays_save(void)
{
    size_t cap = (size_t)nplays * (LIB_PATH + 16) + 1, n = 0;
    char *text = malloc(cap);
    if (!text)
        return;
    text[0] = '\0';
    for (int i = 0; i < nplays; i++)
        n += (size_t)snprintf(text + n, cap - n, "%d\t%s\n", plays[i].n, plays[i].path);
    settings_write("plays", text);
    free(text);
}

/* `path` was played: it goes to the top of Recent and its count goes up. */
static void hist_played(const char *path)
{
    int i = 0;
    while (i < nrecent && strcmp(recent[i], path) != 0)
        i++;
    if (i == nrecent)
        i = nrecent < RECENT_MAX ? nrecent++ : RECENT_MAX - 1;   /* the oldest drops */
    memmove(recent[1], recent[0], (size_t)i * LIB_PATH);
    snprintf(recent[0], LIB_PATH, "%s", path);
    recent_save();

    for (i = 0; i < nplays && strcmp(plays[i].path, path) != 0; i++)
        ;
    if (i == nplays) {
        if (nplays < PLAYS_MAX) {
            i = nplays++;
        } else {   /* full: the least played makes room */
            i = 0;
            for (int j = 1; j < nplays; j++)
                if (plays[j].n < plays[i].n)
                    i = j;
        }
        snprintf(plays[i].path, LIB_PATH, "%s", path);
        plays[i].n = 0;
    }
    plays[i].n++;
    plays_save();
    build_top();
    if (mode == MODE_RECENT || mode == MODE_TOP || mode == MODE_HOME || mode == MODE_GROUP)
        dirty = 1;
}

/* A deleted track leaves both lists. */
static void hist_forget(const char *path)
{
    for (int i = 0; i < nrecent; i++) {
        if (strcmp(recent[i], path) == 0) {
            memmove(recent[i], recent[i + 1], (size_t)(nrecent - i - 1) * LIB_PATH);
            nrecent--;
            if (rec_cursor >= nrecent && rec_cursor > 0)
                rec_cursor = nrecent - 1;
            if (rec_top > rec_cursor)
                rec_top = rec_cursor;
            recent_save();
            break;
        }
    }
    for (int i = 0; i < nplays; i++) {
        if (strcmp(plays[i].path, path) == 0) {
            memmove(&plays[i], &plays[i + 1], (size_t)(nplays - i - 1) * sizeof plays[0]);
            nplays--;
            plays_save();
            build_top();
            break;
        }
    }
}

static const char *top_path(int i)
{
    return plays[top_ids[i]].path;
}

/* ---- the play queue ---- */

static int pl_path(int pos, char *out, unsigned size)
{
    if (pos < 0 || pos >= nplist)
        return -1;
    int i = order[pos];
    if (psrc == SRC_PATHS) {
        snprintf(out, size, "%s", ppaths[i]);
        return 0;
    }
    return lib_join(out, size, pdir, plist[i].name);
}

/* Play order with track `first` (an index into the list) at position
 * `*pos_out`: in list order, or shuffled with `first` played first. */
static void build_order(int first, int *pos_out)
{
    for (int i = 0; i < nplist; i++)
        order[i] = i;
    *pos_out = first;
    if (!opt_shuffle || nplist < 2)
        return;
    for (int i = nplist - 1; i > 0; i--) {
        int j = rand() % (i + 1);
        int t = order[i];
        order[i] = order[j];
        order[j] = t;
    }
    for (int i = 0; i < nplist; i++) {
        if (order[i] == first) {
            order[i] = order[0];
            order[0] = first;
            break;
        }
    }
    *pos_out = 0;
}

/* The playlist is the files of the folder on screen; reuse that listing
 * instead of scanning the card again. */
static void load_folder_playlist(void)
{
    psrc = SRC_FOLDER;
    nplist = 0;
    for (int i = 0; i < nents; i++) {
        if (!ents[i].is_dir)
            plist[nplist++] = ents[i];
    }
    memcpy(pdir, dir, sizeof pdir);
}

static void load_fav_playlist(void)
{
    psrc = SRC_PATHS;
    nplist = nfav;
    memcpy(ppaths, favs, (size_t)nfav * LIB_PATH);
    pdir[0] = '\0';
}

static tags_t cur_tags;              /* of the track now selected */
static unsigned long long cur_size;  /* file size, for the bitrate */
static char cur_codec[8];            /* "FLAC" or "MP3" */

/* Reads what Now Playing shows about the file, and remembers it for the
 * next start. */
static void track_info(const char *path)
{
    snprintf(cur_path, sizeof cur_path, "%s", path);
    counted = 0;
    tags_read(path, &cur_tags);       /* empty strings if no tags */
    struct stat sb;
    cur_size = stat(path, &sb) == 0 ? (unsigned long long)sb.st_size : 0;
    const char *dot = strrchr(path, '.');
    snprintf(cur_codec, sizeof cur_codec, "%s", dot && strcasecmp(dot, ".mp3") == 0 ? "MP3" : "FLAC");
    settings_save_last(path);
    settings_save_int("lastpos", 0);
}

/* ---- the queue ---- */

static void q_insert(int at, const char *path)
{
    if (nq >= Q_MAX)
        return;
    memmove(uq[at + 1], uq[at], (size_t)(nq - at) * LIB_PATH);
    snprintf(uq[at], LIB_PATH, "%s", path);
    nq++;
    q_dirty = 1;
}

static void q_remove(int i)
{
    if (i < 0 || i >= nq)
        return;
    memmove(uq[i], uq[i + 1], (size_t)(nq - i - 1) * LIB_PATH);
    nq--;
    q_dirty = 1;
    if (q_cursor >= nq && q_cursor > 0)
        q_cursor = nq - 1;
}

/* The queue is kept in the settings folder (file "queue"), one path a
 * line, so a restart keeps it. */
static void q_save(void)
{
    size_t cap = (size_t)nq * (LIB_PATH + 1) + 1, n = 0;
    char *text = malloc(cap);
    if (!text)
        return;
    text[0] = '\0';
    for (int i = 0; i < nq; i++)
        n += (size_t)snprintf(text + n, cap - n, "%s\n", uq[i]);
    if (settings_write("queue", text) == 0)
        q_dirty = 0;
    free(text);
}

/* Reads it back; drops tracks that are gone or outside the card root. */
static void q_load(void)
{
    nq = q_cursor = q_top = 0;
    q_dirty = 0;
    char p[1024];
    settings_path(p, sizeof p, "queue");
    FILE *f = fopen(p, "r");
    if (!f)
        return;
    size_t rl = strlen(root);
    char line[LIB_PATH + 2];
    while (nq < Q_MAX && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        size_t ll = strlen(line);
        if (ll >= LIB_PATH || strncmp(line, root, rl) != 0 || line[rl] != '/' ||
            access(line, F_OK) != 0) {
            q_dirty = 1;
            continue;
        }
        memcpy(uq[nq++], line, ll + 1);
    }
    fclose(f);
}

/* What plays after the current track: on its own at the end (at_end) or
 * on Next. Repeat one only applies at the end; then the queue; then the
 * list, wrapping when repeat is on. */
static int decide_next(int at_end, char *path, unsigned size, int *pos)
{
    *pos = -1;
    if (at_end && opt_repeat == REP_ONE && cur_path[0]) {
        snprintf(path, size, "%s", cur_path);
        return NX_SAME;
    }
    if (nq > 0) {
        snprintf(path, size, "%s", uq[0]);
        return NX_QUEUE;
    }
    int p = pidx + 1 < nplist ? pidx + 1 : (opt_repeat != REP_OFF && nplist > 0 ? 0 : -1);
    if (p >= 0 && pl_path(p, path, size) == 0) {
        *pos = p;
        return NX_LIST;
    }
    return NX_NONE;
}

/* Tells the engine which track follows the current one, so it can open it
 * ahead of time and switch without a gap. */
static void queue_next(void)
{
    if (!cur_path[0]) {
        next_kind = NX_NONE;
        engine_set_next(NULL);
        return;
    }
    next_kind = decide_next(1, next_ui_path, sizeof next_ui_path, &queued);
    engine_set_next(next_kind != NX_NONE ? next_ui_path : NULL);
}

/* Loads and plays `path`; show: switch to Now Playing. */
static void start_track(const char *path, int show)
{
    char p[LIB_PATH];
    snprintf(p, sizeof p, "%s", path);   /* path may point into the queue */
    track_info(p);
    unsigned long long at = 0;
    if (resume_path[0] && strcmp(resume_path, p) == 0 && opt_resume)
        at = resume_ms;
    resume_path[0] = '\0';
    if (engine_play_at(p, at) == 0 && show) {
        if (mode != MODE_NOW)
            now_back = mode;
        mode = MODE_NOW;
    }
    queue_next();
    pos_save_at = now_cache + POS_SAVE_MS;
    dirty = 1;
}

static void play_pos(int pos)
{
    char path[LIB_PATH];
    if (pl_path(pos, path, sizeof path) != 0)
        return;
    pidx = pos;
    from_queue = 0;
    start_track(path, 1);
}

/* Plays queue entry i now (it leaves the queue). */
static void play_queued(int i, int show)
{
    if (i < 0 || i >= nq)
        return;
    char path[LIB_PATH];
    snprintf(path, sizeof path, "%s", uq[i]);
    q_remove(i);
    from_queue = 1;
    start_track(path, show);
}

/* Starts what decide_next() chose. Returns 0 when there is nothing. */
static int play_next_of(int kind, const char *path, int pos)
{
    switch (kind) {
    case NX_SAME:
        start_track(path, 0);
        return 1;
    case NX_QUEUE:
        play_queued(0, 0);
        return 1;
    case NX_LIST:
        pidx = pos;
        from_queue = 0;
        start_track(path, 0);
        return 1;
    default:
        return 0;
    }
}

/* After the queue changed: start it if nothing plays, else re-plan the
 * gapless switch. */
static void queue_changed(void)
{
    if (nq > 0 && (!cur_path[0] || engine_state() == ENG_STOPPED))
        play_queued(0, 0);
    else
        queue_next();
    dirty = 1;
}

static void save_position(void)
{
    if (cur_path[0] && engine_state() != ENG_STOPPED)
        settings_save_int("lastpos", (int)(engine_elapsed_ms() / 1000));
}

static void set_volume(int delta)
{
    int v = engine_volume() + delta;
    if (v < 0)
        v = 0;
    if (v > VOL_MAX)
        v = VOL_MAX;
    engine_set_volume(v);
    settings_save_volume(v);
    vol_until_ms = last_key_ms + VOL_SHOW_MS;   /* ui_mark ran just before */
    vol_shown = 1;
    dirty = 1;
}

static const char *key_at(int i);
static int letter_jump(int cur, int n, int fwd);

/* Moves a list cursor like the library does: wrap on a press at either
 * end, speed up while held. In a list sorted by name, a long hold jumps a
 * letter at a time instead (every third repeat, so the letters can be read). */
static void list_move(int *cur, int *tp, int n, int nrows, action_t a)
{
    if (n == 0)
        return;
    int step = scroll_step(), d = a == ACT_NEXT ? step : -step;
    if (key_repeats >= LETTER_REPEATS && key_at(0)) {
        jump_until_ms = last_key_ms + JUMP_SHOW_MS;
        if (key_repeats % 3)
            return;
        *cur = letter_jump(*cur, n, a == ACT_NEXT);
        step = 2;   /* no slide; the letter shows */
    } else if (key_repeats == 0 && a == ACT_NEXT && *cur == n - 1)
        *cur = 0;
    else if (key_repeats == 0 && a == ACT_PREV && *cur == 0)
        *cur = n - 1;
    else
        *cur += d;
    if (*cur < 0)
        *cur = 0;
    if (*cur >= n)
        *cur = n - 1;
    int old_tp = *tp;
    /* Keep a row of what comes next in view, except at the ends. */
    int margin = nrows >= 3 ? 1 : 0;
    if (*cur >= *tp + nrows - margin)
        *tp = *cur - nrows + 1 + margin;
    if (*cur < *tp + margin)
        *tp = *cur - margin;
    if (*tp > n - nrows)
        *tp = n - nrows;
    if (*tp < 0)
        *tp = 0;
    if (*cur < *tp)
        *tp = *cur;
    if (*cur >= *tp + nrows)
        *tp = *cur - nrows + 1;
    /* A one-row scroll from a single press slides; jumps and held keys do not. */
    if (key_repeats == 0 && (*tp - old_tp == 1 || *tp - old_tp == -1)) {
        slide_from = (*tp - old_tp) * ROW_H;
        slide_at = last_key_ms;
    } else {
        slide_from = 0;
    }
    if (step > 1)
        jump_until_ms = last_key_ms + JUMP_SHOW_MS;
    dirty = 1;
}

/* Plays the track the last run stopped on, from where it was. */
static int resume_last(void)
{
    if (!resume_path[0])
        return 0;
    char folder[LIB_PATH];
    snprintf(folder, sizeof folder, "%s", resume_path);
    char *slash = strrchr(folder, '/');
    if (!slash)
        return 0;
    *slash = '\0';
    if (strcmp(dir, folder) != 0) {
        snprintf(dir, sizeof dir, "%s", folder);
        reload(slash + 1);
    }
    load_folder_playlist();
    for (int i = 0; i < nplist; i++) {
        if (strcmp(plist[i].name, slash + 1) == 0) {
            int pos;
            build_order(i, &pos);
            play_pos(pos);
            return 1;
        }
    }
    resume_path[0] = '\0';
    return 0;
}

static void open_now(void)
{
    if (!cur_path[0]) {
        if (!resume_last())
            show_toast("Nothing is playing");
        return;
    }
    if (mode != MODE_NOW)
        now_back = mode;
    mode = MODE_NOW;
    dirty = 1;
}

/* ---- Artists and Albums, from the card index ----
 * Lists hold indexes into index_get(); they are rebuilt whenever a newer
 * index arrives. Filters are copies of names, so they survive that. */

typedef struct {
    int rep;      /* artists: a credit; albums: a track, -1 for "All tracks" */
    int count;    /* tracks */
    int sub;      /* artists: albums; albums: 1 if several artists */
} grp_t;

static int v_ids[IDX_MAX];
static grp_t art[IDX_MAX], alb[IDX_MAX + 1];
static int nart, nalb, n_albums_all;
static int trk[IDX_MAX], ntrk;
static char f_artist[TAG_MAX], f_album[TAG_MAX];   /* "" = all */
static int art_cursor, art_top, alb_cursor, alb_top, trk_cursor, trk_top;
static mode_t_ alb_back = MODE_HOME;
static char menu_artist[TAG_MAX], menu_album[TAG_MAX];
static int menu_group;               /* the menu is for a whole artist or album */
static long idx_drawn_at;

static const idx_track_t *ix(int i)
{
    return &index_get()->t[i];
}

/* Credits: one (artist name, track) pair for each artist a track names,
 * so "A & B" lists the track under A and under B. Names are offsets into
 * one buffer, which grows. */
typedef struct {
    int name;
    int id;
} credit_t;
static credit_t *cred;
static int ncred, cred_cap;
static char *cnames;
static size_t cn_len, cn_cap;

static const char *cname(int c)
{
    return cnames + cred[c].name;
}

static int add_credit(const char *name, int id)
{
    size_t l = strlen(name) + 1;
    if (cn_len + l > cn_cap) {
        size_t nc = cn_cap ? cn_cap * 2 : 65536;
        while (nc < cn_len + l)
            nc *= 2;
        char *p = realloc(cnames, nc);
        if (!p)
            return -1;
        cnames = p;
        cn_cap = nc;
    }
    if (ncred == cred_cap) {
        int nc = cred_cap ? cred_cap * 2 : 4096;
        credit_t *p = realloc(cred, (size_t)nc * sizeof *p);
        if (!p)
            return -1;
        cred = p;
        cred_cap = nc;
    }
    memcpy(cnames + cn_len, name, l);
    cred[ncred++] = (credit_t){(int)cn_len, id};
    cn_len += l;
    return 0;
}

/* Within an album: disc, then track number (untagged tracks last), then
 * file name. */
static int cmp_in_album(const idx_track_t *x, const idx_track_t *y)
{
    if (x->disc != y->disc)
        return x->disc < y->disc ? -1 : 1;
    unsigned tx = x->track ? (unsigned)x->track : ~0u, ty = y->track ? (unsigned)y->track : ~0u;
    if (tx != ty)
        return tx < ty ? -1 : 1;
    return strcmp(x->path, y->path);
}

static int cmp_credit(const void *a, const void *b)
{
    const credit_t *p = a, *q = b;
    int c = strcasecmp(cnames + p->name, cnames + q->name);
    if (!c)
        c = strcasecmp(ix(p->id)->album, ix(q->id)->album);
    return c ? c : cmp_in_album(ix(p->id), ix(q->id));
}

static void build_credits(void)
{
    const idx_t *x = index_get();
    static char names[ARTIST_SPLIT_MAX][ARTIST_NAME];
    ncred = 0;
    cn_len = 0;
    for (int i = 0; i < x->n; i++) {
        int k = artist_split(x->t[i].artist, names, ARTIST_SPLIT_MAX);
        for (int j = 0; j < k; j++)
            add_credit(names[j], i);
    }
    qsort(cred, (size_t)ncred, sizeof cred[0], cmp_credit);
}

static int cmp_album(const void *a, const void *b)
{
    const idx_track_t *x = ix(*(const int *)a), *y = ix(*(const int *)b);
    int c = strcasecmp(x->album, y->album);
    return c ? c : cmp_in_album(x, y);
}

/* Tracks of `artist` ("" = any) and `album` ("" = any), by album, then
 * disc and track number, then file name. */
static int select_ids(const char *artist, const char *album, int *out)
{
    const idx_t *x = index_get();
    int n = 0;
    if (artist[0]) {
        /* Credits are sorted by name, and a track names an artist once. */
        for (int c = 0; c < ncred; c++) {
            if (strcasecmp(cname(c), artist) != 0)
                continue;
            if (album[0] && strcasecmp(ix(cred[c].id)->album, album) != 0)
                continue;
            out[n++] = cred[c].id;
        }
    } else {
        for (int i = 0; i < x->n; i++) {
            if (album[0] && strcasecmp(x->t[i].album, album) != 0)
                continue;
            out[n++] = i;
        }
    }
    qsort(out, (size_t)n, sizeof out[0], cmp_album);
    return n;
}

static void build_artists(void)
{
    build_credits();
    nart = 0;
    for (int c = 0; c < ncred; c++) {
        if (nart && strcasecmp(cname(art[nart - 1].rep), cname(c)) == 0) {
            art[nart - 1].count++;
            if (strcasecmp(ix(cred[c - 1].id)->album, ix(cred[c].id)->album) != 0)
                art[nart - 1].sub++;
        } else if (nart < IDX_MAX) {
            art[nart++] = (grp_t){c, 1, 1};
        }
    }
}

static int group_albums(int n)
{
    int na = 0;
    for (int k = 0; k < n; k++) {
        const idx_track_t *t = ix(v_ids[k]);
        if (na && alb[na - 1].rep >= 0 && strcasecmp(ix(alb[na - 1].rep)->album, t->album) == 0) {
            alb[na - 1].count++;
            if (strcasecmp(ix(alb[na - 1].rep)->artist, t->artist) != 0)
                alb[na - 1].sub = 1;
        } else {
            alb[na++] = (grp_t){v_ids[k], 1, 0};
        }
    }
    return na;
}

static void build_albums(void)
{
    int n = select_ids(f_artist, "", v_ids);
    nalb = group_albums(n);
    if (f_artist[0] && n) {
        /* An artist's albums start with "All tracks". */
        memmove(alb + 1, alb, (size_t)nalb * sizeof alb[0]);
        alb[0] = (grp_t){-1, n, 0};
        nalb++;
    }
}

static void build_tracks(void)
{
    ntrk = select_ids(f_artist, f_album, trk);
}

static void clamp_cursor(int *cur, int *tp, int n)
{
    if (*cur >= n)
        *cur = n > 0 ? n - 1 : 0;
    if (*tp > *cur)
        *tp = *cur;
}

static void search_run(int keep_cursor);

/* A newer index: rebuild every list, keep the cursors where they can be. */
static void index_refresh(void)
{
    search_run(1);
    build_artists();
    int n = select_ids("", "", v_ids);
    n_albums_all = group_albums(n);
    build_albums();
    build_tracks();
    clamp_cursor(&art_cursor, &art_top, nart);
    clamp_cursor(&alb_cursor, &alb_top, nalb);
    clamp_cursor(&trk_cursor, &trk_top, ntrk);
    dirty = 1;
}

static void open_albums(const char *artist, mode_t_ back)
{
    snprintf(f_artist, sizeof f_artist, "%s", artist);
    f_album[0] = '\0';
    build_albums();
    alb_cursor = alb_top = 0;
    alb_back = back;
    mode = MODE_ALBUMS;
    dirty = 1;
}

/* ---- jump by letter: lists sorted by name ---- */

/* The name a list is sorted by, or NULL for lists in another order. */
static const char *key_at(int i)
{
    switch (mode) {
    case MODE_BROWSE:
        return nents ? ents[i].name : NULL;
    case MODE_ARTISTS:
        return nart ? cname(art[i].rep) : NULL;
    case MODE_ALBUMS:   /* all albums by name; an artist's start with "All tracks" */
        return !f_artist[0] && nalb ? ix(alb[i].rep)->album : NULL;
    default:
        return NULL;
    }
}

/* 'A'-'Z' for a letter, '#' for digits and signs, 1 for other scripts. */
static int letter_of(const char *s)
{
    unsigned char c = s ? (unsigned char)s[0] : 0;
    if (c >= 'a' && c <= 'z')
        c = (unsigned char)(c - 32);
    if (c >= 'A' && c <= 'Z')
        return c;
    return c >= 0x80 ? 1 : '#';
}

/* Forward: the first entry of the next letter. Back: the start of this
 * letter, or of the one before when already there. */
static int letter_jump(int cur, int n, int fwd)
{
    int g = letter_of(key_at(cur));
    if (fwd) {
        int i = cur + 1;
        while (i < n && letter_of(key_at(i)) == g)
            i++;
        return i < n ? i : n - 1;
    }
    int i = cur;
    while (i > 0 && letter_of(key_at(i - 1)) == g)
        i--;
    if (i < cur || i == 0)
        return i;
    g = letter_of(key_at(--i));
    while (i > 0 && letter_of(key_at(i - 1)) == g)
        i--;
    return i;
}

/* The cursor's letter while a held key scrolls a sorted list, else 0. */
static int jump_letter(void)
{
    int c = mode == MODE_BROWSE ? cursor : mode == MODE_ARTISTS ? art_cursor
          : mode == MODE_ALBUMS ? alb_cursor : -1;
    const char *k = c >= 0 ? key_at(c) : NULL;
    return k ? letter_of(k) : 0;
}

/* ---- search: letters picked with the keys, results as you type ----
 * Every word typed must be in the title, artist, album or file name. */
#define SEARCH_MAX 500
#define SQ_MAX 40
static const char pick_chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ";
#define N_CHARS ((int)sizeof pick_chars - 1)
#define PICK_DEL N_CHARS        /* the two keys after the space, left of A */
#define PICK_OK (N_CHARS + 1)
#define N_PICK (N_CHARS + 2)
static char sq[SQ_MAX + 1];
static int sq_len, s_pick, s_focus;  /* s_focus: 0 the letters, 1 the results */
static int sres[SEARCH_MAX], nsres, s_total, s_cursor, s_top;

static int has_word(const char *hay, const char *w, int wl)
{
    for (; *hay; hay++) {
        int k = 0;
        while (k < wl && hay[k] && (hay[k] | 32) == (w[k] | 32) &&
               ((w[k] >= 'A' && w[k] <= 'Z') || (w[k] >= 'a' && w[k] <= 'z') || hay[k] == w[k]))
            k++;
        if (k == wl)
            return 1;
    }
    return 0;
}

static int cmp_result(const void *a, const void *b)
{
    const idx_track_t *x = ix(*(const int *)a), *y = ix(*(const int *)b);
    int c = strcasecmp(x->title, y->title);
    return c ? c : strcasecmp(x->artist, y->artist);
}

static void search_run(int keep_cursor)
{
    nsres = s_total = 0;
    if (!keep_cursor)
        s_cursor = s_top = 0;
    const idx_t *x = index_get();
    const char *w[SQ_MAX];
    int wl[SQ_MAX], nw = 0;
    for (int i = 0; i < sq_len;) {
        while (i < sq_len && sq[i] == ' ')
            i++;
        int st = i;
        while (i < sq_len && sq[i] != ' ')
            i++;
        if (i > st) {
            w[nw] = sq + st;
            wl[nw++] = i - st;
        }
    }
    for (int i = 0; nw && i < x->n; i++) {
        const idx_track_t *t = &x->t[i];
        int ok = 1;
        for (int k = 0; ok && k < nw; k++)
            ok = has_word(t->title, w[k], wl[k]) || has_word(t->artist, w[k], wl[k]) ||
                 has_word(t->album, w[k], wl[k]) || has_word(base_name(t->path), w[k], wl[k]);
        if (ok && nsres < SEARCH_MAX)
            sres[nsres++] = i;
        s_total += ok;
    }
    qsort(sres, (size_t)nsres, sizeof sres[0], cmp_result);
    if (s_cursor >= nsres)
        s_cursor = nsres > 0 ? nsres - 1 : 0;
    if (s_top > s_cursor)
        s_top = s_cursor;
    if (!nsres)
        s_focus = 0;
    dirty = 1;
}

static void search_results(void)
{
    if (nsres) {
        s_focus = 1;
        s_cursor = s_top = 0;
    } else {
        show_toast(!sq_len ? "Type a few letters" : index_busy() ? "Still reading the card"
                                                                  : "No matches");
    }
}

/* Plays a list of paths from position `at`; it becomes the play list. */
static void play_paths(const char *(*get)(int), int n, int at)
{
    psrc = SRC_PATHS;
    nplist = 0;
    for (int i = 0; i < n && nplist < LIB_MAX; i++)
        snprintf(ppaths[nplist++], LIB_PATH, "%s", get(i));
    pdir[0] = '\0';
    int pos;
    build_order(at < nplist ? at : 0, &pos);
    play_pos(pos);
}

static const char *sres_path(int i)
{
    return ix(sres[i])->path;
}

static const char *recent_path(int i)
{
    return recent[i];
}

static void search_action(action_t a)
{
    if (s_focus) {
        switch (a) {
        case ACT_NEXT:
        case ACT_PREV:
            list_move(&s_cursor, &s_top, nsres, rows(), a);
            break;
        case ACT_PLAYPAUSE:
            if (!nsres)
                break;
            if (strcmp(cur_path, sres_path(s_cursor)) == 0 && engine_state() != ENG_STOPPED)
                open_now();
            else
                play_paths(sres_path, nsres, s_cursor);
            break;
        case ACT_BACK:
            s_focus = 0;
            break;
        default:
            break;
        }
        dirty = 1;
        return;
    }
    switch (a) {
    case ACT_NEXT:
        s_pick = (s_pick + 1) % N_PICK;
        break;
    case ACT_PREV:
        s_pick = (s_pick + N_PICK - 1) % N_PICK;
        break;
    case ACT_PLAYPAUSE:
        if (s_pick == PICK_OK) {
            search_results();
        } else if (s_pick == PICK_DEL) {
            if (sq_len)
                sq[--sq_len] = '\0';
            search_run(0);
        } else if (sq_len < SQ_MAX) {
            char c = pick_chars[s_pick];
            if (c == ' ' && (!sq_len || sq[sq_len - 1] == ' '))
                break;   /* no leading or double spaces */
            sq[sq_len++] = c;
            sq[sq_len] = '\0';
            search_run(0);
        }
        break;
    case ACT_PLAY_HOLD:
        search_results();
        break;
    case ACT_BACK:   /* the text stays for next time */
        mode = MODE_HOME;
        break;
    default:
        break;
    }
    dirty = 1;
}

/* Recent and Most played share one handler. */
static void hist_action(action_t a)
{
    int is_top = mode == MODE_TOP;
    int *cur = is_top ? &top_cursor : &rec_cursor, *tp = is_top ? &top_top : &rec_top;
    int n = is_top ? ntop : nrecent;
    const char *(*get)(int) = is_top ? top_path : recent_path;
    switch (a) {
    case ACT_NEXT:
    case ACT_PREV:
        list_move(cur, tp, n, rows(), a);
        break;
    case ACT_PLAYPAUSE:
        if (!n)
            break;
        if (strcmp(cur_path, get(*cur)) == 0 && engine_state() != ENG_STOPPED)
            open_now();
        else
            play_paths(get, n, *cur);
        break;
    case ACT_BACK:
        mode = MODE_HOME;
        dirty = 1;
        break;
    default:
        break;
    }
}

static void artists_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
    case ACT_PREV:
        list_move(&art_cursor, &art_top, nart, rows(), a);
        break;
    case ACT_PLAYPAUSE:
        if (nart)
            open_albums(cname(art[art_cursor].rep), MODE_ARTISTS);
        break;
    case ACT_BACK:
        mode = MODE_HOME;
        dirty = 1;
        break;
    default:
        break;
    }
}

static void albums_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
    case ACT_PREV:
        list_move(&alb_cursor, &alb_top, nalb, rows(), a);
        break;
    case ACT_PLAYPAUSE:
        if (!nalb)
            break;
        if (alb[alb_cursor].rep < 0)
            f_album[0] = '\0';
        else
            snprintf(f_album, sizeof f_album, "%s", ix(alb[alb_cursor].rep)->album);
        build_tracks();
        trk_cursor = trk_top = 0;
        mode = MODE_TRACKS;
        dirty = 1;
        break;
    case ACT_BACK:
        mode = alb_back;
        dirty = 1;
        break;
    default:
        break;
    }
}

static void tracks_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
    case ACT_PREV:
        list_move(&trk_cursor, &trk_top, ntrk, rows(), a);
        break;
    case ACT_PLAYPAUSE: {
        if (!ntrk)
            break;
        const char *path = ix(trk[trk_cursor])->path;
        if (strcmp(cur_path, path) == 0 && engine_state() != ENG_STOPPED) {
            open_now();
            break;
        }
        /* The list on screen becomes the playlist. */
        psrc = SRC_PATHS;
        nplist = 0;
        for (int i = 0; i < ntrk && nplist < LIB_MAX; i++)
            snprintf(ppaths[nplist++], LIB_PATH, "%s", ix(trk[i])->path);
        pdir[0] = '\0';
        int pos;
        build_order(trk_cursor < nplist ? trk_cursor : 0, &pos);
        play_pos(pos);
        break;
    }
    case ACT_BACK:
        mode = MODE_ALBUMS;
        dirty = 1;
        break;
    default:
        break;
    }
}

static void browse_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
    case ACT_PREV:
        list_move(&cursor, &top, nents, rows(), a);
        break;
    case ACT_PLAYPAUSE: {
        if (nents == 0)
            break;
        lib_entry_t e = ents[cursor];
        char path[LIB_PATH];
        if (lib_join(path, sizeof path, dir, e.name) != 0)
            break;
        if (e.is_dir) {
            memcpy(dir, path, sizeof dir);
            reload(NULL);
        } else if (strcmp(cur_path, path) == 0 && engine_state() != ENG_STOPPED) {
            open_now();                       /* the track playing: just show it */
        } else {
            load_folder_playlist();
            for (int i = 0; i < nplist; i++) {
                if (strcmp(plist[i].name, e.name) == 0) {
                    int pos;
                    build_order(i, &pos);
                    play_pos(pos);
                    break;
                }
            }
        }
        break;
    }
    case ACT_BACK: {
        if (strcmp(dir, root) == 0) {
            mode = MODE_HOME;
            home_cursor = 1;   /* the Library tile */
            dirty = 1;
            break;
        }
        char child[LIB_PATH];
        snprintf(child, sizeof child, "%s", base_name(dir));
        char *slash = strrchr(dir, '/');
        if (slash && slash != dir)
            *slash = '\0';
        else
            strcpy(dir, root);
        reload(child);
        break;
    }
    default:
        break;
    }
}

static void favs_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
    case ACT_PREV:
        list_move(&fav_cursor, &fav_top, nfav, rows(), a);
        break;
    case ACT_PLAYPAUSE:
        if (nfav == 0)
            break;
        if (psrc == SRC_PATHS && strcmp(cur_path, favs[fav_cursor]) == 0 &&
            engine_state() != ENG_STOPPED) {
            open_now();
        } else {
            load_fav_playlist();
            int pos;
            build_order(fav_cursor, &pos);
            play_pos(pos);
        }
        break;
    case ACT_BACK:
        mode = MODE_HOME;
        dirty = 1;
        break;
    default:
        break;
    }
}

static void seek_by(int dir_sign)
{
    unsigned long long el = engine_elapsed_ms(), len = engine_length_ms();
    long long step = key_repeats < 15 ? 3000 : key_repeats < 40 ? 8000 : 20000;
    long long to = (long long)el + dir_sign * step;
    if (to < 0)
        to = 0;
    if (len && (unsigned long long)to >= len)
        to = (long long)len - 1000;
    engine_seek((unsigned long long)to);
    dirty = 1;
}

static void do_skip(int d)
{
    if (d > 0) {
        char path[LIB_PATH];
        int pos, kind = decide_next(0, path, sizeof path, &pos);
        if (!play_next_of(kind, path, pos))
            show_toast("End of the list");
    } else {
        if (pidx < 0) {
            play_pos(0);   /* only queued tracks played so far */
            return;
        }
        /* Within the first 3 s, go to the previous track; after, restart this one. */
        if (engine_elapsed_ms() > 3000)
            play_pos(pidx);
        else if (pidx > 0)
            play_pos(pidx - 1);
        else if (opt_repeat != REP_OFF && nplist > 0)
            play_pos(nplist - 1);
        else
            play_pos(0);
    }
}

static void now_action(action_t a)
{
    eng_state_t s = engine_state();
    switch (a) {
    case ACT_PLAYPAUSE:
        if (s == ENG_STOPPED) {
            if (from_queue || pidx < 0)
                start_track(cur_path, 0);
            else
                play_pos(pidx);
        } else
            engine_toggle_pause();
        if (engine_state() == ENG_PAUSED)
            save_position();
        dirty = 1;
        break;
    case ACT_NEXT:
    case ACT_PREV:
        /* A press skips once the key is let go (or after SKIP_WAIT_MS); a
         * hold seeks within the track instead. */
        if (key_repeats == 0) {
            skip_pending = a == ACT_NEXT ? 1 : -1;
            skip_at = last_key_ms + SKIP_WAIT_MS;
        } else {
            skip_pending = 0;
            if (s != ENG_STOPPED)
                seek_by(a == ACT_NEXT ? 1 : -1);
        }
        break;
    case ACT_BACK:
        mode = now_back == MODE_NOW ? MODE_BROWSE : now_back;
        dirty = 1;
        break;
    default:
        break;
    }
}

/* Open one of the screens 1-10 (the old Home tiles). */
static void open_tile(int t)
{
    switch (t) {
    case 1: mode = MODE_BROWSE; break;
    case 2: mode = MODE_ARTISTS; break;
    case 3: open_albums("", MODE_HOME); break;
    case 4: mode = MODE_SEARCH; s_focus = 0; break;
    case 5: mode = MODE_RECENT; rec_cursor = rec_top = 0; break;
    case 6: mode = MODE_TOP; top_cursor = top_top = 0; break;
    case 7: mode = MODE_QUEUE; q_back = MODE_HOME; break;
    case 8: mode = MODE_FAVS; break;
    case 9: mode = MODE_SETTINGS; page = PAGE_PLAYBACK; set_cursor = 0; break;
    default: mode = MODE_SETTINGS; page = PAGE_SETTINGS; set_cursor = 0; break;
    }
    dirty = 1;
}

static void shuffle_play(void);

/* Home card c (1-4) to its group, -1 for Shuffle all. */
static int card_group(int c)
{
    return c == 1 ? 0 : c == 2 ? 1 : c == 4 ? 2 : -1;
}

static void home_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
        home_cursor = (home_cursor + 1) % (N_HOME + 1);
        dirty = 1;
        break;
    case ACT_PREV:
        home_cursor = (home_cursor + N_HOME) % (N_HOME + 1);
        dirty = 1;
        break;
    case ACT_PLAYPAUSE:
        home_group = -1;
        if (home_cursor == 0) {   /* the Now Playing card */
            if (cur_path[0] || resume_path[0])
                open_now();
            else
                mode = MODE_BROWSE;
        } else if (home_cursor == HOME_SHUFFLE) {
            menu_mode = MODE_HOME;
            shuffle_play();
        } else if (home_cursor == HOME_TOOLS) {
            tools_open();
            mode = MODE_TOOLS;
        } else {
            home_group = card_group(home_cursor);
            grp_cursor = 0;
            mode = MODE_GROUP;
        }
        dirty = 1;
        break;
    case ACT_BACK:
        if (cur_path[0])
            open_now();
        break;
    default:
        break;
    }
}

static void group_action(action_t a)
{
    const hgroup_t *g = &hgroups[home_group];
    switch (a) {
    case ACT_NEXT:
        grp_cursor = (grp_cursor + 1) % g->n;
        dirty = 1;
        break;
    case ACT_PREV:
        grp_cursor = (grp_cursor + g->n - 1) % g->n;
        dirty = 1;
        break;
    case ACT_PLAYPAUSE:
        open_tile(g->tiles[grp_cursor]);
        break;
    case ACT_BACK:
        home_group = -1;
        mode = MODE_HOME;
        dirty = 1;
        break;
    default:
        break;
    }
}

static void queue_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
    case ACT_PREV:
        list_move(&q_cursor, &q_top, nq, rows(), a);
        break;
    case ACT_PLAYPAUSE:
        if (nq > 0)
            play_queued(q_cursor, 1);
        break;
    case ACT_BACK:
        mode = q_back == MODE_QUEUE ? MODE_HOME : q_back;
        dirty = 1;
        break;
    default:
        break;
    }
}

static void menu_add(mitem_t m)
{
    if (menu_n < (int)(sizeof menu_items / sizeof menu_items[0]))
        menu_items[menu_n++] = m;
}

/* Fills the menu for the entry under the cursor. Returns 0 if none. */
static int menu_open(void)
{
    menu_n = 0;
    menu_cursor = 0;
    menu_path[0] = '\0';
    menu_index = -1;
    menu_group = 0;
    menu_confirm = 0;
    menu_mode = mode;
    switch (mode) {
    case MODE_HOME:
        menu_artist[0] = menu_album[0] = '\0';
        snprintf(menu_path, sizeof menu_path, "All songs");
        menu_group = 1;
        menu_add(M_SHUFFLE);
        menu_add(M_SHOW_QUEUE);
        break;
    case MODE_ARTISTS:
        if (!nart)
            return 0;
        snprintf(menu_artist, sizeof menu_artist, "%s", cname(art[art_cursor].rep));
        menu_album[0] = '\0';
        snprintf(menu_path, sizeof menu_path, "%s", menu_artist);
        menu_group = 1;
        menu_add(M_SHUFFLE);
        menu_add(M_ADD_ALL);
        menu_add(M_SHOW_QUEUE);
        break;
    case MODE_ALBUMS:
        if (!nalb)
            return 0;
        snprintf(menu_artist, sizeof menu_artist, "%s", f_artist);
        if (alb[alb_cursor].rep < 0) {
            menu_album[0] = '\0';
            snprintf(menu_path, sizeof menu_path, "%s", f_artist);
        } else {
            snprintf(menu_album, sizeof menu_album, "%s", ix(alb[alb_cursor].rep)->album);
            snprintf(menu_path, sizeof menu_path, "%s", menu_album);
        }
        menu_group = 1;
        menu_add(M_SHUFFLE);
        menu_add(M_ADD_ALL);
        menu_add(M_SHOW_QUEUE);
        break;
    case MODE_TRACKS:
        if (!ntrk)
            return 0;
        snprintf(menu_path, sizeof menu_path, "%s", ix(trk[trk_cursor])->path);
        menu_add(M_PLAY_NEXT);
        menu_add(M_ADD_QUEUE);
        menu_add(M_FAV);
        menu_add(M_SHUFFLE);
        menu_add(M_SHOW_QUEUE);
        menu_add(M_DELETE);
        break;
    case MODE_BROWSE:
        if (nents == 0 || lib_join(menu_path, sizeof menu_path, dir, ents[cursor].name) != 0)
            return 0;
        if (ents[cursor].is_dir) {
            menu_add(M_SHUFFLE);
            menu_add(M_ADD_FOLDER);
            menu_add(M_SHOW_QUEUE);
        } else {
            menu_add(M_PLAY_NEXT);
            menu_add(M_ADD_QUEUE);
            menu_add(M_FAV);
            menu_add(M_SHUFFLE);
            menu_add(M_SHOW_QUEUE);
            menu_add(M_DELETE);
        }
        break;
    case MODE_SEARCH:
    case MODE_RECENT:
    case MODE_TOP:
        if (mode == MODE_SEARCH && (!s_focus || !nsres))
            return 0;
        if ((mode == MODE_RECENT && !nrecent) || (mode == MODE_TOP && !ntop))
            return 0;
        snprintf(menu_path, sizeof menu_path, "%s",
                 mode == MODE_SEARCH ? sres_path(s_cursor)
                 : mode == MODE_RECENT ? recent[rec_cursor] : top_path(top_cursor));
        menu_add(M_PLAY_NEXT);
        menu_add(M_ADD_QUEUE);
        menu_add(M_FAV);
        menu_add(M_SHUFFLE);
        menu_add(M_SHOW_QUEUE);
        menu_add(M_DELETE);
        break;
    case MODE_FAVS:
        if (nfav == 0)
            return 0;
        snprintf(menu_path, sizeof menu_path, "%s", favs[fav_cursor]);
        menu_add(M_PLAY_NEXT);
        menu_add(M_ADD_QUEUE);
        menu_add(M_FAV);
        menu_add(M_SHUFFLE);
        menu_add(M_SHOW_QUEUE);
        menu_add(M_DELETE);
        break;
    case MODE_NOW:
        if (!cur_path[0])
            return 0;
        snprintf(menu_path, sizeof menu_path, "%s", cur_path);
        menu_add(M_FAV);
        menu_add(M_SHOW_QUEUE);
        if (nq)
            menu_add(M_CLEAR);
        menu_add(M_DELETE);
        break;
    case MODE_QUEUE:
        if (nq == 0)
            return 0;
        menu_index = q_cursor;
        snprintf(menu_path, sizeof menu_path, "%s", uq[q_cursor]);
        menu_add(M_PLAY_NOW);
        menu_add(M_MOVE_TOP);
        menu_add(M_REMOVE);
        menu_add(M_CLEAR);
        break;
    default:
        return 0;
    }
    menu_on = 1;
    dirty = 1;
    return 1;
}

static const char *menu_label(mitem_t m)
{
    switch (m) {
    case M_PLAY_NEXT: return "Play next";
    case M_ADD_QUEUE: return "Add to queue";
    case M_FAV: return fav_index(menu_path) >= 0 ? "Remove from favourites" : "Add to favourites";
    case M_ADD_FOLDER: return "Add folder to queue";
    case M_SHOW_QUEUE: return "Show queue";
    case M_ADD_ALL: return "Add all to queue";
    case M_PLAY_NOW: return "Play now";
    case M_MOVE_TOP: return "Play next (move to top)";
    case M_REMOVE: return "Remove from queue";
    case M_SHUFFLE:
        if (menu_mode == MODE_HOME)
            return "Shuffle all songs";
        if (menu_mode == MODE_BROWSE && menu_group == 0 && nents && ents[cursor].is_dir)
            return "Shuffle folder";
        if (menu_mode == MODE_ARTISTS)
            return "Shuffle artist";
        if (menu_mode == MODE_ALBUMS)
            return menu_album[0] ? "Shuffle album" : "Shuffle all tracks";
        if (menu_mode == MODE_FAVS)
            return "Shuffle favourites";
        if (menu_mode == MODE_SEARCH)
            return "Shuffle results";
        if (menu_mode == MODE_RECENT)
            return "Shuffle recent";
        if (menu_mode == MODE_TOP)
            return "Shuffle most played";
        return menu_mode == MODE_TRACKS ? "Shuffle this list" : "Shuffle this folder";
    case M_DELETE: return "Delete…";
    case M_DEL_YES: return "Move to trash";
    case M_DEL_NO: return "Cancel";
    default: return "Clear queue";
    }
}

/* ---- quick shuffle: the paths go into ppaths, shuffle turns on ---- */

static int sh_n, sh_seen;

/* Reservoir: keeps a fair random LIB_MAX when there are more. */
static void sh_add(const char *path)
{
    int at = sh_n < LIB_MAX ? sh_n++ : rand() % (sh_seen + 1);
    sh_seen++;
    if (at < LIB_MAX)
        snprintf(ppaths[at], LIB_PATH, "%s", path);
}

static void shuffle_play(void)
{
    sh_n = sh_seen = 0;
    const idx_t *x = index_get();
    switch (menu_mode) {
    case MODE_HOME:
        for (int i = 0; i < x->n; i++)
            sh_add(x->t[i].path);
        break;
    case MODE_ARTISTS:
    case MODE_ALBUMS: {
        int n = select_ids(menu_artist, menu_album, v_ids);
        for (int i = 0; i < n; i++)
            sh_add(ix(v_ids[i])->path);
        break;
    }
    case MODE_TRACKS:
        for (int i = 0; i < ntrk; i++)
            sh_add(ix(trk[i])->path);
        break;
    case MODE_FAVS:
        for (int i = 0; i < nfav; i++)
            sh_add(favs[i]);
        break;
    case MODE_SEARCH:
        for (int i = 0; i < nsres; i++)
            sh_add(sres_path(i));
        break;
    case MODE_RECENT:
        for (int i = 0; i < nrecent; i++)
            sh_add(recent[i]);
        break;
    case MODE_TOP:
        for (int i = 0; i < ntop; i++)
            sh_add(top_path(i));
        break;
    default: {   /* the library: a folder and its subfolders, or this folder */
        char folder[LIB_PATH];
        if (nents && ents[cursor].is_dir)
            snprintf(folder, sizeof folder, "%s", menu_path);
        else
            snprintf(folder, sizeof folder, "%s", dir);
        size_t fl = strlen(folder);
        for (int i = 0; i < x->n; i++)
            if (strncmp(x->t[i].path, folder, fl) == 0 && x->t[i].path[fl] == '/')
                sh_add(x->t[i].path);
        if (sh_n == 0) {   /* no index yet: the files of the folder itself */
            static lib_entry_t tmp[LIB_MAX];
            int n = lib_scan(folder, tmp, LIB_MAX);
            char p[LIB_PATH];
            for (int i = 0; i < n; i++)
                if (!tmp[i].is_dir && lib_join(p, sizeof p, folder, tmp[i].name) == 0)
                    sh_add(p);
        }
        break;
    }
    }
    if (sh_n == 0) {
        show_toast(index_busy() ? "Still reading the card" : "Nothing to play");
        return;
    }
    psrc = SRC_PATHS;
    nplist = sh_n;
    pdir[0] = '\0';
    if (!opt_shuffle) {
        opt_shuffle = 1;
        settings_save_int("shuffle", 1);
    }
    int pos;
    build_order(rand() % sh_n, &pos);
    play_pos(pos);
    char msg[64];
    snprintf(msg, sizeof msg, "Shuffling %d track%s", sh_n, sh_n == 1 ? "" : "s");
    show_toast(msg);
}

/* ---- delete: the file moves to <root>/.trash, keeping its folders ---- */

/* Drops `path` from the play list, keeping the order of the rest. */
static void pl_remove(const char *path)
{
    for (int li = 0; li < nplist; li++) {
        char p[LIB_PATH];
        if (psrc == SRC_PATHS)
            snprintf(p, sizeof p, "%s", ppaths[li]);
        else if (lib_join(p, sizeof p, pdir, plist[li].name) != 0)
            continue;
        if (strcmp(p, path) != 0)
            continue;
        if (psrc == SRC_PATHS)
            memmove(ppaths[li], ppaths[li + 1], (size_t)(nplist - li - 1) * LIB_PATH);
        else
            memmove(&plist[li], &plist[li + 1], (size_t)(nplist - li - 1) * sizeof plist[0]);
        int k = 0;
        while (k < nplist && order[k] != li)
            k++;
        if (k < nplist)
            memmove(&order[k], &order[k + 1], (size_t)(nplist - k - 1) * sizeof order[0]);
        nplist--;
        for (int j = 0; j < nplist; j++)
            if (order[j] > li)
                order[j]--;
        if (k <= pidx)
            pidx--;   /* the current one gone: pidx + 1 is the one after it */
        return;
    }
}

static int trash_move(const char *path)
{
    size_t rl = strlen(root);
    if (strncmp(path, root, rl) != 0 || path[rl] != '/')
        return -1;
    char dst[LIB_PATH + 32];
    snprintf(dst, sizeof dst, "%s/.trash%s", root, path + rl);
    for (char *q = dst + rl + 1; *q; q++) {
        if (*q == '/') {
            *q = '\0';
            mkdir(dst, 0755);
            *q = '/';
        }
    }
    /* A file of that name already in the trash: add " (2)", " (3)"... */
    char try_[LIB_PATH + 48];
    snprintf(try_, sizeof try_, "%s", dst);
    for (int k = 2; access(try_, F_OK) == 0 && k < 100; k++) {
        const char *dot = strrchr(dst, '.');
        const char *sl = strrchr(dst, '/');
        int stem = dot && dot > sl ? (int)(dot - dst) : (int)strlen(dst);
        snprintf(try_, sizeof try_, "%.*s (%d)%s", stem, dst, k, dst + stem);
    }
    return rename(path, try_);
}

static void forget_deleted(void)
{
    int gone = 0;
    for (int i = 0; i < ndeleted; i++)
        gone += index_forget(deleted[i]);
    if (gone)
        index_refresh();
}

static void delete_track(const char *path_in)
{
    char path[LIB_PATH];
    snprintf(path, sizeof path, "%s", path_in);   /* path_in may be in a list below */
    if (trash_move(path) != 0) {
        show_toast("Could not delete");
        return;
    }
    int was_current = strcmp(cur_path, path) == 0;
    pl_remove(path);
    for (int i = nq - 1; i >= 0; i--)
        if (strcmp(uq[i], path) == 0)
            q_remove(i);
    int f = fav_index(path);
    if (f >= 0) {
        memmove(favs[f], favs[f + 1], (size_t)(nfav - f - 1) * LIB_PATH);
        nfav--;
        if (fav_cursor >= nfav && fav_cursor > 0)
            fav_cursor = nfav - 1;
        favs_save();
    }
    if (strcmp(resume_path, path) == 0)
        resume_path[0] = '\0';
    hist_forget(path);
    if (ndeleted < DEL_MAX)
        snprintf(deleted[ndeleted++], LIB_PATH, "%s", path);
    forget_deleted();
    if (mode == MODE_BROWSE) {
        int keep = cursor, keep_top = top;
        reload(NULL);
        cursor = keep < nents ? keep : (nents ? nents - 1 : 0);
        top = keep_top;
        clamp_cursor(&cursor, &top, nents);
    }
    if (was_current) {
        char next[LIB_PATH];
        int pos, kind = engine_state() != ENG_STOPPED ? decide_next(0, next, sizeof next, &pos) : NX_NONE;
        if (kind == NX_SAME || !play_next_of(kind, next, pos)) {
            engine_halt();
            cur_path[0] = '\0';
            engine_set_next(NULL);
            if (mode == MODE_NOW)
                mode = now_back == MODE_NOW ? MODE_HOME : now_back;
        }
    } else {
        queue_next();
    }
    show_toast("Moved to trash");
    dirty = 1;
}

static void menu_run(mitem_t m)
{
    char msg[64];
    switch (m) {
    case M_PLAY_NEXT:
        q_insert(0, menu_path);
        show_toast(nq < Q_MAX ? "Plays next" : "Queue is full");
        queue_changed();
        break;
    case M_ADD_QUEUE:
        q_insert(nq, menu_path);
        snprintf(msg, sizeof msg, "Added to queue (%d)", nq);
        show_toast(msg);
        queue_changed();
        break;
    case M_FAV:
        fav_toggle(menu_path);
        break;
    case M_ADD_FOLDER: {
        static lib_entry_t tmp[LIB_MAX];
        int n = lib_scan(menu_path, tmp, LIB_MAX), added = 0;
        for (int i = 0; i < n && nq < Q_MAX; i++) {
            char p[LIB_PATH];
            if (!tmp[i].is_dir && lib_join(p, sizeof p, menu_path, tmp[i].name) == 0) {
                q_insert(nq, p);
                added++;
            }
        }
        snprintf(msg, sizeof msg, "Added %d track%s to queue", added, added == 1 ? "" : "s");
        show_toast(msg);
        queue_changed();
        break;
    }
    case M_ADD_ALL: {
        int n = select_ids(menu_artist, menu_album, v_ids), added = 0;
        for (int i = 0; i < n && nq < Q_MAX; i++, added++)
            q_insert(nq, ix(v_ids[i])->path);
        snprintf(msg, sizeof msg, "Added %d track%s to queue", added, added == 1 ? "" : "s");
        show_toast(msg);
        queue_changed();
        break;
    }
    case M_SHOW_QUEUE:
        q_back = mode;
        mode = MODE_QUEUE;
        break;
    case M_PLAY_NOW:
        play_queued(menu_index, 1);
        break;
    case M_SHUFFLE:
        shuffle_play();
        break;
    case M_DELETE:
        /* Ask first; the cursor starts on Cancel. */
        menu_n = 0;
        menu_add(M_DEL_YES);
        menu_add(M_DEL_NO);
        menu_cursor = 1;
        menu_confirm = 1;
        menu_on = 1;
        break;
    case M_DEL_YES:
        delete_track(menu_path);
        break;
    case M_DEL_NO:
        break;
    case M_MOVE_TOP:
        if (menu_index > 0) {
            char p[LIB_PATH];
            snprintf(p, sizeof p, "%s", uq[menu_index]);
            q_remove(menu_index);
            q_insert(0, p);
            q_cursor = 0;
            queue_next();
        }
        break;
    case M_REMOVE:
        q_remove(menu_index);
        queue_next();
        break;
    default:
        nq = 0;
        q_cursor = q_top = 0;
        q_dirty = 1;
        show_toast("Queue cleared");
        queue_next();
        break;
    }
    dirty = 1;
}

static void menu_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
        menu_cursor = (menu_cursor + 1) % menu_n;
        break;
    case ACT_PREV:
        menu_cursor = (menu_cursor + menu_n - 1) % menu_n;
        break;
    case ACT_PLAYPAUSE:
        menu_on = 0;
        menu_run(menu_items[menu_cursor]);
        break;
    case ACT_BACK:
    case ACT_PLAY_HOLD:
        menu_on = 0;
        break;
    default:
        break;
    }
    dirty = 1;
}

static void usb_begin(void);

static int set_count(void)
{
    return page == PAGE_PLAYBACK ? 6 : 7;
}

/* Play on a settings row: the next value, saved at once. */
static void set_change(void)
{
    if (page == PAGE_PLAYBACK) {
        switch (set_cursor) {
        case 0:
            opt_shuffle = !opt_shuffle;
            settings_save_int("shuffle", opt_shuffle);
            if (pidx >= 0 && nplist > 0) {
                int pos, cur = order[pidx];
                build_order(cur, &pos);
                pidx = pos;
                queue_next();
            }
            break;
        case 1:
            opt_repeat = (opt_repeat + 1) % 3;
            settings_save_int("repeat", opt_repeat);
            queue_next();
            break;
        case 2:
            opt_sleep = (opt_sleep + 1) % N_SLEEP;
            sleep_until = opt_sleep ? now_cache + sleep_min[opt_sleep] * 60000L : 0;
            break;
        case 3:
            opt_autooff = (opt_autooff + 1) % N_AUTOOFF;
            settings_save_int("autooff", opt_autooff);
            break;
        case 4:
            opt_rg = (opt_rg + 1) % 3;
            settings_save_int("replaygain", opt_rg);
            engine_set_replaygain(opt_rg);
            break;
        default:
            opt_resume = !opt_resume;
            settings_save_int("resume", opt_resume);
            break;
        }
    } else if (set_cursor <= 1) {
        if (set_cursor == 0) {
            opt_timeout = (opt_timeout + 1) % N_TIMEOUT;
            settings_save_int("timeout", opt_timeout);
        } else {
            opt_bright = (opt_bright + 1) % N_BRIGHT;
            settings_save_int("brightness", opt_bright);
            backlight_level(bright_values[opt_bright]);
        }
    } else if (set_cursor == 2) {
        opt_lock = !opt_lock;
        settings_save_int("keylock", opt_lock);
    } else if (set_cursor == 3) {
        usb_begin();
    }
    dirty = 1;
}

static void settings_action(action_t a)
{
    int n = set_count();
    switch (a) {
    case ACT_NEXT:
        set_cursor = (set_cursor + 1) % n;
        dirty = 1;
        break;
    case ACT_PREV:
        set_cursor = (set_cursor + n - 1) % n;
        dirty = 1;
        break;
    case ACT_PLAYPAUSE:
        set_change();
        break;
    case ACT_BACK:
        mode = MODE_HOME;
        dirty = 1;
        break;
    default:
        break;
    }
}

/* ---- USB storage and auto power off ---- */

static const char *env_or(const char *name, const char *def)
{
    const char *v = getenv(name);
    return v && v[0] ? v : def;
}

/* Runs `<prog> <arg>`, output to the log. Returns its exit code (-1: could
 * not run). */
static int run_tool(const char *prog, const char *arg)
{
    char cmd[LIB_PATH + 96];
    snprintf(cmd, sizeof cmd, "'%s' %s >>/tmp/player-tools.log 2>&1 </dev/null", prog, arg);
    int rc = system(cmd);
    return rc == -1 || !WIFEXITED(rc) ? -1 : WEXITSTATUS(rc);
}

/* 1 while the computer holds the card: the LUN names a device. The
 * computer's eject empties it. */
static int usb_exported(void)
{
    FILE *f = fopen(env_or("PLAYER_USB_LUN",
                           "/sys/kernel/config/usb_gadget/adb_demo/functions/mass_storage.0/lun.0/file"),
                    "r");
    if (!f)
        return 0;
    char b[64] = "";
    if (!fgets(b, sizeof b, f))
        b[0] = '\0';
    fclose(f);
    return b[0] && b[0] != '\n';
}

static void usb_begin(void)
{
    if (usb_state != USB_OFF)
        return;
    if (access(env_or("PLAYER_USBDISK", "/usr/data/bin/v1-usbdisk"), X_OK) != 0) {
        show_toast("v1-usbdisk is not installed");
        return;
    }
    /* Let go of the card: stop playback, keep where it was for RESUME, and
     * wait for the tag reader. */
    save_position();
    if (q_dirty)
        q_save();
    if (cur_path[0]) {
        snprintf(resume_path, sizeof resume_path, "%s", cur_path);
        resume_ms = engine_state() != ENG_STOPPED ? engine_elapsed_ms() : 0;
    }
    engine_halt();
    cur_path[0] = '\0';
    pidx = -1;
    mode = MODE_USB;
    usb_state = USB_STARTING;
    usb_poll_at = now_cache + 150;   /* draw "Connecting" first */
    snprintf(usb_msg, sizeof usb_msg, "Connecting...");
    dirty = 1;
}

static void usb_end(void)
{
    usb_state = USB_ENDING;
    usb_poll_at = now_cache + 150;
    snprintf(usb_msg, sizeof usb_msg, "Taking the card back...");
    dirty = 1;
}

static void usb_back(void)
{
    if (usb_state != USB_ON)
        return;
    if (usb_exported() && now_cache >= usb_force_until) {
        usb_force_until = now_cache + 3000;
        snprintf(usb_msg, sizeof usb_msg, "Eject on the computer first");
        dirty = 1;
        return;
    }
    usb_end();
}

static void usb_tick(long now_ms)
{
    if (usb_state == USB_OFF || now_ms < usb_poll_at)
        return;
    const char *tool = env_or("PLAYER_USBDISK", "/usr/data/bin/v1-usbdisk");
    switch (usb_state) {
    case USB_STARTING:
        index_wait();
        if (run_tool(tool, "on --detached") == 0 && usb_exported()) {
            usb_state = USB_ON;
            snprintf(usb_msg, sizeof usb_msg, "Eject it there when done");
            usb_poll_at = now_ms + 1000;
        } else {
            /* The tool gives the card back itself when it fails. */
            usb_state = USB_ENDING;
            usb_poll_at = now_ms;
            show_toast("USB storage failed");
        }
        break;
    case USB_ON:
        usb_poll_at = now_ms + 1000;
        if (!usb_exported())   /* ejected on the computer */
            usb_end();
        break;
    default: /* USB_ENDING */
        run_tool(tool, "off --detached");
        usb_state = USB_OFF;
        mode = MODE_HOME;
        home_group = -1;
        {
            /* Stay in the folder the Library was in, or the nearest one
             * left of it (the computer may have moved or deleted it). */
            char keep[256] = "";
            if (nents > 0)
                snprintf(keep, sizeof keep, "%s", ents[cursor].name);
            struct stat st;
            while (strcmp(dir, root) != 0 &&
                   (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode))) {
                char *slash = strrchr(dir, '/');
                if (!slash || (size_t)(slash - dir) < strlen(root))
                    snprintf(dir, sizeof dir, "%s", root);
                else
                    *slash = '\0';
                keep[0] = '\0';
            }
            reload(keep[0] ? keep : NULL);
        }
        index_start(root);     /* read what changed */
        home_cursor = resume_path[0] ? 0 : 1;
        dirty = 1;
        break;
    }
    dirty = 1;
}

static void autooff_tick(long now_ms)
{
    if (engine_state() == ENG_PLAYING || batt_charging || usb_state != USB_OFF ||
        !opt_autooff) {
        active_ms = now_ms;
        return;
    }
    long since = last_key_ms > active_ms ? last_key_ms : active_ms;
    long left = since + autooff_min[opt_autooff] * 60000L - now_ms;
    if (left > AUTOOFF_WARN_MS)
        return;
    if (!screen_on) {
        screen_on = 1;
        backlight_set(1);
    }
    if (left > 0) {
        snprintf(toast, sizeof toast, "Power off in %ld s - any key", (left + 999) / 1000);
        toast_until = now_ms + 1100;
        dirty = 1;
        return;
    }
    if (powering_off)
        return;
    powering_off = 1;
    toast[0] = '\0';
    save_position();
    if (q_dirty)
        q_save();
    engine_halt();
    sync();
    dirty = 1;
    run_tool(env_or("PLAYER_POWEROFF", "/sbin/poweroff"), "");
}

int ui_powering_off(void)
{
    return powering_off;
}

void ui_init(const char *r)
{
    snprintf(root, sizeof root, "%s", r);
    snprintf(dir, sizeof dir, "%s", r);
    srand((unsigned)time(NULL));
    opt_shuffle = settings_load_int("shuffle", 0) != 0;
    opt_repeat = settings_load_int("repeat", REP_OFF);
    if (opt_repeat < 0 || opt_repeat > REP_ONE)
        opt_repeat = REP_OFF;
    opt_resume = settings_load_int("resume", 1) != 0;
    opt_rg = settings_load_int("replaygain", 1);
    if (opt_rg < 0 || opt_rg > 2)
        opt_rg = 1;
    engine_set_replaygain(opt_rg);
    opt_lock = settings_load_int("keylock", 1) != 0;
    opt_autooff = settings_load_int("autooff", 0);
    if (opt_autooff < 0 || opt_autooff >= N_AUTOOFF)
        opt_autooff = 0;
    opt_timeout = settings_load_int("timeout", 1);
    if (opt_timeout < 0 || opt_timeout >= N_TIMEOUT)
        opt_timeout = 1;
    opt_bright = settings_load_int("brightness", -1);
    if (opt_bright >= 0 && opt_bright < N_BRIGHT)
        backlight_level(bright_values[opt_bright]);
    else
        opt_bright = 3;
    favs_load();
    recent_load();
    plays_load();
    mode = MODE_HOME;       /* every start opens Home */
    home_cursor = 1;        /* Library; the card (0) when there is a track to resume */
    index_start(root);
    pidx = -1;
    cur_path[0] = '\0';
    q_load();
    from_queue = 0;
    menu_on = 0;
    resume_path[0] = '\0';

    /* Reopen the folder of the last track, cursor on it, if it is still on
     * the card (under the root). Playback waits for Play, and starts where
     * it was. */
    char last[LIB_PATH];
    size_t rl = strlen(root);
    if (settings_load_last(last, sizeof last) == 0 && strncmp(last, root, rl) == 0 &&
        last[rl] == '/') {
        snprintf(resume_path, sizeof resume_path, "%s", last);
        resume_ms = (unsigned long long)settings_load_int("lastpos", 0) * 1000;
        char *slash = strrchr(last, '/');
        if (slash > last + rl) {
            *slash = '\0';
            snprintf(dir, sizeof dir, "%s", last);
            reload(slash + 1);
            if (nents > 0 && strcmp(ents[cursor].name, slash + 1) == 0) {
                home_cursor = 0;   /* the Now Playing card: Play resumes */
                return;
            }
            resume_path[0] = '\0';   /* the track is gone */
            if (nents > 0)
                return;
        }
        resume_path[0] = '\0';
        snprintf(dir, sizeof dir, "%s", root);
    }
    reload(NULL);
}

void ui_shutdown(void)
{
    save_position();
    if (q_dirty)
        q_save();
}

const char *ui_dir(void)
{
    return dir;
}

const char *ui_cursor_name(void)
{
    switch (mode) {
    case MODE_ARTISTS:
        return nart ? cname(art[art_cursor].rep) : "";
    case MODE_ALBUMS:
        return !nalb ? "" : alb[alb_cursor].rep < 0 ? "All tracks" : ix(alb[alb_cursor].rep)->album;
    case MODE_TRACKS:
        return ntrk ? ix(trk[trk_cursor])->title : "";
    case MODE_TOOLS:
        return tools_cursor_name();
    default:
        return nents > 0 ? ents[cursor].name : "";
    }
}

const char *ui_screen(void)
{
    if (mode == MODE_TOOLS)
        return tools_screen_name();
    static const char *const names[] = {"home", "browse", "now", "favs", "settings", "queue",
                                        "artists", "albums", "tracks", "search", "recent",
                                        "top", "usb", "group", "tools"};
    return (int)mode < (int)(sizeof names / sizeof names[0]) ? names[mode] : "?";
}

const char *ui_now_path(void)
{
    return cur_path;
}

int ui_playlist_len(void)
{
    return nplist;
}

void ui_browse(const char *folder)
{
    snprintf(dir, sizeof dir, "%s", folder);
    reload(NULL);
    mode = MODE_BROWSE;
}

void ui_search(const char *q)
{
    snprintf(sq, sizeof sq, "%s", q);
    sq_len = (int)strlen(sq);
    mode = MODE_SEARCH;
    s_focus = 0;
    s_pick = 0;
    search_run(0);
}

int ui_results(void)
{
    return s_total;
}

int ui_recent_len(void)
{
    return nrecent;
}

int ui_plays_of(const char *path)
{
    for (int i = 0; i < nplays; i++)
        if (strcmp(plays[i].path, path) == 0)
            return plays[i].n;
    return 0;
}

/* Tests: tile 0 is Home on the Now Playing card; 1-10 open the group that
 * holds that screen, the cursor on it. */
void ui_home(int tile)
{
    mode = MODE_HOME;
    home_group = -1;
    menu_on = 0;
    home_cursor = 0;
    for (int g = 0; tile > 0 && g < (int)(sizeof hgroups / sizeof hgroups[0]); g++)
        for (int i = 0; i < hgroups[g].n; i++)
            if (hgroups[g].tiles[i] == tile) {
                mode = MODE_GROUP;
                home_group = g;
                grp_cursor = i;
                home_cursor = g == 0 ? 1 : g == 1 ? 2 : 4;
            }
    dirty = 1;
}

int ui_menu_open(void)
{
    return menu_on;
}

int ui_favorites(void)
{
    return nfav;
}

int ui_queue_len(void)
{
    return nq;
}

void ui_index_wait(void)
{
    index_wait();
    if (index_poll())
        index_refresh();
}

static void ui_action_(action_t a);

/* A screen opened from a group goes back to that group, not to Home. */
void ui_action(action_t a)
{
    mode_t_ before = mode;
    ui_action_(a);
    if (mode == MODE_HOME && home_group >= 0 && before != MODE_HOME &&
        before != MODE_GROUP && before != MODE_NOW && before != MODE_USB)
        mode = MODE_GROUP;
}

static void ui_action_(action_t a)
{
    if (powering_off)
        return;
    if (mode == MODE_USB) {
        if (!screen_on) {
            screen_on = 1;
            backlight_set(1);
            dirty = 1;
            return;
        }
        if (a == ACT_POWER || a == ACT_BACK)
            usb_back();
        return;
    }
    if (!screen_on) {
        /* Key lock: with the screen off only Power acts, and only wakes it
         * (no pocket presses). Without it any key wakes the screen, and the
         * keys other than Power also act. */
        if (opt_lock && a != ACT_POWER && a != ACT_BACK)
            return;
        screen_on = 1;
        backlight_set(1);
        dirty = 1;
        if (a == ACT_POWER || opt_lock)
            return;
    } else if (a == ACT_POWER && mode == MODE_NOW) {
        screen_on = 0;
        backlight_set(0);
        return;
    }
    if (a == ACT_POWER)
        a = ACT_BACK;
    /* Volume works the same on every screen. */
    if (a == ACT_VOL_UP || a == ACT_VOL_DOWN) {
        set_volume(a == ACT_VOL_UP ? 1 : -1);
        return;
    }
    if (menu_on) {
        menu_action(a);
        return;
    }
    if (a == ACT_PLAY_HOLD && !(mode == MODE_SEARCH && !s_focus)) {
        menu_open();
        return;
    }
    switch (mode) {
    case MODE_HOME: home_action(a); break;
    case MODE_BROWSE: browse_action(a); break;
    case MODE_NOW: now_action(a); break;
    case MODE_FAVS: favs_action(a); break;
    case MODE_QUEUE: queue_action(a); break;
    case MODE_ARTISTS: artists_action(a); break;
    case MODE_ALBUMS: albums_action(a); break;
    case MODE_TRACKS: tracks_action(a); break;
    case MODE_SEARCH: search_action(a); break;
    case MODE_RECENT:
    case MODE_TOP: hist_action(a); break;
    case MODE_USB: break;
    case MODE_GROUP: group_action(a); break;
    case MODE_TOOLS:
        if (tools_action(a))
            mode = MODE_HOME;
        dirty = 1;
        break;
    default: settings_action(a); break;
    }
}

/* The engine has moved on to the queued track: follow it on screen. */
void ui_track_advanced(void)
{
    char path[LIB_PATH];
    snprintf(path, sizeof path, "%s", next_ui_path);
    switch (next_kind) {
    case NX_QUEUE:
        for (int i = 0; i < nq; i++) {
            if (strcmp(uq[i], path) == 0) {
                q_remove(i);
                break;
            }
        }
        from_queue = 1;
        break;
    case NX_LIST:
        pidx = queued;
        from_queue = 0;
        break;
    case NX_SAME:
        break;
    default:
        return;
    }
    track_info(path);
    queue_next();
    dirty = 1;
}

static int fail_streak;   /* tracks in a row that ended at once (unreadable) */

void ui_track_finished(void)
{
    fail_streak = engine_elapsed_ms() < 500 ? fail_streak + 1 : 0;
    char path[LIB_PATH];
    int pos, kind = decide_next(1, path, sizeof path, &pos);
    if (fail_streak <= 20 && play_next_of(kind, path, pos)) {
        /* started */
    } else {
        fail_streak = 0;
        dirty = 1;   /* end of the list: stay on the screen, stopped */
    }
}

void ui_mark(long now_ms)
{
    last_key_ms = now_ms;
}

/* Rows still sliding into place, in pixels (0 when done). */
static int slide_offset(long now_ms)
{
    if (!slide_from)
        return 0;
    long t = now_ms - slide_at;
    if (t >= SLIDE_MS || t < 0) {
        slide_from = 0;
        return 0;
    }
    float k = 1.0f - (float)t / SLIDE_MS;   /* ease out: fast, then settles */
    return (int)(slide_from * k * k);
}

static int animating(void)
{
    return screen_on && (marq_moving || slide_from);
}

int ui_wait_ms(long now_ms)
{
    int w = 200;
    if (skip_pending) {
        long d = skip_at - now_ms;
        w = d < 5 ? 5 : (int)d;
    }
    if (animating() && w > ANIM_FRAME_MS)
        w = ANIM_FRAME_MS;
    if (screen_on && marq_wake) {
        long d = marq_wake - now_ms;
        if (d < w)
            w = d < 5 ? 5 : (int)d;
    }
    if (screen_on && mode == MODE_TOOLS) {
        int tw = tools_wait_ms();
        if (tw < w)
            w = tw;
    }
    return w;
}

void ui_tick(long now_ms)
{
    now_cache = now_ms;
    if (screen_on && mode == MODE_TOOLS && tools_tick(now_ms))
        dirty = 1;
    if (q_dirty)
        q_save();
    if (index_poll()) {
        index_refresh();
        forget_deleted();
    }
    /* While the first index is built, the lists show how far it got. */
    if (!nart && index_busy() && now_ms - idx_drawn_at >= 1000 &&
        (mode == MODE_HOME || mode == MODE_GROUP || mode == MODE_ARTISTS || mode == MODE_ALBUMS)) {
        idx_drawn_at = now_ms;
        dirty = 1;
    }
    int tmo = timeout_ms[opt_timeout];
    if (screen_on && tmo && now_ms - last_key_ms >= tmo) {
        screen_on = 0;
        backlight_set(0);
    }
    if (skip_pending && now_ms >= skip_at) {
        int d = skip_pending;
        skip_pending = 0;
        if (mode == MODE_NOW)
            do_skip(d);
    }
    if (jump_until_ms && now_ms >= jump_until_ms) {
        jump_until_ms = 0;
        dirty = 1;
    }
    if (vol_shown && now_ms >= vol_until_ms) {
        vol_shown = 0;
        dirty = 1;
    }
    if (toast[0] && now_ms >= toast_until) {
        toast[0] = '\0';
        dirty = 1;
    }
    if (sleep_until && now_ms >= sleep_until) {
        sleep_until = 0;
        opt_sleep = 0;
        if (engine_state() == ENG_PLAYING) {
            engine_toggle_pause();
            save_position();
        }
        dirty = 1;
    }
    usb_tick(now_ms);
    autooff_tick(now_ms);
    if (cur_path[0] && !counted && engine_state() == ENG_PLAYING) {
        unsigned long long need = PLAY_COUNT_MS, len = engine_length_ms();
        if (len && len / 2 < need)
            need = len / 2;
        if (engine_elapsed_ms() >= need) {
            counted = 1;
            hist_played(cur_path);
        }
    }
    if (cur_path[0] && engine_state() == ENG_PLAYING && now_ms >= pos_save_at) {
        pos_save_at = now_ms + POS_SAVE_MS;
        save_position();
    }
    if (now_ms >= batt_next_ms) {
        batt_next_ms = now_ms + BATT_POLL_MS;
        int pct = -1, chg = 0;
        FILE *f = fopen("/sys/class/power_supply/battery/capacity", "r");
        if (f) {
            if (fscanf(f, "%d", &pct) != 1)
                pct = -1;
            fclose(f);
        }
        char st[32] = "";
        f = fopen("/sys/class/power_supply/battery/status", "r");
        if (f) {
            if (!fgets(st, sizeof st, f))
                st[0] = '\0';
            fclose(f);
        }
        chg = strncmp(st, "Charging", 8) == 0 || strncmp(st, "Full", 4) == 0;
        if (pct != batt_pct || chg != batt_charging) {
            batt_pct = pct;
            batt_charging = chg;
            dirty = 1;
        }
    }
}

/* Screens with a clock of the track repaint each second; the rest only on
 * a change. Repainting every tick re-panned the panel and flickered. */
static long drawn_sec = -1, drawn_min = -1;
static int drawn_state = -1, drawn_vol = -1, drawn_idx = -1;

int ui_wants_draw(void)
{
    if (!screen_on)
        return 0;
    if (dirty)
        return 1;
    if (animating() && now_cache - drawn_at >= ANIM_FRAME_MS)
        return 1;
    if (marq_wake && now_cache >= marq_wake)
        return 1;
    if ((long)(time(NULL) / 60) != drawn_min)
        return 1;   /* the clock */
    if (!cur_path[0])
        return 0;
    int state = (int)engine_state();
    if (state != drawn_state || pidx != drawn_idx || engine_volume() != drawn_vol)
        return 1;
    if (mode == MODE_NOW || mode == MODE_HOME || mini_on())
        return (long)(engine_elapsed_ms() / 1000) != drawn_sec;
    return 0;
}

/* ---- drawing: the Reload theme, from the theme prototype ----
 * Geometry follows prototype/src/components/V1CanvasScreen.tsx (Home, Files, Now
 * Playing, settings lists). */

static void mmss(char *out, unsigned size, unsigned long long ms)
{
    unsigned long long s = ms / 1000;
    if (s >= 3600)
        snprintf(out, size, "%llu:%02llu:%02llu", s / 3600, s / 60 % 60, s % 60);
    else
        snprintf(out, size, "%llu:%02llu", s / 60, s % 60);
}

/* Text placed by the top of its line; gfx_text wants the baseline. */
static int text_at(const font_t *f, int x, int top, const char *s, uint32_t c, int max_w)
{
    return gfx_text(f, x, top + f->ascent, s, c, max_w);
}

static void text_center(const font_t *f, int x, int w, int top, const char *s, uint32_t c)
{
    int tw = gfx_text_width(f, s);
    if (tw > w)
        tw = w;
    gfx_text(f, x + (w - tw) / 2, top + f->ascent, s, c, w);
}

static int text_right(const font_t *f, int right, int top, const char *s, uint32_t c)
{
    int x = right - gfx_text_width(f, s);
    gfx_text(f, x, top + f->ascent, s, c, 0);
    return x;
}

static void wake_at(long t)
{
    if (!marq_wake || t < marq_wake)
        marq_wake = t;
}

/* Text in a box `w` wide. Too wide: it waits, then scrolls in a loop
 * (MARQ_LOOPS times per text), clipped to the box. `slot` keeps the timing
 * of each place on screen apart. */
static void marquee(int slot, const font_t *f, int x, int top, const char *s, uint32_t c, int w)
{
    int tw = gfx_text_width(f, s);
    if (tw <= w || w <= 0) {
        text_at(f, x, top, s, c, 0);
        return;
    }
    if (strcmp(marq[slot].key, s) != 0) {
        snprintf(marq[slot].key, sizeof marq[slot].key, "%s", s);
        marq[slot].since = now_cache;
    }
    int cycle = tw + MARQ_GAP;
    long run = (long)cycle * 1000 / MARQ_PX_S;   /* one pass, ms */
    long t = now_cache - marq[slot].since;
    if (t < MARQ_WAIT_MS || t >= MARQ_LOOPS * (MARQ_WAIT_MS + run)) {
        text_at(f, x, top, s, c, w);   /* still, with an ellipsis */
        if (t < MARQ_WAIT_MS)
            wake_at(marq[slot].since + MARQ_WAIT_MS);
        return;
    }
    long in = t % (MARQ_WAIT_MS + run);
    int off = 0;
    if (in < MARQ_WAIT_MS)
        wake_at(now_cache - in + MARQ_WAIT_MS);   /* resting between passes */
    else {
        off = (int)((in - MARQ_WAIT_MS) * MARQ_PX_S / 1000);
        marq_moving = 1;
    }
    gfx_text_clip(x, x + w);
    text_at(f, x - off, top, s, c, 0);
    text_at(f, x - off + cycle, top, s, c, 0);
    gfx_text_noclip();
}

/* A file name without its extension. */
static void strip_ext(char *out, unsigned size, const char *name)
{
    snprintf(out, size, "%s", name);
    char *dot = strrchr(out, '.');
    if (dot && dot != out)
        *dot = '\0';
}

/* The title to show: the tag, else the file name without its extension. */
static void track_title(char *out, unsigned size)
{
    if (cur_tags.title[0])
        snprintf(out, size, "%s", cur_tags.title);
    else
        strip_ext(out, size, base_name(cur_path));
}

static const char *track_artist(void)
{
    return cur_tags.artist[0] ? cur_tags.artist : cur_tags.album;
}

static void clock_text(char *out, unsigned size)
{
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    snprintf(out, size, "%02d:%02d", tm.tm_hour, tm.tm_min);
}

static void volume_text(char *out, unsigned size)
{
    int v = engine_volume();
    if (v <= 0)
        snprintf(out, size, "VOL MUTE");
    else if (v == VOL_MAX)
        snprintf(out, size, "VOL 0 dB");
    else
        snprintf(out, size, "VOL %d dB", -(VOL_MAX - v) * 3);
}

static void rate_text(char *out, unsigned size)
{
    unsigned rate = engine_rate();
    if (rate % 1000)
        snprintf(out, size, "%u.%u kHz", rate / 1000, rate % 1000 / 100);
    else if (rate)
        snprintf(out, size, "%u kHz", rate / 1000);
    else
        out[0] = '\0';
}

static const char *file_codec(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot && strcasecmp(dot, ".mp3") == 0 ? "MP3" : "FLAC";
}

/* Rows of decreasing width: the ribbon's slanted right edge. */
static void ribbon(int x, int y, int w, int h, float slope, uint32_t c)
{
    for (int r = 0; r < h; r++) {
        int rw = (int)(w - r * slope + 0.5f);
        if (rw > 0)
            gfx_rect(x, y + r, rw, 1, c);
    }
}

/* A slanted stroke, leaning like the ribbon's edge. */
static void slash(int x, int y, int thick, int h, float slope, uint32_t c)
{
    for (int r = 0; r < h; r++)
        gfx_rect((int)(x - r * slope + 0.5f), y + r, thick, 1, c);
}

static void outline(int x, int y, int w, int h, uint32_t c)
{
    gfx_rect(x, y, w, 1, c);
    gfx_rect(x, y + h - 1, w, 1, c);
    gfx_rect(x, y, 1, h, c);
    gfx_rect(x + w - 1, y, 1, h, c);
}

/* Pixel icons, drawn row by row so they stay sharp. */
static void icon_play(int cx, int cy, int half, uint32_t c)
{
    for (int i = -half; i <= half; i++) {
        int a = i < 0 ? -i : i;
        gfx_rect(cx - half + 2, cy + i, 1 + (half - a) * 5 / 3, 1, c);
    }
}

static void icon_pause(int cx, int cy, int half, uint32_t c)
{
    int bw = half > 4 ? 3 : 2;
    gfx_rect(cx - bw - 1, cy - half, bw, half * 2 + 1, c);
    gfx_rect(cx + 2, cy - half, bw, half * 2 + 1, c);
}

/* Triangle pointing left (dir -1) or right (dir 1), 6 wide, 11 high. */
static void tri(int x, int cy, int dir, uint32_t c)
{
    for (int i = -5; i <= 5; i++) {
        int a = i < 0 ? -i : i;
        int w = 6 - a * 6 / 5;
        if (w <= 0)
            w = 1;
        gfx_rect(dir < 0 ? x + 6 - w : x, cy + i, w, 1, c);
    }
}

static void icon_prev(int cx, int cy, uint32_t c)
{
    gfx_rect(cx - 8, cy - 5, 2, 11, c);
    tri(cx - 5, cy, -1, c);
    tri(cx + 1, cy, -1, c);
}

static void icon_next(int cx, int cy, uint32_t c)
{
    gfx_rect(cx + 7, cy - 5, 2, 11, c);
    tri(cx - 6, cy, 1, c);
    tri(cx, cy, 1, c);
}

static void icon_folder(int x, int y, uint32_t c)
{
    gfx_rect(x, y, 5, 2, c);
    gfx_rect(x, y + 2, 12, 8, c);
}

/* Home tile icons, 14x12 pixels, top-left at (x, y). */
static void tile_icon(int i, int x, int y, uint32_t c, uint32_t bg)
{
    switch (i) {
    case 0:   /* Library: a folder */
        gfx_rect(x, y + 1, 6, 2, c);
        gfx_rect(x, y + 3, 14, 9, c);
        break;
    case 1:   /* Artists: head and shoulders */
        gfx_circle(x + 7, y + 3, 3, c);
        gfx_round_rect(x + 1, y + 7, 12, 5, 2, c);
        break;
    case 2:   /* Albums: a disc */
        gfx_circle(x + 7, y + 6, 6, c);
        gfx_circle(x + 7, y + 6, 2, bg);
        break;
    case 3:   /* Queue: three lines */
        for (int k = 0; k < 3; k++)
            gfx_rect(x, y + 1 + k * 4, k == 2 ? 9 : 14, 2, c);
        break;
    case 4:   /* Favourites: a heart */
        gfx_circle(x + 4, y + 4, 3, c);
        gfx_circle(x + 10, y + 4, 3, c);
        gfx_triangle(x + 1, y + 5, x + 13, y + 5, x + 7, y + 12, c);
        break;
    case 5:   /* Playback: two crossing arrows (shuffle) */
        gfx_rect(x, y + 2, 4, 2, c);
        gfx_rect(x, y + 9, 4, 2, c);
        for (int k = 0; k < 6; k++) {
            gfx_rect(x + 4 + k, y + 3 + k, 2, 2, c);
            gfx_rect(x + 4 + k, y + 8 - k, 2, 2, c);
        }
        gfx_triangle(x + 10, y, x + 14, y + 3, x + 10, y + 6, c);
        gfx_triangle(x + 10, y + 7, x + 14, y + 10, x + 10, y + 13, c);
        break;
    case 6:   /* Display: a sun */
        gfx_circle(x + 7, y + 6, 3, c);
        gfx_rect(x + 6, y - 1, 2, 2, c);
        gfx_rect(x + 6, y + 11, 2, 2, c);
        gfx_rect(x, y + 5, 2, 2, c);
        gfx_rect(x + 12, y + 5, 2, 2, c);
        break;
    case 8:   /* Search: a lens and handle */
        gfx_circle(x + 6, y + 5, 5, c);
        gfx_circle(x + 6, y + 5, 3, bg);
        for (int k = 0; k < 4; k++)
            gfx_rect(x + 9 + k, y + 9 + k, 2, 2, c);
        break;
    case 9:   /* Recent: a clock */
        gfx_circle(x + 7, y + 6, 6, c);
        gfx_circle(x + 7, y + 6, 4, bg);
        gfx_rect(x + 7, y + 3, 1, 4, c);
        gfx_rect(x + 7, y + 6, 3, 1, c);
        break;
    case 10:  /* Most played: rising bars */
        gfx_rect(x, y + 8, 3, 4, c);
        gfx_rect(x + 5, y + 4, 3, 8, c);
        gfx_rect(x + 10, y, 3, 12, c);
        break;
    default:  /* Settings: sliders */
        gfx_rect(x, y + 2, 14, 1, c);
        gfx_rect(x, y + 9, 14, 1, c);
        gfx_rect(x + 3, y, 3, 5, c);
        gfx_rect(x + 9, y + 7, 3, 5, c);
        break;
    }
}

/* Battery: outline, nub, fill by charge; yellow when low, sky when charging. */
static void battery(int x, int y)
{
    if (batt_pct < 0)
        return;
    outline(x, y, 18, 9, C_MUTED);
    gfx_rect(x + 18, y + 3, 2, 3, C_MUTED);
    int fw = batt_pct * 14 / 100;
    if (fw < 1)
        fw = 1;
    uint32_t c = batt_charging ? C_SECOND : batt_pct <= 15 ? C_HOT : C_FG;
    gfx_rect(x + 2, y + 2, fw, 5, c);
}

/* Library header: the folder name on a slanted cobalt ribbon, a sky slash,
 * clock (or the volume just set) and battery on the right. */
static void draw_header(const char *title)
{
    gfx_rect(0, 0, SCREEN_W, HDR_H, C_SURF);
    ribbon(0, 0, 144, HDR_H, 0.3f, C_ACCENT);
    slash(148 + 10, 0, 3, HDR_H, 0.3f, C_SECOND);
    char t[LIB_PATH + 8];
    snprintf(t, sizeof t, "‹ %s", title);
    text_at(&font_g11b, 8, 9, t, C_FG, 126);
    char right[32];
    if (vol_shown) {
        volume_text(right, sizeof right);
        text_right(&font_g9, 234, 11, right, C_FG);
        return;
    }
    clock_text(right, sizeof right);
    text_right(&font_g9, batt_pct >= 0 ? 206 : 234, 11, right, C_MUTED);
    battery(212, 13);
}

/* The library row text: folders show their name over "Folder"; files
 * named "Artist - Title" split in two lines, else one line. */
static void row_text(const lib_entry_t *e, char *l1, unsigned s1, char *l2, unsigned s2)
{
    if (e->is_dir) {
        snprintf(l1, s1, "%s", e->name);
        snprintf(l2, s2, "Folder");
        return;
    }
    char base[LIB_NAME];
    strip_ext(base, sizeof base, e->name);
    char *sep = strstr(base, " - ");
    if (sep) {
        *sep = '\0';
        const char *lead = base;
        /* "01 - Title": a track number is not an artist. */
        int digits = 1;
        for (const char *p = lead; *p; p++)
            if (*p < '0' || *p > '9')
                digits = 0;
        snprintf(l1, s1, "%s", sep + 3);
        snprintf(l2, s2, "%s", digits ? "" : lead);
        return;
    }
    snprintf(l1, s1, "%s", base);
    l2[0] = '\0';   /* the codec is already on the right */
}


/* ---- lists: the library and the favourites share one row layout ---- */

typedef struct {
    char l1[LIB_PATH], l2[LIB_PATH];
    const char *right;   /* codec, or NULL for a chevron (folder, artist, album) */
    int is_dir, playing, number;
} row_t;

static int is_current(const char *path)
{
    return mini_on() && strcmp(cur_path, path) == 0;
}

static void browse_row(int i, row_t *r)
{
    row_text(&ents[i], r->l1, sizeof r->l1, r->l2, sizeof r->l2);
    r->is_dir = ents[i].is_dir;
    r->right = r->is_dir ? NULL : file_codec(ents[i].name);
    char path[LIB_PATH];
    r->playing = !r->is_dir && lib_join(path, sizeof path, dir, ents[i].name) == 0 && is_current(path);
    int nd = 0;
    while (nd < nents && ents[nd].is_dir)
        nd++;
    r->number = i - nd + 1;
}

static void fav_row(int i, row_t *r)
{
    lib_entry_t e;
    snprintf(e.name, sizeof e.name, "%s", base_name(favs[i]));
    e.is_dir = 0;
    row_text(&e, r->l1, sizeof r->l1, r->l2, sizeof r->l2);
    if (!r->l2[0]) {
        /* The folder it is in, as the second line. */
        char d[LIB_PATH];
        snprintf(d, sizeof d, "%s", favs[i]);
        char *sl = strrchr(d, '/');
        if (sl)
            *sl = '\0';
        snprintf(r->l2, sizeof r->l2, "%s", base_name(d));
    }
    r->is_dir = 0;
    r->right = file_codec(favs[i]);
    r->playing = is_current(favs[i]);
    r->number = i + 1;
}

static void draw_mini(void)
{
    int y = SCREEN_H - MINI_H;
    gfx_rect(0, y, SCREEN_W, MINI_H, C_SURF);
    unsigned long long len = engine_length_ms(), el = engine_elapsed_ms();
    gfx_rect(0, y, SCREEN_W, 2, C_TRACK);
    if (len) {
        int fw = (int)(el * SCREEN_W / len);
        gfx_rect(0, y, fw > SCREEN_W ? SCREEN_W : fw, 2, C_ACCENT);
    }
    if (engine_state() == ENG_PLAYING)
        icon_pause(16, y + 18, 5, C_SECOND);
    else
        icon_play(14, y + 18, 5, C_SECOND);
    char t[32];
    mmss(t, sizeof t, el);
    int tx = text_right(&font_g9, 234, y + 6, t, C_MUTED);
    char title[LIB_PATH];
    track_title(title, sizeof title);
    marquee(MQ_MINI, &font_g9, 30, y + 5, title, C_FG, tx - 36);
    text_at(&font_g7, 30, y + 20, track_artist(), C_DIM, tx - 36);
}

static void draw_list(const char *title, const char *info, int n, int cur, int *tp,
                      void (*get)(int, row_t *), const char *empty)
{
    gfx_clear(C_BG);

    int nrows = rows();
    if (cur >= *tp + nrows)
        *tp = cur - nrows + 1;
    if (cur < *tp)
        *tp = cur;
    if (n == 0)
        text_at(&font_g11, 10, LIST_Y + 14, empty, C_MUTED, 220);
    int scroll = n > nrows;
    int right = SCREEN_W - (scroll ? 6 : 0);
    int off = slide_offset(now_cache);
    static row_t r;
    /* While sliding, a row above or below the page shows in part. */
    for (int k = off < 0 ? 0 : -1; k < nrows + (off < 0 ? 1 : 0); k++) {
        int i = *tp + k;
        if (i < 0 || i >= n)
            continue;
        get(i, &r);
        int y = LIST_Y + k * ROW_H + off;
        int sel = i == cur;
        if (sel) {
            gfx_rect(0, y, right, ROW_H, C_SURFHI);
            gfx_rect(0, y, 3, ROW_H, C_ACCENT);
        }
        gfx_rect(10, y + ROW_H - 1, right - 20, 1, C_HAIR);

        /* Left: folder icon, the playing mark, or the row number. */
        if (r.is_dir) {
            icon_folder(9, y + 17, sel ? C_SECOND : C_DIM);
        } else if (r.playing) {
            if (engine_state() == ENG_PLAYING)
                icon_play(13, y + 22, 5, C_SECOND);
            else
                icon_pause(15, y + 22, 5, C_SECOND);
        } else if (r.number > 0) {
            char num[12];
            snprintf(num, sizeof num, "%d", r.number);
            text_center(&font_g7, 4, 22, y + 17, num, C_DIM);
        }

        /* Right: chevron for folders, codec for files; a star if a favourite. */
        int text_r;
        if (!r.right)
            text_r = text_right(&font_g11, right - 8, y + 14, "›", sel ? C_FG : C_DIM);
        else
            text_r = text_right(&font_g7, right - 8, y + 17, r.right, sel ? C_SECOND : C_DIM);
        uint32_t c1 = r.playing ? C_SECOND : C_FG;
        int ty = r.l2[0] ? y + 6 : y + 15;
        if (sel && !off)
            marquee(MQ_ROW, &font_g11, 30, ty, r.l1, c1, text_r - 36);
        else
            text_at(&font_g11, 30, ty, r.l1, c1, text_r - 36);
        if (r.l2[0])
            text_at(&font_g9, 30, y + 25, r.l2, sel ? C_MUTED : C_DIM, right - 40);
    }
    /* Cover what slid outside the list, then the header and count bar. */
    int list_end = LIST_Y + nrows * ROW_H;
    if (off)
        gfx_rect(0, list_end, SCREEN_W, SCREEN_H - list_end, C_BG);
    draw_header(title);
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_CAVITY);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);
    text_at(&font_g7, 10, HDR_H + 4, info, C_MUTED, 160);
    if (n) {
        char pos[32];
        snprintf(pos, sizeof pos, "%d/%d", cur + 1, n);
        text_right(&font_g7, 230, HDR_H + 4, pos, C_SECOND);
    }
    if (scroll) {
        int track = nrows * ROW_H, th = track * nrows / n;
        if (th < 10)
            th = 10;
        int ty = LIST_Y + (track - th) * *tp / (n - nrows);
        gfx_rect(SCREEN_W - 3, LIST_Y, 3, track, C_SURF);
        gfx_rect(SCREEN_W - 3, ty, 3, th, C_ACCENT);
    }
    if (mini_on())
        draw_mini();
}

static void draw_browse(void)
{
    int nd = 0;
    for (int i = 0; i < nents; i++)
        nd += ents[i].is_dir;
    char info[64];
    if (nd && nents - nd)
        snprintf(info, sizeof info, "%d FOLDERS · %d TRACKS", nd, nents - nd);
    else if (nd)
        snprintf(info, sizeof info, "%d FOLDERS", nd);
    else
        snprintf(info, sizeof info, "%d TRACKS", nents);
    draw_list(strcmp(dir, root) == 0 ? "LIBRARY" : base_name(dir), info, nents, cursor, &top,
              browse_row, "No music in this folder");
}

static void artist_row(int i, row_t *r)
{
    snprintf(r->l1, sizeof r->l1, "%s", cname(art[i].rep));
    if (art[i].sub > 1)
        snprintf(r->l2, sizeof r->l2, "%d albums · %d tracks", art[i].sub, art[i].count);
    else
        snprintf(r->l2, sizeof r->l2, "%d track%s", art[i].count, art[i].count == 1 ? "" : "s");
    r->right = NULL;
    r->is_dir = 0;
    r->playing = 0;
    r->number = i + 1;
}

static void album_row(int i, row_t *r)
{
    const grp_t *g = &alb[i];
    if (g->rep < 0) {
        snprintf(r->l1, sizeof r->l1, "All tracks");
        snprintf(r->l2, sizeof r->l2, "%d track%s", g->count, g->count == 1 ? "" : "s");
    } else {
        snprintf(r->l1, sizeof r->l1, "%s", ix(g->rep)->album);
        if (f_artist[0])
            snprintf(r->l2, sizeof r->l2, "%d track%s", g->count, g->count == 1 ? "" : "s");
        else
            snprintf(r->l2, sizeof r->l2, "%s · %d", g->sub ? "Various artists" : ix(g->rep)->artist,
                     g->count);
    }
    r->right = NULL;
    r->is_dir = 0;
    r->playing = 0;
    r->number = f_artist[0] ? i : i + 1;   /* "All tracks" has no number */
}

static void track_row(int i, row_t *r)
{
    const idx_track_t *t = ix(trk[i]);
    snprintf(r->l1, sizeof r->l1, "%s", t->title);
    /* An album shows each track's artist; all of an artist's tracks show the album. */
    snprintf(r->l2, sizeof r->l2, "%s", f_album[0] ? t->artist : t->album);
    r->right = file_codec(t->path);
    r->is_dir = 0;
    r->playing = is_current(t->path);
    r->number = i + 1;
}

/* Count bar text for the index lists: the count, or how far the scan got. */
static void index_info(char *out, unsigned size, int n, const char *what)
{
    if (!n && index_busy())
        snprintf(out, size, "READING TAGS · %d FILES", index_seen());
    else if (index_busy())
        snprintf(out, size, "%d %s · UPDATING", n, what);
    else
        snprintf(out, size, "%d %s", n, what);
}

static void draw_artists(void)
{
    char info[64];
    index_info(info, sizeof info, nart, nart == 1 ? "ARTIST" : "ARTISTS");
    draw_list("ARTISTS", info, nart, art_cursor, &art_top, artist_row,
              index_busy() ? "Reading the tags…" : "No music on the card");
}

static void draw_albums(void)
{
    char info[64];
    int n = nalb - (f_artist[0] && nalb ? 1 : 0);
    index_info(info, sizeof info, n, n == 1 ? "ALBUM" : "ALBUMS");
    draw_list(f_artist[0] ? f_artist : "ALBUMS", info, nalb, alb_cursor, &alb_top, album_row,
              index_busy() ? "Reading the tags…" : "No albums");
}

static void draw_tracks(void)
{
    char info[64];
    snprintf(info, sizeof info, "%d TRACK%s · HOLD PLAY FOR OPTIONS", ntrk, ntrk == 1 ? "" : "S");
    draw_list(f_album[0] ? f_album : f_artist[0] ? f_artist : "TRACKS", info, ntrk, trk_cursor,
              &trk_top, track_row, "No tracks");
}

static void draw_favs(void)
{
    char info[64];
    snprintf(info, sizeof info, "%d TRACK%s · HOLD PLAY TO REMOVE", nfav, nfav == 1 ? "" : "S");
    draw_list("FAVOURITES", info, nfav, fav_cursor, &fav_top, fav_row,
              "Hold Play on a track to add it");
}

/* ---- Home: a Now Playing card and six tiles ---- */

static const char *repeat_name(void)
{
    return opt_repeat == REP_ONE ? "One" : opt_repeat == REP_ALL ? "All" : "Off";
}

static void draw_status_row(const char *centre, uint32_t centre_c)
{
    char clk[8];
    clock_text(clk, sizeof clk);
    text_at(&font_g9, 10, 6, clk, C_FG, 0);
    if (vol_shown) {
        char v[32];
        volume_text(v, sizeof v);
        text_center(&font_g9, 60, 120, 6, v, C_FG);
    } else {
        text_center(&font_g9, 60, 120, 6, centre, centre_c);
    }
    battery(212, 8);
}

/* What each of the screens 1-10 holds, for the Home cards and groups. */
static char subs[N_TILES][LIB_PATH];

static void home_subs(void)
{
    snprintf(subs[0], sizeof subs[0], "%s", strcmp(dir, root) == 0 ? "Card" : base_name(dir));
    if (nart)
        snprintf(subs[1], sizeof subs[1], "%d artist%s", nart, nart == 1 ? "" : "s");
    else
        snprintf(subs[1], sizeof subs[1], "%s", index_busy() ? "Reading tags…" : "None");
    if (n_albums_all)
        snprintf(subs[2], sizeof subs[2], "%d album%s", n_albums_all, n_albums_all == 1 ? "" : "s");
    else
        snprintf(subs[2], sizeof subs[2], "%s", index_busy() ? "Reading tags…" : "None");
    if (sq_len)
        snprintf(subs[3], sizeof subs[3], "“%s”", sq);
    else
        snprintf(subs[3], sizeof subs[3], "Find a track");
    if (nrecent)
        strip_ext(subs[4], sizeof subs[4], base_name(recent[0]));
    else
        snprintf(subs[4], sizeof subs[4], "None yet");
    if (ntop)
        snprintf(subs[5], sizeof subs[5], "%d track%s", ntop, ntop == 1 ? "" : "s");
    else
        snprintf(subs[5], sizeof subs[5], "None yet");
    snprintf(subs[6], sizeof subs[6], nq ? "%d up next" : "Empty", nq);
    snprintf(subs[7], sizeof subs[7], "%d track%s", nfav, nfav == 1 ? "" : "s");
    if (opt_repeat == REP_OFF)
        snprintf(subs[8], sizeof subs[8], "%s", opt_shuffle ? "Shuffle" : "In order");
    else
        snprintf(subs[8], sizeof subs[8], "%sRepeat %s", opt_shuffle ? "Shuf · " : "",
                 opt_repeat == REP_ONE ? "one" : "all");
    if (batt_pct >= 0)
        snprintf(subs[9], sizeof subs[9], "Light %d · Batt %d%%", opt_bright + 1, batt_pct);
    else
        snprintf(subs[9], sizeof subs[9], "Light %d · %s", opt_bright + 1, timeout_names[opt_timeout]);
}

static void draw_home(void)
{
    gfx_clear(C_BG);
    draw_status_row("TEMPOTEC V1", C_MUTED);

    /* Now Playing card. */
    int hx = 8, hy = 26, hw = 224, hh = 68;
    if (home_cursor == 0) {   /* selected: a sky frame around it */
        gfx_rect(hx - 3, hy - 3, hw + 6, hh + 6, C_SECOND);
        gfx_rect(hx - 1, hy - 1, hw + 2, hh + 2, C_BG);
    }
    gfx_rect(hx, hy, hw, hh, C_CAVITY);
    ribbon(hx, hy, 152, hh, 0.28f, C_ACCENT);
    slash(hx + 156 + 19, hy, 2, hh, 0.28f, C_SECOND);
    eng_state_t st = engine_state();
    if (cur_path[0] && st != ENG_STOPPED) {
        text_at(&font_g7, hx + 10, hy + 8, st == ENG_PLAYING ? "NOW PLAYING" : "PAUSED", C_FG, 0);
        char title[LIB_PATH];
        track_title(title, sizeof title);
        marquee(MQ_HOME, &font_g11b, hx + 10, hy + 22, title, C_FG, 128);
        text_at(&font_g9, hx + 10, hy + 44, track_artist(), C_FG, 120);
        char e[16];
        mmss(e, sizeof e, engine_elapsed_ms());
        text_right(&font_g9, hx + hw - 10, hy + 26, e, C_SECOND);
        text_right(&font_g7, hx + hw - 10, hy + 44, cur_codec, C_MUTED);
    } else if (resume_path[0]) {
        text_at(&font_g7, hx + 10, hy + 8, "RESUME", C_FG, 0);
        char title[LIB_PATH];
        strip_ext(title, sizeof title, base_name(resume_path));
        text_at(&font_g11b, hx + 10, hy + 22, title, C_FG, 128);
        char folder[LIB_PATH];
        snprintf(folder, sizeof folder, "%s", resume_path);
        char *sl = strrchr(folder, '/');
        if (sl)
            *sl = '\0';
        text_at(&font_g9, hx + 10, hy + 44, base_name(folder), C_FG, 120);
        char e[16];
        mmss(e, sizeof e, resume_ms);
        text_right(&font_g9, hx + hw - 10, hy + 26, e, C_SECOND);
    } else {
        text_at(&font_g7, hx + 10, hy + 8, "READY", C_FG, 0);
        text_at(&font_g11b, hx + 10, hy + 22, "Nothing playing", C_FG, 128);
        text_at(&font_g9, hx + 10, hy + 44, "Hold Play: shuffle all", C_FG, 140);
    }

    /* Cards, two columns: Library, Lists, Shuffle all, Settings. */
    static char cs[4][LIB_PATH];
    home_subs();
    if (nart)
        snprintf(cs[0], sizeof cs[0], "%d artist%s", nart, nart == 1 ? "" : "s");
    else
        snprintf(cs[0], sizeof cs[0], "%s", subs[1]);
    snprintf(cs[1], sizeof cs[1], "%d favourite%s", nfav, nfav == 1 ? "" : "s");
    snprintf(cs[2], sizeof cs[2], "All songs");
    snprintf(cs[3], sizeof cs[3], "%s", subs[9]);
    static const char *const labels[4] = {"Library", "Lists", "Shuffle all", "Settings"};
    static const int icons[4] = {0, 3, 5, 7};
    for (int i = 0; i < 4; i++) {
        int th = 40, tw = 110;
        int tx = 8 + (i % 2) * 114, ty = 100 + (i / 2) * 44;
        int sel = i + 1 == home_cursor;
        uint32_t bg = sel ? C_SURFHI : C_SURF;
        gfx_rect(tx, ty, tw, th, bg);
        if (sel) {
            outline(tx, ty, tw, th, C_SECOND);
            gfx_rect(tx, ty, 3, th, C_ACCENT);
        }
        tile_icon(icons[i], tx + tw - 22, ty + 6, sel ? C_SECOND : C_DIM, bg);
        text_at(&font_g11b, tx + 10, ty + 4, labels[i], sel ? C_FG : C_MUTED, tw - 34);
        text_at(&font_g9, tx + 10, ty + 23, cs[i], sel ? C_SECOND : C_DIM, tw - 16);
    }

    /* Card 5 (full-width): Multitool hacker deck (Sub-GHz, NFC, IR, BadUSB, Wi-Fi, HW) */
    {
        int tx = 8, ty = 192, tw = 224, th = 48;
        int sel = home_cursor == HOME_TOOLS;
        uint32_t bg = sel ? C_SURFHI : C_SURF;
        gfx_rect(tx, ty, tw, th, bg);
        if (sel) {
            outline(tx, ty, tw, th, C_HOT);
            gfx_rect(tx, ty, 4, th, C_HOT);
        } else {
            gfx_rect(tx, ty, 3, th, C_ACCENT);
        }
        text_at(&font_g11b, tx + 12, ty + 6, "Multitool", sel ? C_FG : C_MUTED, 130);
        text_right(&font_g7, tx + tw - 10, ty + 10, "RF · NFC · HID", sel ? C_HOT : C_SECOND);
        text_at(&font_g9, tx + 12, ty + 26, "Sub-GHz · IR · Wi-Fi · HW Probe",
                sel ? C_SECOND : C_DIM, tw - 22);
    }
}

/* A group: its screens as rows, with what each holds. */
static void draw_group(void)
{
    static const char *const names[N_TILES + 1] = {"", "Folders", "Artists", "Albums", "Search",
                                                   "Recent", "Top plays", "Favourites", "Queue",
                                                   "Playback", "Settings"};
    const hgroup_t *g = &hgroups[home_group];
    home_subs();
    gfx_clear(C_BG);
    draw_header(g->name);
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_CAVITY);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);
    text_at(&font_g7, 10, HDR_H + 4, "PLAY OPENS", C_MUTED, 220);
    for (int i = 0; i < g->n; i++) {
        int t = g->tiles[i];
        int y = LIST_Y + i * SET_ROW_H;
        int sel = i == grp_cursor;
        if (sel) {
            gfx_rect(0, y, SCREEN_W, SET_ROW_H, C_SURFHI);
            gfx_rect(0, y, 3, SET_ROW_H, C_ACCENT);
        }
        gfx_rect(10, y + SET_ROW_H - 1, SCREEN_W - 20, 1, C_HAIR);
        int vx = text_right(&font_g9, 230, y + 11, subs[t - 1], C_SECOND);
        text_at(&font_g11, 12, y + 9, names[t], C_FG, vx - 20);
    }
    if (mini_on())
        draw_mini();
}

/* ---- settings pages ---- */

static void card_space(char *out, unsigned size)
{
    struct statvfs v;
    if (statvfs(root, &v) != 0) {
        snprintf(out, size, "-");
        return;
    }
    double gb = 1024.0 * 1024.0 * 1024.0;
    snprintf(out, size, "%.1f of %.0f GB free", (double)v.f_bavail * v.f_frsize / gb,
             (double)v.f_blocks * v.f_frsize / gb);
}

static void set_row(int i, const char **label, char *val, unsigned size, int *editable)
{
    *editable = 1;
    if (page == PAGE_PLAYBACK) {
        static const char *const l[] = {"Shuffle", "Repeat", "Sleep timer", "Auto power off",
                                        "ReplayGain", "Resume position"};
        *label = l[i];
        if (i == 0)
            snprintf(val, size, "%s", opt_shuffle ? "On" : "Off");
        else if (i == 1)
            snprintf(val, size, "%s", repeat_name());
        else if (i == 2) {
            if (sleep_until) {
                long left = (sleep_until - now_cache + 59999) / 60000;
                snprintf(val, size, "%ld min left", left < 0 ? 0 : left);
            } else {
                snprintf(val, size, "Off");
            }
        } else if (i == 3)
            snprintf(val, size, "%s", autooff_names[opt_autooff]);
        else if (i == 4)
            snprintf(val, size, "%s", rg_names[opt_rg]);
        else
            snprintf(val, size, "%s", opt_resume ? "On" : "Off");
    } else if (i <= 1) {
        static const char *const l[] = {"Screen timeout", "Brightness"};
        *label = l[i];
        if (i == 0)
            snprintf(val, size, "%s", timeout_names[opt_timeout]);
        else
            snprintf(val, size, "%d of %d", opt_bright + 1, N_BRIGHT);
    } else if (i == 2) {
        *label = "Key lock";
        snprintf(val, size, "%s", opt_lock ? "Screen off" : "Off");
    } else if (i == 3) {
        *label = "USB storage";
        snprintf(val, size, "Connect");
    } else {
        static const char *const l[] = {"Battery", "Card", "Build"};
        *label = l[i - 4];
        *editable = 0;
        switch (i - 4) {
        case 0:
            if (batt_pct >= 0)
                snprintf(val, size, "%d%%%s", batt_pct, batt_charging ? " charging" : "");
            else
                snprintf(val, size, "-");
            break;
        case 1: card_space(val, size); break;
        default: snprintf(val, size, "%s", __DATE__); break;
        }
    }
}

static void draw_settings(void)
{
    gfx_clear(C_BG);
    draw_header(page == PAGE_PLAYBACK ? "PLAYBACK" : "SETTINGS");
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_CAVITY);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);
    text_at(&font_g7, 10, HDR_H + 4, "PLAY CHANGES THE VALUE", C_MUTED, 220);
    int n = set_count();
    for (int i = 0; i < n; i++) {
        const char *label;
        char val[64];
        int editable;
        set_row(i, &label, val, sizeof val, &editable);
        int y = LIST_Y + i * SET_ROW_H;
        int sel = i == set_cursor;
        if (sel) {
            gfx_rect(0, y, SCREEN_W, SET_ROW_H, C_SURFHI);
            gfx_rect(0, y, 3, SET_ROW_H, C_ACCENT);
        }
        gfx_rect(10, y + SET_ROW_H - 1, SCREEN_W - 20, 1, C_HAIR);
        int vx = text_right(&font_g9, 230, y + 11, val, editable ? C_SECOND : C_MUTED);
        text_at(&font_g11, 12, y + 9, label, C_FG, vx - 20);
    }
    if (page == PAGE_PLAYBACK)
        text_at(&font_g7, 12, LIST_Y + n * SET_ROW_H + 10,
                "HOLD NEXT / PREV IN NOW PLAYING TO SEEK", C_DIM, 220);
    if (mini_on())
        draw_mini();
}

/* ---- Now Playing ---- */

/* The track after this one, for the NEXT footer. */
static void next_title(char *out, unsigned size)
{
    char path[LIB_PATH];
    int pos, kind = decide_next(1, path, sizeof path, &pos);
    if (kind != NX_NONE)
        strip_ext(out, size, base_name(path));
    else
        snprintf(out, size, "End of list");
}

static void draw_now(void)
{
    gfx_clear(C_BG);
    eng_state_t st = engine_state();

    /* Header: back hint, state, clock and battery. */
    text_at(&font_g9, 10, 6, "‹ BACK", C_MUTED, 0);
    if (vol_shown) {
        char v[32];
        volume_text(v, sizeof v);
        text_center(&font_g9, 70, 100, 6, v, C_FG);
    } else if (st == ENG_PAUSED) {
        text_center(&font_g9, 70, 100, 6, "PAUSED", C_HOT);
    } else if (st == ENG_STOPPED) {
        text_center(&font_g9, 70, 100, 6, "STOPPED", C_MUTED);
    } else if (sleep_until) {
        char z[24];
        snprintf(z, sizeof z, "SLEEP %ld MIN", (sleep_until - now_cache + 59999) / 60000);
        text_center(&font_g9, 70, 100, 6, z, C_SECOND);
    }
    char clk[8];
    clock_text(clk, sizeof clk);
    text_right(&font_g9, batt_pct >= 0 ? 206 : 230, 6, clk, C_MUTED);
    battery(212, 8);

    /* Stage: a dark cavity with scanlines, a ribbon header with the track
     * number, and the format readout. */
    int sx = 8, sy = 28, sw = 224, sh = 118;
    gfx_rect(sx, sy, sw, sh, C_CAVITY);
    for (int y = sy + 21; y < sy + sh; y += 3)
        gfx_rect(sx, y, sw, 1, C_SCAN);
    gfx_rect(sx, sy, sw, 20, C_SURF);
    ribbon(sx, sy, 74, 20, 0.35f, C_ACCENT);
    slash(sx + 78 + 7, sy, 3, 20, 0.35f, C_SECOND);
    char line[96];
    if (from_queue || pidx < 0)
        snprintf(line, sizeof line, "QUEUE");
    else
        snprintf(line, sizeof line, "%02d/%02d", pidx + 1, nplist);
    text_at(&font_g11b, sx + 8, sy + 2, line, C_FG, 0);
    /* Mode flags: shuffle, repeat, favourite. */
    int fx = sx + 96;
    if (opt_shuffle)
        fx = text_at(&font_g7, fx, sy + 6, "SHUF", C_SECOND, 0) + 6;
    if (opt_repeat != REP_OFF)
        fx = text_at(&font_g7, fx, sy + 6, opt_repeat == REP_ONE ? "REP1" : "REP", C_SECOND, 0) + 6;
    if (cur_path[0] && fav_index(cur_path) >= 0)
        text_at(&font_g7, fx, sy + 6, "FAV", C_HOT, 0);
    unsigned long long len = engine_length_ms(), el = engine_elapsed_ms();
    if (len && cur_size) {
        snprintf(line, sizeof line, "%llu KBPS", cur_size * 8 / len);
        text_right(&font_g7, sx + sw - 8, sy + 6, line, C_MUTED);
    }
    gfx_rect(sx, sy + 20, sw, 1, C_HAIR);

    char khz[16];
    rate_text(khz, sizeof khz);
    snprintf(line, sizeof line, "%s  %s", cur_codec, khz);
    text_center(&font_g11b, sx, sw, sy + 36, line, C_FG);
    text_center(&font_g9, sx, sw, sy + 62, "DUAL CS43131 · HARDWARE VOLUME", C_MUTED);
    char e[32], t[32];
    mmss(e, sizeof e, el);
    if (len) {
        mmss(t, sizeof t, len);
        snprintf(line, sizeof line, "%s / %s", e, t);
    } else {
        snprintf(line, sizeof line, "%s", e);
    }
    text_center(&font_g9, sx, sw, sy + 88, line, C_SECOND);
    outline(sx, sy, sw, sh, C_HAIR);

    /* Title and artist. */
    char title[LIB_PATH];
    track_title(title, sizeof title);
    marquee(MQ_NOW, &font_g11b, 10, 155, title, C_FG, 220);
    text_at(&font_g9, 10, 177, track_artist(), C_MUTED, 220);

    /* Progress with a needle; elapsed left, remaining right. */
    gfx_rect(10, 205, 220, 3, C_TRACK);
    if (len) {
        int fw = (int)(el * 220 / len);
        if (fw > 220)
            fw = 220;
        gfx_rect(10, 205, fw, 3, C_ACCENT);
        int nx = 10 + fw - 1;
        if (nx > 227)
            nx = 227;
        gfx_rect(nx, 202, 3, 9, C_SECOND);
        char rem[32], r[40];
        mmss(rem, sizeof rem, len > el ? len - el : 0);
        snprintf(r, sizeof r, "-%s", rem);
        text_right(&font_g9, 230, 215, r, C_MUTED);
    }
    text_at(&font_g9, 10, 215, e, C_MUTED, 0);

    /* Transport: previous, play/pause in the cobalt box, next. */
    icon_prev(70, 266, C_FG);
    gfx_rect(94, 249, 52, 34, C_ACCENT);
    gfx_rect(94, 249, 52, 2, C_SECOND);
    if (st == ENG_PLAYING)
        icon_pause(120, 267, 6, C_FG);
    else
        icon_play(118, 267, 6, C_FG);
    icon_next(170, 266, C_FG);

    /* Footer: the next track, and the volume. */
    gfx_rect(0, 295, SCREEN_W, 1, C_HAIR);
    volume_text(line, sizeof line);
    int vx = text_right(&font_g9, 230, 303, line, vol_shown ? C_FG : C_MUTED);
    text_at(&font_g7, 10, 305, nq && opt_repeat != REP_ONE ? "QUEUE" : "NEXT", C_SECOND, 0);
    char nt[LIB_PATH];
    next_title(nt, sizeof nt);
    int ntx = nq && opt_repeat != REP_ONE ? 46 : 40;
    text_at(&font_g9, ntx, 303, nt, C_DIM, vx - ntx - 8);
}

/* A track given by path: title over artist when the file is named
 * "Artist - Title", else over its folder. */
static void path_row(const char *path, row_t *r)
{
    lib_entry_t e;
    snprintf(e.name, sizeof e.name, "%s", base_name(path));
    e.is_dir = 0;
    row_text(&e, r->l1, sizeof r->l1, r->l2, sizeof r->l2);
    if (!r->l2[0]) {
        char d[LIB_PATH];
        snprintf(d, sizeof d, "%s", path);
        char *sl = strrchr(d, '/');
        if (sl)
            *sl = '\0';
        snprintf(r->l2, sizeof r->l2, "%s", base_name(d));
    }
    r->is_dir = 0;
    r->right = file_codec(path);
    r->playing = is_current(path);
}

static void recent_row(int i, row_t *r)
{
    path_row(recent[i], r);
    r->number = i + 1;
}

static void top_row(int i, row_t *r)
{
    path_row(top_path(i), r);
    char l2[LIB_PATH];
    int n = plays[top_ids[i]].n;
    snprintf(l2, sizeof l2, "%d play%s · %.400s", n, n == 1 ? "" : "s", r->l2);
    snprintf(r->l2, sizeof r->l2, "%s", l2);
    r->number = i + 1;
}

static void search_row(int i, row_t *r)
{
    const idx_track_t *t = ix(sres[i]);
    snprintf(r->l1, sizeof r->l1, "%s", t->title);
    snprintf(r->l2, sizeof r->l2, "%s · %s", t->artist, t->album);
    r->right = file_codec(t->path);
    r->is_dir = 0;
    r->playing = is_current(t->path);
    r->number = i + 1;
}

static void draw_recent(void)
{
    char info[64];
    snprintf(info, sizeof info, "%d TRACK%s · NEWEST FIRST", nrecent, nrecent == 1 ? "" : "S");
    draw_list("RECENT", info, nrecent, rec_cursor, &rec_top, recent_row,
              "Tracks you play show here");
}

static void draw_top(void)
{
    char info[64];
    snprintf(info, sizeof info, "%d TRACK%s · MOST PLAYS FIRST", ntop, ntop == 1 ? "" : "S");
    draw_list("MOST PLAYED", info, ntop, top_cursor, &top_top, top_row,
              "A track counts after 30 s");
}

/* Search: the text, a strip of letters (Next / Prev turn it, Play types),
 * and the first results. Hold Play, or OK, goes into the results. */
static const char *pick_label(int k, char *buf)
{
    if (k == PICK_DEL)
        return "DEL";
    if (k == PICK_OK)
        return "OK";
    if (pick_chars[k] == ' ')
        return "SPC";
    buf[0] = pick_chars[k];
    buf[1] = '\0';
    return buf;
}

static void draw_search(void)
{
    if (s_focus) {
        char title[SQ_MAX + 8], info[64];
        snprintf(title, sizeof title, "“%s”", sq);
        if (s_total > nsres)
            snprintf(info, sizeof info, "FIRST %d OF %d · BACK TO TYPE", nsres, s_total);
        else
            snprintf(info, sizeof info, "%d FOUND · BACK TO TYPE", nsres);
        draw_list(title, info, nsres, s_cursor, &s_top, search_row, "No matches");
        return;
    }
    gfx_clear(C_BG);
    draw_header("SEARCH");
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_CAVITY);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);
    char info[64];
    if (!sq_len)
        snprintf(info, sizeof info, "%s", index_busy() ? "READING TAGS…" : "PLAY TYPES · HOLD PLAY: RESULTS");
    else if (s_total)
        snprintf(info, sizeof info, "%d FOUND · HOLD PLAY: RESULTS", s_total);
    else
        snprintf(info, sizeof info, "%s", index_busy() ? "NO MATCH YET · READING TAGS" : "NO MATCHES");
    text_at(&font_g7, 10, HDR_H + 4, info, C_MUTED, 220);

    /* The text typed so far, with a caret. */
    int qy = LIST_Y + 6;
    gfx_rect(8, qy, 224, 30, C_CAVITY);
    outline(8, qy, 224, 30, C_HAIR);
    int cx = sq_len ? text_at(&font_g11b, 16, qy + 8, sq, C_FG, 200) + 2 : 16;
    if (!sq_len)
        text_at(&font_g11, 20, qy + 8, "Artist, title, album…", C_DIM, 200);
    gfx_rect(cx, qy + 7, 2, 16, C_SECOND);

    /* The letter strip: the picked one in the middle. */
    int py = qy + 38, cw = 30;
    gfx_rect(0, py, SCREEN_W, 36, C_SURF);
    for (int d = -3; d <= 3; d++) {
        int k = ((s_pick + d) % N_PICK + N_PICK) % N_PICK;
        char buf[2];
        const char *lab = pick_label(k, buf);
        int x = SCREEN_W / 2 - cw / 2 + d * cw;
        if (d == 0) {
            gfx_rect(x, py - 2, cw, 40, C_ACCENT);
            gfx_rect(x, py - 2, cw, 2, C_SECOND);
            text_center(lab[1] ? &font_g9 : &font_g11b, x, cw, py + 11, lab, C_FG);
        } else {
            uint32_t c = d == -1 || d == 1 ? C_MUTED : C_DIM;
            text_center(lab[1] ? &font_g7 : &font_g11, x, cw, py + 11, lab, c);
        }
    }

    /* The first results. */
    int y = py + 44, bottom = SCREEN_H - (mini_on() ? MINI_H : 0);
    if (!sq_len) {
        text_at(&font_g9, 12, y + 4, "Next / Prev: pick a letter", C_DIM, 216);
        text_at(&font_g9, 12, y + 20, "Play: type it · DEL, OK: left of A", C_DIM, 216);
        text_at(&font_g9, 12, y + 36, "Back keeps the text for next time", C_DIM, 216);
    }
    for (int i = 0; i < nsres && y + 34 <= bottom; i++, y += 34) {
        const idx_track_t *t = ix(sres[i]);
        uint32_t c = is_current(t->path) ? C_SECOND : C_FG;
        text_at(&font_g11, 12, y + 2, t->title, c, 216);
        char l2[LIB_PATH];
        snprintf(l2, sizeof l2, "%s · %s", t->artist, t->album);
        text_at(&font_g9, 12, y + 19, l2, C_DIM, 216);
        gfx_rect(10, y + 33, SCREEN_W - 20, 1, C_HAIR);
    }
    if (mini_on())
        draw_mini();
}

/* The big letter while a held key runs through a sorted list. */
static void draw_jump(int letter)
{
    char s[4] = {(char)letter, 0, 0, 0};
    if (letter == 1)
        snprintf(s, sizeof s, "…");
    int w = 72, x = (SCREEN_W - w) / 2, y = LIST_Y + 60;
    gfx_rect(x + 3, y + 3, w, w, C_BG);
    gfx_rect(x, y, w, w, C_SURFHI);
    outline(x, y, w, w, C_SECOND);
    gfx_rect(x, y, w, 3, C_ACCENT);
    int tw = gfx_text_width(&font_g11b, s) * 4;
    gfx_text_scaled(&font_g11b, x + (w - tw) / 2, y + 12 + font_g11b.ascent * 4, s, C_FG, 4);
}

static void queue_row(int i, row_t *r)
{
    lib_entry_t e;
    snprintf(e.name, sizeof e.name, "%s", base_name(uq[i]));
    e.is_dir = 0;
    row_text(&e, r->l1, sizeof r->l1, r->l2, sizeof r->l2);
    if (!r->l2[0]) {
        char d[LIB_PATH];
        snprintf(d, sizeof d, "%s", uq[i]);
        char *sl = strrchr(d, '/');
        if (sl)
            *sl = '\0';
        snprintf(r->l2, sizeof r->l2, "%s", base_name(d));
    }
    r->is_dir = 0;
    r->right = file_codec(uq[i]);
    r->playing = 0;
    r->number = i + 1;
}

static void draw_queue(void)
{
    char info[64];
    snprintf(info, sizeof info, "%d UP NEXT \u00b7 HOLD PLAY FOR OPTIONS", nq);
    draw_list("QUEUE", info, nq, q_cursor, &q_top, queue_row,
              "Empty. Hold Play on a track");
}

/* The Play-hold menu: a card over the screen. */
static void draw_menu(void)
{
    int w = 208, ih = 28, h = 30 + menu_n * ih + 6;
    int x = (SCREEN_W - w) / 2, y = (SCREEN_H - h) / 2;
    gfx_rect(x + 3, y + 3, w, h, C_BG);              /* shadow */
    gfx_rect(x, y, w, h, C_SURF);
    ribbon(x, y, 150, 24, 0.35f, C_ACCENT);
    slash(x + 154 + 8, y, 3, 24, 0.35f, C_SECOND);
    char name[LIB_PATH], title[LIB_PATH + 16];
    if (menu_group)
        snprintf(name, sizeof name, "%s", menu_path);   /* an artist or album name */
    else
        strip_ext(name, sizeof name, base_name(menu_path));
    snprintf(title, sizeof title, menu_confirm ? "Delete %s?" : "%s", name);
    text_at(&font_g9, x + 8, y + 6, title, C_FG, 132);
    outline(x, y, w, h, C_HAIR);
    for (int i = 0; i < menu_n; i++) {
        int ry = y + 30 + i * ih;
        int sel = i == menu_cursor;
        if (sel) {
            gfx_rect(x + 4, ry, w - 8, ih - 2, C_SURFHI);
            gfx_rect(x + 4, ry, 3, ih - 2, C_ACCENT);
        }
        text_at(&font_g11, x + 14, ry + 5, menu_label(menu_items[i]), sel ? C_FG : C_MUTED, w - 24);
    }
}

/* Start screen, shown while the card is read. */
void ui_splash(const char *status)
{
    gfx_clear(C_BG);
    for (int y = 0; y < SCREEN_H; y += 3)
        gfx_rect(0, y, SCREEN_W, 1, C_CAVITY);
    text_at(&font_g9, 18, 62, "TEMPOTEC", C_MUTED, 0);
    ribbon(0, 84, 196, 96, 0.3f, C_ACCENT);
    slash(204 + 29, 84, 4, 96, 0.3f, C_SECOND);
    slash(214 + 29, 84, 2, 96, 0.3f, C_HAIR);
    /* "V1" in Galmuri Bold, each pixel 6x6. */
    gfx_text_scaled(&font_g11b, 18, 84 + 12 + font_g11b.ascent * 6 - 8, "V1", C_FG, 6);
    text_at(&font_g7, 120, 160, "RELOAD", C_FG, 0);
    text_at(&font_g9, 18, 194, "Standalone player", C_FG, 0);
    text_at(&font_g7, 18, 212, "FLAC \u00b7 MP3 \u00b7 DUAL CS43131", C_DIM, 0);
    gfx_rect(18, 286, 204, 2, C_TRACK);
    gfx_rect(18, 286, 68, 2, C_ACCENT);
    text_at(&font_g9, 18, 294, status, C_MUTED, 204);
}

/* A short message over the bottom of any screen. */
static void draw_toast(void)
{
    int w = gfx_text_width(&font_g9, toast) + 24;
    if (w > 224)
        w = 224;
    int x = (SCREEN_W - w) / 2, y = 236;
    gfx_rect(x, y, w, 26, C_SURFHI);
    gfx_rect(x, y, w, 2, C_SECOND);
    outline(x, y, w, 26, C_HAIR);
    text_center(&font_g9, x + 4, w - 8, y + 8, toast, C_FG);
}

static void draw_usb(void)
{
    gfx_clear(C_BG);
    draw_header("USB STORAGE");
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_CAVITY);
    int y = LIST_Y + 40;
    text_center(&font_g11b, 0, SCREEN_W, y, usb_state == USB_ON ? "The card is on the computer"
                                                                 : "One moment", C_FG);
    text_center(&font_g9, 0, SCREEN_W, y + 28, usb_msg, C_SECOND);
    if (usb_state == USB_ON) {
        text_center(&font_g7, 0, SCREEN_W, y + 70, "THE PLAYER COMES BACK BY ITSELF", C_MUTED);
        text_center(&font_g7, 0, SCREEN_W, y + 84, "BACK: END NOW (TWICE IF NOT EJECTED)", C_DIM);
    }
}

static void draw_poweroff(void)
{
    gfx_clear(C_BG);
    text_center(&font_g11b, 0, SCREEN_W, SCREEN_H / 2 - 8, "Powering off", C_FG);
}

void ui_draw(void)
{
    if (!screen_on)
        return;
    marq_moving = 0;
    marq_wake = 0;
    switch (mode) {
    case MODE_HOME: draw_home(); break;
    case MODE_GROUP: draw_group(); break;
    case MODE_BROWSE: draw_browse(); break;
    case MODE_NOW: draw_now(); break;
    case MODE_FAVS: draw_favs(); break;
    case MODE_QUEUE: draw_queue(); break;
    case MODE_ARTISTS: draw_artists(); break;
    case MODE_ALBUMS: draw_albums(); break;
    case MODE_TRACKS: draw_tracks(); break;
    case MODE_SEARCH: draw_search(); break;
    case MODE_RECENT: draw_recent(); break;
    case MODE_TOP: draw_top(); break;
    case MODE_USB: draw_usb(); break;
    case MODE_TOOLS: tools_draw(); break;
    default: draw_settings(); break;
    }
    int letter = jump_until_ms && now_cache < jump_until_ms ? jump_letter() : 0;
    if (letter && !menu_on)
        draw_jump(letter);
    if (menu_on)
        draw_menu();
    if (toast[0])
        draw_toast();
    if (powering_off)
        draw_poweroff();
    drawn_sec = (long)(engine_elapsed_ms() / 1000);
    drawn_state = (int)engine_state();
    drawn_vol = engine_volume();
    drawn_idx = pidx;
    drawn_min = (long)(time(NULL) / 60);
    drawn_at = now_cache;
    dirty = 0;
}
