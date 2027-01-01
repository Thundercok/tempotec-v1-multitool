#include "ui.h"
#include "proc.h"

#include <math.h>
#include <ctype.h>
#include <pthread.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "backlight.h"
#include "cover.h"
#include "engine.h"
#include "feed.h"
#include "autoeq.h"
#include "crossfeed.h"
#include "dyneq.h"
#include "loudness.h"
#include "eq.h"
#include "fold.h"
#include "gfx.h"
#include "icons.h"
#include "index.h"
#include "jpeg.h"
#include "png.h"
#include "cast.h"
#include "library.h"
#include "fileops.h"
#include "lyrics.h"
#include "playlist.h"
#include "plays.h"
#include "ratings.h"
#include "settings.h"
#include "tags.h"
#include "ui_theme.h"
#include "usb_inspector.h"
#include "prof_ui.h"
#include "tag_ui.h"
#include "ui_parts.h"
#include "deck_ui.h"
#include "snoop_ui.h"
#include "netaddr.h"
#include "rewind.h"
#include "room_ui.h"
#include "safe.h"
#include "passkey.h"
#include "guest.h"
#include "lab_ui.h"
#include "air_ui.h"
#include "usbdac.h"
#include "usbkey.h"
#include "vis.h"
#include "wifi_ui.h"
#include <dirent.h>
#include "audio.h"
#include "bookmark.h"
#include "cue.h"
#include "modem.h"
#include "netdiag.h"
#include "sysinfo.h"
#include "diag.h"
#include "serial_ui.h"
#include "btdac.h"
#include "battlog.h"
#include "bthp.h"
#include "ducky.h"
#include "hidkbd.h"
#include "smartpl.h"
#include "toolbox.h"
#include "usbplug.h"
#include "musicsync.h"
#include <fcntl.h>

#define SCREEN_W 240
#define SCREEN_H 320

/* Screens: Home (tiles), the library, Now Playing, Favourites, the queue,
 * Artists / Albums / their tracks, Search, Recent, Most played, the
 * settings pages, Wi-Fi, USB DAC, and pocket hardware tools. */
typedef enum { MODE_HOME, MODE_BROWSE, MODE_NOW, MODE_FAVS, MODE_SETTINGS, MODE_QUEUE,
               MODE_ARTISTS, MODE_ALBUMS, MODE_TRACKS, MODE_SEARCH, MODE_RECENT,
               MODE_TOP, MODE_USB, MODE_GROUP, MODE_WIFI, MODE_DAC, MODE_GENRES,
               MODE_PLAYLISTS, MODE_PLTRACKS, MODE_MODEM, MODE_IR,
               MODE_SIGGEN, MODE_VAULT, MODE_HEX, MODE_CUE,
               MODE_NETDIAG, MODE_ISO, MODE_SERIAL, MODE_SMART, MODE_BTDAC, MODE_DUCKY,
               MODE_SYSINFO, MODE_STORAGE, MODE_BTHP, MODE_BATTERY, MODE_TAGS,
               MODE_PROF, MODE_THROW, MODE_WAKE, MODE_SCRIPTS, MODE_RECOVER, MODE_PASSKEY, MODE_LAB, MODE_AIR, MODE_SNOOP } mode_t_;
#define TOOL_Y 132   /* the rows of a tool with a panel above them */
#define TOOL_ROWS 5

/* The settings that need a page of their own; the others are rows of the
 * lists behind Home (hgroups[]). */
typedef enum { PAGE_BUTTONS, PAGE_EQ, PAGE_AUTOEQ } page_t;

#define HDR_H 36     /* the title block and its line */
#define BAR_H 20     /* count bar under header */
#define LIST_Y (HDR_H + BAR_H)
#define ROW_H PART_ROW2   /* two-line rows: six on a page, five over the mini bar */
#define ROW_1 PART_LINE1  /* where its name begins, 17 high */
#define ROW_2 PART_LINE2  /* and its second line, 14 high */
#define MINI_H 36    /* mini Now Playing bar at the bottom of lists */
#define ROW1_H PART_ROW1    /* one-line rows, the same on every screen */
#define HELP_H 26    /* the help bar at the bottom of every screen */
#define HELP_Y (SCREEN_H - HELP_H)
#define QUICK_H 224  /* the quick panel */
#define VOL_SHOW_MS 1500
#define TOAST_MS 1600
#define BATT_POLL_MS 30000
#define PL_SAVE_MS 2000     /* a new play list is written this long after it began */
#define POS_SAVE_MS 30000   /* how often the resume position is written */
#define SKIP_WAIT_MS 420    /* Next/Prev in Now Playing: a hold seeks instead */
#define FAV_MAX 256
#define Q_MAX 512
#define N_TILES 58  /* numbers of the screens in the groups (open_tile): 1-58, some unused */
#define N_HOME 5    /* Home: Now Playing (0), 2x2 cards (1-4), Tools card (5) */

#define N_KEYS 5    /* the keys whose job can be changed */

/* Every setting, once. Saved values keep the names and numbers they had.
 * Speed, order (shuffle and repeat) and the sleep timer are in the quick
 * panel, not here. */
typedef enum { R_CHAIN, R_RESUME, R_FADE, R_SLEEPEND, R_PLAYIDLE,
               R_MAXVOL, R_BOOTVOL, R_BALANCE, R_RG, R_XFEED,
               R_TIMEOUT, R_BRIGHT,
               R_LOCK, R_KEY, R_KEYRESET = R_KEY + N_KEYS,
               R_DEVNAME, R_ACCENT, R_AALIST, R_USBRO, R_AUTOOFF, R_WIFISAVE,
               R_CROSSFADE, R_READABLE, R_COMPACT, R_DYNEQ, R_LOUDNESS } setrow_t;

/* Home cards 1-5, in this order, open a page of cards (a group): screens and
 * settings. Each has one place. An item is a screen's number (open_tile)
 * or a setting, SET(row). */
#define SET_BASE 100
#define SET(r) (SET_BASE + (r))
#define GRP_ITEMS 28
typedef struct { const char *name; int n; int items[GRP_ITEMS]; } hgroup_t;
enum { GRP_MUSIC, GRP_SOUND, GRP_CONNECT, GRP_SETTINGS, GRP_TOOLS,
       GRP_LISTS, GRP_LOGINS, GRP_AROUND, GRP_COMPUTER, GRP_PROGRAMS, GRP_SIGNALS, GRP_PINS, N_GRP };
/* The groups behind another one: which, and the row that opens them. */
static const struct { int in, item; } grp_from[N_GRP] = {
    [GRP_LISTS] = {GRP_MUSIC, 42}, [GRP_LOGINS] = {GRP_TOOLS, 51}, [GRP_AROUND] = {GRP_TOOLS, 52},
    [GRP_COMPUTER] = {GRP_TOOLS, 53}, [GRP_PROGRAMS] = {GRP_TOOLS, 54}, [GRP_SIGNALS] = {GRP_TOOLS, 55},
    [GRP_PINS] = {GRP_SETTINGS, 58}};
/* In items, below 0: the heading over what follows. */
enum { HD_BROWSE = -1, HD_PLAY = -2, HD_AIR = -3, HD_USB = -4, HD_SCREEN = -5, HD_POWER = -6, HD_LISTEN = -7,
       HD_TONE = -8, HD_LOUD = -9 };
static const char *const grp_heads[] = {
    "", "LOOK FOR IT", "PLAY IT", "WITHOUT A CABLE", "OVER THE CABLE", "SCREEN AND KEYS", "POWER",
    "MUSIC AND NAMES", "HOW IT SOUNDS", "HOW LOUD"};
static hgroup_t hgroups[N_GRP] = {
    {"MUSIC", 11,
     {HD_BROWSE, 1, 2, 3, 14, 15, 4, HD_PLAY,             /* Folders, Artists, Albums, Genres, Playlists, Search */
      28, 8, 42}},                                         /* Shuffle all, Favourites, Lists */
    {"SOUND", 12,
     {HD_TONE, 36, SET(R_DYNEQ), SET(R_LOUDNESS), SET(R_XFEED), SET(R_BALANCE), SET(R_FADE), SET(R_CROSSFADE),
      HD_LOUD, SET(R_RG), SET(R_MAXVOL), SET(R_BOOTVOL)}},
    {"CONNECT", 9,
     {HD_AIR, 38, 34, 43, 30,                              /* Wi-Fi, Headphones, Throw to TV, BT DAC */
      HD_USB, 11, 12, SET(R_USBRO)}},                      /* USB DAC, USB storage */
    {"SETTINGS", 20,
     {58, HD_SCREEN, SET(R_TIMEOUT), SET(R_BRIGHT), SET(R_ACCENT), 40,                  /* 40: Buttons */
      HD_POWER, 39, SET(R_WIFISAVE), SET(R_AUTOOFF), SET(R_PLAYIDLE), SET(R_SLEEPEND), HD_LISTEN,  /* 39: Battery */
      SET(R_RESUME), SET(R_CHAIN), SET(R_AALIST), SET(R_DEVNAME), 32, SET(R_READABLE), SET(R_COMPACT)}},
    {"DECK", 5,
     {51, 52, 53, 54, 55}},                                /* the five groups at the end */
    {"LISTS", 5,
     {25, 26, 5, 6, 57}},                                  /* New songs, Unplayed, History, Most played, Rated songs */
    {"LOGINS", 2,
     {19, 47}},                                            /* 2FA Vault, Passkey */
    {"AROUND YOU", 4,
     {41, 50, 37, 21}},                                    /* Profiler, Wi-Fi sound, Tag Watch, Net Diag */
    {"COMPUTER", 5,
     {56, 44, 22, 46, 24}},                                /* Snoop log, Wake a PC, Rescue ISO, Recover files, USB Serial */
    {"PROGRAMS", 3,
     {45, 49, 48}},                                        /* Scripts, Live lab, Doom */
    {"SIGNALS", 3,
     {17, 18, 16}},                                        /* IR Blaster, Signal Gen, Modem */
    {"PINNED", 0, {0}},
};
/* Each item's picture (icons.c); what it is or does, under its name when it is
 * marked. */
static const struct { int item; const char *icon, *about; } item_about[] = {
    {1, "folder", "The card, folder by folder"},
    {2, "person", "Every artist, A to Z"},
    {3, "disc", "Every album, A to Z"},
    {14, "shapes", "Music by its kind"},
    {4, "search", "Find a song by a few letters"},
    {8, "heart", "The songs you marked"},
    {15, "playlist", "M3U files on the card"},
    {28, "shuffle", "Plays all songs, mixed, now"},
    {42, "rows", "New, unplayed, played, most played"},
    {25, "plus", "Last put on the card"},
    {5, "clock", "What you played last"},
    {6, "star", "What you play the most"},
    {26, "empty", "Never played, mixed"},
    {36, "sliders", "Bass, treble and five bands"},
    {SET(R_XFEED), "cross", "Headphones sound like speakers"},
    {SET(R_DYNEQ), "sliders", "Tame loud bass, presence and treble"},
    {SET(R_LOUDNESS), "level", "Tone compensation at low volume"},
    {SET(R_BALANCE), "balance", "Louder left, or louder right"},
    {SET(R_RG), "level", "All songs equally loud"},
    {SET(R_FADE), "fade", "Soft start and stop"},
    {SET(R_MAXVOL), "cap", "The keys go no louder"},
    {SET(R_BOOTVOL), "power", "How loud after switching on"},
    {38, "wifi", "Join a network"},
    {SET(R_WIFISAVE), "zz", "Wi-Fi rests when not used"},
    {34, "phones", "Play to Bluetooth headphones"},
    {30, "btdac", "The phone plays, the V1 sounds"},
    {12, "usb", "Copy music from a computer"},
    {SET(R_USBRO), "lock", "What the computer may do"},
    {11, "dac", "Sound card for a computer"},
    {43, "tv", "A TV or speaker on the Wi-Fi plays"},
    {44, "wake", "Turns on a sleeping computer"},
    {45, "serial2", "Runs here, or types on a computer"},
    {46, "undo", "Deleted files back from a USB stick"},
    {47, "shield", "Your security key for websites"},
    {48, "skull", "Shareware, episode 1"},
    {49, "flask", "Save code on the Mac, it runs here"},
    {50, "ear", "Hear who talks on the Wi-Fi"},
    {57, "heart", "Songs you rated, highest first"},
    {58, "screen", "Your pinned settings; hold Play to edit pins"},
    {SET(R_COMPACT), "screen", "Fit more songs in music lists"},
    {SET(R_CROSSFADE), "fade", "Blend songs between folders"},
    {SET(R_READABLE), "screen", "Larger list names and stronger contrast"},
    {SET(R_TIMEOUT), "screen", "Goes dark without a key"},
    {SET(R_BRIGHT), "sun", "Light of the screen"},
    {SET(R_ACCENT), "style", "Colours of the screen"},
    {40, "buttons", "What each key does"},
    {39, "battery", "How long it lasts, and why"},
    {SET(R_AUTOOFF), "pause", "When nothing plays, no key"},
    {SET(R_PLAYIDLE), "hourglass", "When you forgot it playing"},
    {SET(R_SLEEPEND), "moon", "When the sleep timer ends"},
    {SET(R_CHAIN), "next", "Then plays the next folder"},
    {SET(R_RESUME), "resume", "Goes on where you stopped"},
    {SET(R_AALIST), "person", "Which name artists shows"},
    {SET(R_DEVNAME), "name", "The name others see"},
    {41, "radar", "Bluetooth and Wi-Fi around you"},
    {37, "tag", "Warns if a tag follows you"},
    {21, "net", "Who answers on the network"},
    {17, "remote", "Remote control for a TV"},
    {16, "modem", "Sends text as sound"},
    {18, "wave", "Tones to test with"},
    {24, "serial", "Console of a board, by cable"},
    {31, "keyboard", "Types a script on a computer"},      /* behind Scripts */
    {22, "cdrom", "Starts a computer from an ISO"},
    {19, "key", "Logs you in, over the cable"},
    {32, "info", "What happened, the card, programs"},
    {51, "lock", "Codes and keys to log in with"},
    {52, "bars", "Who and what is near, on the air"},
    {53, "screen", "Watch, wake or rescue one, by cable"},
    {54, "deck", "Scripts, your own code, Doom"},
    {55, "speaker", "Infrared, tones, text as sound"},
    {56, "eye", "Was the sleeping Mac woken?"},
};
/* The names of the screens, by number (hgroups[], open_tile). */
static const char *const tile_names[N_TILES + 1] = {
    [1] = "Folders", [2] = "Artists", [3] = "Albums", [4] = "Search", [5] = "History",
    [6] = "Most played", [7] = "Queue", [8] = "Favourites", [11] = "USB DAC", [12] = "USB storage",
    [14] = "Genres", [15] = "Playlists", [16] = "Modem", [17] = "IR Blaster", [18] = "Signal Gen",
    [19] = "2FA Vault", [21] = "Net Diag", [22] = "Rescue ISO",
    [24] = "USB Serial", [25] = "New songs", [26] = "Unplayed",
    [28] = "Shuffle all", [30] = "BT DAC",
    [31] = "Ducky Script", [32] = "This V1", [34] = "Headphones",
    [36] = "Equalizer", [37] = "Tag Watch", [38] = "Wi-Fi", [39] = "Battery", [40] = "Buttons", [41] = "Profiler", [42] = "Lists",
    [43] = "Throw to TV", [44] = "Wake a PC",
    [45] = "Scripts", [46] = "Recover files", [47] = "Passkey", [48] = "Doom", [49] = "Live lab", [50] = "Wi-Fi sound",
    [51] = "Logins", [52] = "Around you", [53] = "Computer", [54] = "Programs", [55] = "Signals",
    [56] = "Snoop log", [57] = "Rated songs", [58] = "Pinned settings",
};
static int home_group = -1;           /* the group open (or left for a screen), -1 none */
static int grp_cursor;
static int list_bottom(void);
static void mmss(char *out, unsigned size, unsigned long long ms);
static int grp_top;                   /* the first row that shows */
static int grp_was[N_GRP];            /* the card each group was left on */
static mode_t_ wifi_back = MODE_HOME;
static v1_bookmark_store_t bm_store;
static int bm_dirty;
static int opt_speed = 100;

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
static int pl_dirty;                 /* the list or its order changed since it was kept */
static long pl_save_at;              /* and is written then, not while a screen comes in */
static int list_left = -1;           /* as kept: the place in the list while a queued song plays */
static int pl_wait;                  /* the kept list needs the index, which is still being read */

/* The play queue: tracks to play before the list goes on. "Play next"
 * puts one at the front, "Add to queue" at the end. */
static char uq[Q_MAX][LIB_PATH];
static int nq, q_cursor, q_top;
static int q_edit;                   /* move an added song within the queue */
static int from_queue;               /* the loaded track came from the queue */
static int q_dirty;                  /* changed since it was last saved */
static mode_t_ q_back = MODE_HOME;   /* where Back leaves the queue to */
enum { NX_NONE, NX_SAME, NX_QUEUE, NX_LIST, NX_FOLDER };
static int next_kind;                /* what the engine will move to next */
static char next_ui_path[LIB_PATH];

/* Play hold opens a small menu of what can be done with the entry. */
typedef enum { M_PLAY_NEXT, M_ADD_QUEUE, M_FAV, M_ADD_FOLDER, M_SHOW_QUEUE,
               M_PLAY_NOW, M_MOVE_TOP, M_REMOVE, M_CLEAR, M_ADD_ALL,
               M_SHUFFLE, M_DELETE, M_DEL_YES, M_DEL_NO,
               M_NET_WHERE, M_NET_PORT, M_NET_SAVE, M_ISO_LOOK, M_SER_SPEED, M_SER_HOLD,
               M_V_QR, M_V_SAFE, M_V_ADD, M_V_ERASE, M_V_ERASE_YES, M_PK_DEL, M_PK_DEL_YES,
               M_RATE, M_RATE_0, M_RATE_1, M_RATE_2, M_RATE_3, M_RATE_4, M_RATE_5, M_REORDER,
               M_CLEAR_YES } mitem_t;
static int menu_on, menu_cursor, menu_n, menu_index;
static int menu_confirm;             /* the menu asks "delete?" */
static mode_t_ menu_mode;            /* the screen the menu opened on */
static mitem_t menu_items[8];
static char menu_path[LIB_PATH];

static char favs[FAV_MAX][LIB_PATH];
static int nfav, fav_cursor, fav_top;

static mode_t_ mode = MODE_BROWSE;
static mode_t_ now_back = MODE_BROWSE;   /* where Back leaves Now Playing to */
static mode_t_ trk_back = MODE_ALBUMS;   /* and a list of tracks */
static mode_t_ song_list = MODE_BROWSE;  /* the list a song was last started from; MODE_BROWSE: its folder */
static page_t page;
static int home_cursor, set_cursor, set_top;
static int dirty = 1;
static int screen_on = 1;           /* 0: backlight off, nothing is drawn */
static long last_key_ms;            /* time of the last key */
static long now_cache;              /* last ui_tick time */
static long vol_until_ms;           /* show the volume until then */
static int vol_shown;
static int batt_pct = -1, batt_charging, batt_override;   /* -1: no battery info */
static battlog_t batt_log;            /* use since the cable came out */
static long power_from, power_next;   /* power_tick(): first and next look */
static int opt_wifisave = 1;          /* the Wi-Fi radio sleeps while unused on battery */
static int wifi_boot, wifi_asleep;    /* to be started yet; put to sleep by us */
static long wifi_used_ms;
static long batt_next_ms;
static int key_repeats;             /* of the action being handled */
static long jump_until_ms;
#define SEEK_SHOW_MS 900
static long seek_until_ms;              /* held Next / Prev: the time shows large */
static long long seek_from_ms;          /* where the hold began */
static int now_shift;                   /* how far off the name stood when last drawn */
static int now_dir;                     /* a song followed another: 1 the next, -1 the one before */
#define JUMP_SHOW_MS 700
#define LETTER_REPEATS 20   /* a key held this long jumps a letter at a time */

/* Scrolling titles: text too wide for its box waits, then scrolls left
 * and comes round again, a few times per title. */
#define MARQ_WAIT_MS 1200
#define MARQ_PX_S 32
#define MARQ_GAP 36
#define MARQ_LOOPS 3
#define SPEC_FRAME_MS 50   /* the bars move 20 times a second: about 9 ms of work each time */
#define SPEC_BANDS VIS_BANDS
#define SPEC_FLOOR_DB10 (-720) /* bottom of the bars, tenths of dBFS */
#define SPEC_FALL_DB_S 24  /* bars fall this fast; they rise at once */
#define SPEC_HOLD_MS 500   /* peak caps wait this long, then fall at half speed */
#define MET_FLOOR_DB10 (-480) /* left end of the meters */
#define MET_FALL_DB_S 20
#define MET_HOLD_MS 1500   /* peak hold and OVER */
enum { MQ_ROW, MQ_NOW, MQ_HOME, MQ_MINI, MQ_N };
static struct { char key[LIB_PATH]; long since; } marq[MQ_N];
static int marq_moving;              /* a title moved in the last draw */
static long marq_wake;               /* a title starts moving then (0: none) */
static long drawn_at;                /* now_cache of the last draw */
static int spec_cur[SPEC_BANDS];     /* 0..100 band levels as drawn */
static int spec_peak[SPEC_BANDS];    /* 0..100 peak caps */
static long spec_peak_at[SPEC_BANDS];
static long spec_at;                 /* now_cache of the last step */
static int16_t spec_buf[VIS_N];      /* the ring's copy, for the FFT */
/* Meters, tenths of dBFS: RMS and peak hold as drawn, per channel. */
static int met_rms[2] = {-1000, -1000}, met_hold[2] = {-1000, -1000};
static long met_hold_at[2], met_over_until[2];

/* Lists slide by one row when they scroll by one. */
#define SLIDE_MS 130
static int slide_from;               /* pixels the rows start off by */
static long slide_at;
static char toast[64];
static long toast_until;
static long flip_at;                   /* a setting was just turned */
static int quick_on;                 /* the quick panel is open over Now Playing */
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
static long sleep_until;            /* 0: no timed sleep timer */
static int sleep_mode_val;          /* 0=Off, 15, 30, 60, -1=End of Track */
static int sleep_fade_active;       /* 1 while ramping volume down in final 15 s */
static int sleep_base_vol = -1;     /* volume saved before sleep fade-out */
#define SLEEP_FADE_MS 15000L
/* When the sleep timer ends: pause, or pause and power off after the same
 * 30 s warning as auto power off (any key cancels; even on the charger, since
 * the timer was set by hand). */
static int opt_sleepoff = 1;
static long sleep_ended;            /* when the timer ended; 0: no count-down */

/* USB-Serial (CDC-ACM) Pocket Console state */
static v1_serial_console_t ser_con;
static btdac_t bt_dac;
static int bt_inited;
static bthp_t hp;                   /* Bluetooth headphones */
static int ser_inited;

/* Smart Dynamic Playlists state */
static smart_pl_kind_t smart_kind = SMART_RECENT_ADDED;
#define SMART_NEW 100                /* New songs: the newest */
static int smart_ids[LIB_MAX];
static int smart_n;
static int smart_cursor, smart_top;

/* Next folder: at the end of a folder's files (repeat off), go on to the
 * next folder with music, in Files order, depth first. */
static int opt_chain;
static lib_entry_t chain_ents[LIB_MAX];
static char chain_from[LIB_PATH];   /* the folder the cached answer is for */
static int chain_ok;
static char chain_dir[LIB_PATH], chain_first[LIB_NAME];
#define CHAIN_MAX_SCANS 256

/* Max volume: a cap below VOL_MAX, in 6 dB steps (2 volume steps). */
static int opt_maxvol;
static const char *const maxvol_names[] = {"Off", "-6 dB", "-12 dB", "-18 dB", "-24 dB"};
#define N_MAXVOL 5
#define AB_MIN_MS 1000

/* Fade on play, pause, resume and a skip (a skip fades out 0.3 s at most). */
static int opt_crossfade;                  /* seconds; zero keeps gapless playback */
static const char *const crossfade_names[] = {"Off", "1 s", "2 s", "3 s"};
#define N_CROSSFADE 4
static int opt_readable;                   /* bit 0: larger lists, bit 1: contrast */
static int opt_compact, pin_mask;
static int scroll_pending;
static void scroll_restore_current(void);
static const char *const readable_names[] = {"Standard", "Larger lists", "High contrast", "Both"};
#define N_READABLE 4
static int opt_fade;
static const char *const fade_names[] = {"Off", "0.3 s", "0.6 s", "1 s", "2 s"};
static const int fade_ms_of[] = {0, 300, 600, 1000, 2000};
#define N_FADE 5

/* Now Playing shows the lyrics (an .lrc beside the track, or the tags) in
 * place of the spectrum. */
/* What the Now Playing stage shows. */
enum { VIEW_SPECTRUM, VIEW_LYRICS, VIEW_COVER, VIEW_WAVE, VIEW_FOCUS, N_VIEWS };
static int opt_view;
#define COVER_BOX 104                /* fits the ink panel under its top row */
static char cov_dir[LIB_PATH];      /* folder whose cover was asked for */
static int cov_wait;                 /* asked, no answer yet */
static lyrics_t lyr;
static char lyr_for[LIB_PATH];       /* the track lyr was read for */
static int drawn_lyr = -2;           /* the lyric line last drawn */

/* A setting with more than two values is changed in place: Play on it, then
 * Next and Prev; Play or Back keeps it. 0, or its row + 1. */
static int row_edit;

/* Equalizer (Sound > Equalizer). eq_cfg is what plays; eq_custom keeps
 * the owner's own bands while presets are tried, so the Preset row can come
 * back to them. Changes reach the engine at once and are saved when an edit
 * ends. */
static eq_params_t eq_cfg, eq_custom;
static int eq_has_custom;
static int eq_edit;       /* 0, or the EQ row being edited (preamp, a band) */
static int eq_field;      /* band edit: EQF_* */
static int eq_warn;       /* eq_boosts(): a full-scale track may clip */
enum { EQF_GAIN, EQF_FREQ, EQF_Q, EQF_TYPE, N_EQF };
static const char *const eq_field_names[N_EQF] = {"gain", "freq", "Q", "type"};
static const char *const eq_type_names[EQ_N_TYPES] = {"Peak", "Low shelf", "High shelf"};
static const char *const eq_type_short[EQ_N_TYPES] = {"Peak", "Low", "High"};
#define EQ_ROW_ON 0
#define EQ_ROW_PRESET 1
#define EQ_ROW_AUTOEQ 2
#define EQ_ROW_PREAMP 3
#define EQ_ROW_BAND 4
#define N_EQ_ROWS (EQ_ROW_BAND + EQ_BANDS)

/* AutoEQ (Equalizer > AutoEQ): ParametricEQ.txt files in EQ/ on the card,
 * fitted onto the five bands. aeq_cur is the last one loaded, kept in the
 * "autoeq" setting; the row shows its name while the bands are still its. */
static char aeq_files[AEQ_FILES][LIB_PATH];
static int aeq_n;
static char aeq_cur_name[LIB_NAME];
static eq_params_t aeq_cur;
static int aeq_has_cur;
static int aeq_looked;              /* aeq_files is what is on the card */

/* Crossfeed level (Sound > Crossfeed), XF_LEVELS values, Off by default. */
static int opt_xfeed;
static const char *const xfeed_names[XF_LEVELS] = {"Off", "Low", "Medium", "High"};
static int opt_dyneq;
static const char *const dyneq_names[DYNEQ_MODES] = {"Off", "Gentle", "Medium"};
static int opt_loudness;
static const char *const loudness_names[LOUDNESS_MODES] = {"Off", "Gentle", "Standard"};

/* Volume at power on: 0 keeps the last one, else a fixed volume step. */
static int opt_bootvol;
static const char *const bootvol_names[] = {"Last used", "-12 dB", "-18 dB",
                                            "-24 dB", "-30 dB", "-36 dB"};
static const int bootvol_step[] = {0, 16, 14, 12, 10, 8};
#define N_BOOTVOL 6

/* Buttons: in Now Playing each of the five keys can do another key's job.
 * key_map[physical] = job, both in key_acts order. Menus and lists keep the
 * printed keys, so a bad mapping can always be undone. */
static const action_t key_acts[N_KEYS] = {ACT_PLAYPAUSE, ACT_PREV, ACT_NEXT,
                                          ACT_VOL_UP, ACT_VOL_DOWN};
static const char *const key_job_names[N_KEYS] = {"Play/Pause", "Previous", "Next",
                                                  "Volume +", "Volume -"};
static const char *const key_row_names[N_KEYS] = {"Play key", "Prev key", "Next key",
                                                  "Vol + key", "Vol - key"};
static const char *const key_setting[N_KEYS] = {"key_play", "key_prev", "key_next",
                                                "key_volup", "key_voldown"};
static int key_map[N_KEYS] = {0, 1, 2, 3, 4};
static const char *const accent_names[UI_ACCENT_COUNT] = {
    "Paper", "Ice Blue", "Amber Pager", "Monochrome"
};
static const char *const preset_device_names[] = {
    "V1 MULTITOOL", "POCKET LAB", "SEES-03", "MIDNIGHT"
};
#define N_PRESET_NAMES 4

/* A-B repeat in the current track (ms); -1: not set. Cleared on a new track. */
static long long ab_a = -1, ab_b = -1;

/* Auto power off: after this long with nothing playing and no key, and only
 * on battery (never while charging, so a cable or ADB session keeps the V1
 * on). Off by default. The last 30 s show a warning; any key cancels. */
static int opt_autooff;
static int opt_rg = 1;      /* ReplayGain: 0 off, 1 track, 2 album */
static int opt_lock = 1;    /* with the screen off, only Power acts (wakes it) */
static const char *const rg_names[] = {"Off", "Track", "Album"};
static const int autooff_min[] = {0, 10, 20, 30, 60};
static const char *const autooff_names[] = {"Never", "After 10 min", "After 20 min", "After 30 min", "After 1 h"};
#define N_AUTOOFF 5
#define AUTOOFF_WARN_MS 30000
static long active_ms;              /* last time something played */
static int powering_off;

/* Stop if idle: music still playing on battery with no key for this long
 * (left playing, it ran the battery down). The same 30 s warning as auto
 * power off, any key cancels; then position and queue are saved and the V1
 * powers off (Home shows RESUME at the next start). Never while charging. */
static int opt_playidle = 2;
static const int playidle_min[] = {0, 60, 120, 180, 240};
static const char *const playidle_names[] = {"Never", "After 1 h", "After 2 h", "After 3 h", "After 4 h"};
#define N_PLAYIDLE 5

/* USB storage: the card goes to the computer over the cable (v1-usbdisk adds
 * a disk to the ADB gadget), and comes back when the computer ejects it. */
enum { USB_OFF, USB_STARTING, USB_ON, USB_ENDING };
static int usb_state;
static int usb_from_group;          /* opened from Connect: the end of it leads back there */
static int usb_ro;                  /* 0=RW (lun.0/ro=0), 1=RO (lun.0/ro=1) */
static char usb_msg[64];
static long usb_force_until;        /* a second Back before then ends it anyway */
static long usb_poll_at;
static int sync_lock = -1;          /* held while the card is away: no music sync then */
#define SYNC_STOP_MS 3000

/* Card writes (and reads) over a window, from /sys/block/mmcblk0/stat: the
 * USB storage screen and the plug screen show the rate and the total. The
 * V1 cannot know a file's size, so there is no percentage. */
static usbplug_sample_t io_s;       /* last sample (also the cable and ADB) */
static unsigned long long io_base_wr, io_prev_wr;
static long io_prev_ms, io_last_write_ms;
static unsigned io_kbs;

/* USB pop-up: a panel from the bottom, like Controls, over the screen that was
 * there. A cable goes in when the battery goes from discharging to
 * Charging/Full; then the link says whether a computer is on the other end. A
 * charger gets one line, no question. Back, Charge only, or no key for a while
 * closes the panel and leaves the screen and the music as they were. */
#define N_PLUG_ROWS 4
enum { PLUG_CHARGE, PLUG_DAC, PLUG_STORAGE, PLUG_DETAILS };
#define PLUG_POLL_MS 2000           /* the charging status, to see the cable go in */
#define PLUG_SAMPLE_MS 1000         /* the panel's figures */
#define PLUG_LOOK_MS 300            /* the link, while it is not known who is there */
#define PLUG_BLIND_MS 1500          /* no link to read: the panel opens anyway */
#define PLUG_CHARGER_MS 3000        /* no computer by then: a charger */
#define PLUG_GIVEUP_MS 12000        /* a computer that wakes up later than this is not asked about */
#define PLUG_STAY_MS 15000          /* no key: it goes away by itself */
#define PLUG_HEAD_H 48
#define PLUG_H (29 + PLUG_HEAD_H + N_PLUG_ROWS * ROW1_H + HELP_H)
static int plug_on, plug_cursor, plug_confirm;
static int plug_prev = -1;          /* last charging reading; -1: none yet (boot) */
static int plug_wait, plug_said;    /* a cable went in, who is there is not known yet */
static long plug_poll_ms, plug_sample_ms, plug_in_ms;
static long plug_at;                /* when the panel opened; it slides in from there */
static void io_reset(long now_ms);
static int io_update(long now_ms);

/* Automatic USB Inspector overlay (auto-opens on device connect, closes on disconnect). */
#define USBI_POLL_MS 1000
enum { USBI_TAB_ID = 0, USBI_TAB_CAPS, USBI_TAB_IFACE, USBI_TAB_NOTES, N_USBI_TABS };
static usbi_monitor_t usbi_mon;
static int usbi_inited, usbi_on, usbi_tab, usbi_scroll;
static long usbi_poll_ms;
static long usbi_quiet_until;   /* what is plugged in at start does not open the screen */

/* The name on Home: one of the presets, or any line in the settings file device_name. */
#define V1_DEFAULT_DEVICE_NAME "V1 MULTITOOL"
static char opt_device_name[32] = V1_DEFAULT_DEVICE_NAME;

static void usbdac_tick_ui(long now_ms);
static void open_dac(void);
static void draw_dac(void);

static void dac_rate_text(uint32_t hz, char *out, unsigned size)
{
    if (hz % 1000u == 0)
        snprintf(out, size, "%u kHz", (unsigned)(hz / 1000u));
    else
        snprintf(out, size, "%u.%u kHz", (unsigned)(hz / 1000u), (unsigned)((hz % 1000u) / 100u));
}

static char resume_path[LIB_PATH];  /* the last track at start, and where it was */
static int resume_screen;          /* Now Playing waiting for an explicit resume */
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

const char *ui_toast_text(void) { return toast; }
static int now_scale = 1;              /* its size, 1 or 2 */
static char now_note[LIB_PATH];        /* what stood in brackets after it */
static char now_lines[2][LIB_PATH];  /* Now Playing's title as drawn */

const char *ui_now_title_line(int i)
{
    return now_lines[i == 1];
}

const char *ui_now_title_note(void)
{
    return now_note;
}

static int undo_ready(void);

int ui_now_undo(void)
{
    return undo_ready();
}

int ui_now_shift(void)
{
    return now_shift;
}

int ui_now_seek_shown(void)
{
    return seek_until_ms != 0;
}

int ui_now_title_scale(void)
{
    return now_scale;
}

void ui_say(const char *msg) { snprintf(toast, sizeof toast, "%s", msg); dirty = 1; }

static void show_toast(const char *msg)
{
    snprintf(toast, sizeof toast, "%s", msg);
    gfx_utf8_trim_tail(toast);   /* a long file name cut mid-letter */
    toast_until = last_key_ms + TOAST_MS;
    dirty = 1;
}

/* "<what>: <why>", the why in words a card user knows. e: errno (0: unknown). */
static void fail_toast(const char *what, int e, const char *none)
{
    char msg[64];
    const char *why = e == EROFS ? "card is read-only" : e == ENOSPC ? "card is full" :
                      e == EACCES || e == EPERM ? "no permission" : e ? strerror(e) : none;
    if (why && why[0])
        snprintf(msg, sizeof msg, "%s: %s", what, why);
    else
        snprintf(msg, sizeof msg, "%s", what);
    show_toast(msg);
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
    /* A page of cards has no bar: its cards would change size with the song. */
    if (mode != MODE_GROUP && usbdac_active())
        return 1;
    return mode != MODE_GROUP && cur_path[0] && engine_state() != ENG_STOPPED;
}

static int list_row_h(void)
{
    if (opt_compact) {
        switch (mode) {
        case MODE_BROWSE: case MODE_ARTISTS: case MODE_ALBUMS: case MODE_TRACKS:
        case MODE_GENRES: case MODE_FAVS: case MODE_QUEUE: case MODE_SEARCH:
        case MODE_RECENT: case MODE_TOP: case MODE_SMART: case MODE_PLAYLISTS: case MODE_PLTRACKS:
            return ROW1_H;
        default: break;
        }
    }
    return ROW_H;
}

static int rows(void)
{
    return (HELP_Y - LIST_Y - (mini_on() ? MINI_H : 0)) / list_row_h();
}

/* Lyrics of the loaded track, read once per track. */
static void lyr_sync(void)
{
    if (strcmp(lyr_for, cur_path) == 0)
        return;
    snprintf(lyr_for, sizeof lyr_for, "%s", cur_path);
    if (!cur_path[0] || lyrics_load(cur_path, &lyr) <= 0)
        lyr.n = lyr.synced = 0;
}

/* Asks for the cover of the loaded track. The folder is looked at again on
 * each track (a cover may have been copied in since); the decoder runs only
 * when the file changed. A new folder hides the old picture until the
 * answer comes. */
static char cov_track[LIB_PATH];

static int cover_is_png(const uint8_t *p, size_t n)
{
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    return n >= 8 && memcmp(p, sig, 8) == 0;
}

static int cover_file_decode(const char *path, int min_w, int min_h, cover_img_t *out)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    uint8_t sig[8] = {0};
    size_t n = fread(sig, 1, 8, f);
    fclose(f);
    return cover_is_png(sig, n) ? png_decode_file(path, min_w, min_h, out)
                                : jpeg_decode_file(path, min_w, min_h, out);
}

static int cover_mem_decode(const uint8_t *data, size_t size, int min_w, int min_h, cover_img_t *out)
{
    return cover_is_png(data, size) ? png_decode(data, size, min_w, min_h, out)
                                    : jpeg_decode(data, size, min_w, min_h, out);
}

static void cover_sync(void)
{
    if (!cur_path[0] || strcmp(cur_path, cov_track) == 0)
        return;
    char d[LIB_PATH];
    snprintf(d, sizeof d, "%s", cur_path);
    char *sl = strrchr(d, '/');
    if (sl)
        *sl = '\0';
    if (strcmp(d, cov_dir) != 0)
        cov_wait = 1;
    snprintf(cov_dir, sizeof cov_dir, "%s", d);
    snprintf(cov_track, sizeof cov_track, "%s", cur_path);
    cover_want(cur_path, COVER_BOX, COVER_BOX);
}

/* The line to show: the synced line now sung (-1 before the first), or for
 * plain text a line as far through as the track is. */
static int lyr_line(unsigned long long el, unsigned long long len)
{
    if (!lyr.n)
        return -1;
    if (lyr.synced)
        return lrc_at(&lyr, (long)el);
    if (!len)
        return 0;
    unsigned long long i = el * (unsigned long long)lyr.n / len;
    return i >= (unsigned long long)lyr.n ? lyr.n - 1 : (int)i;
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
#define TOP_MAX 100
#define PLAY_COUNT_MS 30000

static char recent[RECENT_MAX][LIB_PATH];   /* newest first */
static int nrecent, rec_cursor, rec_top;
static int top_ids[TOP_MAX], ntop, top_cursor, top_top;   /* plays_at(), most first */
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
    if (plays_at(x)->n != plays_at(y)->n)
        return plays_at(x)->n > plays_at(y)->n ? -1 : 1;
    return strcasecmp(base_name(plays_at(x)->path), base_name(plays_at(y)->path));
}

static unsigned plays_gen;   /* bumped on every change of the counts */

static void build_top(void)
{
    int n = plays_n(), *ids = malloc((size_t)(n + 1) * sizeof *ids);
    plays_gen++;
    ntop = 0;
    if (ids) {
        for (int i = 0; i < n; i++)
            ids[i] = i;
        qsort(ids, (size_t)n, sizeof ids[0], cmp_top);
        ntop = n < TOP_MAX ? n : TOP_MAX;
        memcpy(top_ids, ids, (size_t)ntop * sizeof ids[0]);
        free(ids);
    }
    if (top_cursor >= ntop)
        top_cursor = ntop > 0 ? ntop - 1 : 0;
    if (top_top > top_cursor)
        top_top = top_cursor;
}

static void counts_load(void)
{
    char p[1024];
    settings_path(p, sizeof p, "plays");
    top_cursor = top_top = 0;
    plays_load(p, under_root);
    ratings_load();
    /* There was room for 500 songs until 2026-12-26, and each new one took the
     * place of the one before: those still in History get their play back. */
    for (int i = nrecent - 1; i >= 0; i--)
        if (!plays_of(recent[i]))
            plays_add(recent[i]);
    build_top();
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

    plays_add(path);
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
    if (plays_forget(path))
        build_top();
}

static const char *top_path(int i)
{
    return plays_at(top_ids[i])->path;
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

/* Path of list entry i (not a play position). */
static int item_path(int i, char *out, unsigned size)
{
    if (psrc == SRC_PATHS) {
        snprintf(out, size, "%s", ppaths[i]);
        return 0;
    }
    return lib_join(out, size, pdir, plist[i].name);
}

/* Hash of the folder part of a path: the album, or the artist's folder. */
static unsigned folder_hash(const char *path)
{
    const char *slash = strrchr(path, '/');
    unsigned h = 2166136261u;
    for (const char *p = path; slash && p < slash; p++)
        h = (h ^ (unsigned char)*p) * 16777619u;
    return h;
}

typedef struct { double key; int idx; } okey_t;
static okey_t okeys[LIB_MAX];
static unsigned fold[LIB_MAX];
static unsigned artist_key[LIB_MAX];
static char taken[LIB_MAX];

static unsigned artist_hash(const char *path)
{
    const idx_track_t *t = index_find(path);
    if (!t || !t->artist[0] || strcmp(t->artist, "Unknown artist") == 0)
        return folder_hash(path);
    unsigned h = 2166136261u;
    for (const unsigned char *p = (const unsigned char *)t->artist; *p; p++)
        h = (h ^ (unsigned)tolower(*p)) * 16777619u;
    return h;
}

static int cmp_okey(const void *a, const void *b)
{
    const okey_t *x = a, *y = b;
    return x->key < y->key ? -1 : x->key > y->key;
}

/* Play order with track `first` (an index into the list) at position
 * `*pos_out`: in list order, or shuffled with `first` played first.
 * Shuffled, a track played more often tends to come earlier (exponential
 * keys, weight 1 + plays up to 10), and the next track is picked from a
 * few candidates so the same folder (album) is not back-to-back. */
static void build_order(int first, int *pos_out)
{
    pl_dirty = 1;
    pl_save_at = 0;
    pl_wait = 0;
    for (int i = 0; i < nplist; i++)
        order[i] = i;
    *pos_out = first;
    if (!opt_shuffle || nplist < 2)
        return;
    char p[LIB_PATH];
    for (int i = 0; i < nplist; i++) {
        int w = 1;
        fold[i] = (unsigned)i;
        artist_key[i] = fold[i];
        if (item_path(i, p, sizeof p) == 0) {
            int c = plays_of(p);
            w = 1 + (c < 10 ? c : 10);
            fold[i] = folder_hash(p);
            artist_key[i] = artist_hash(p);
        }
        double u = (rand() + 1.0) / (RAND_MAX + 2.0);
        okeys[i].key = -log(u) / w;
        okeys[i].idx = i;
        taken[i] = 0;
    }
    qsort(okeys, (size_t)nplist, sizeof okeys[0], cmp_okey);
    taken[first] = 1;
    order[0] = first;
    int start = 0;
    for (int pos = 1; pos < nplist; pos++) {
        while (start < nplist && taken[okeys[start].idx])
            start++;
        int pick = -1, seen = 0, best = 100;
        for (int k = start; k < nplist && seen < 24; k++) {
            int c = okeys[k].idx;
            if (taken[c])
                continue;
            seen++;
            int penalty = fold[c] == fold[order[pos - 1]] ? 2 : 0;
            for (int back = 1; back <= 3 && back <= pos; back++)
                if (artist_key[c] == artist_key[order[pos - back]])
                    penalty += 4 - back;
            if (penalty < best) {
                pick = c;
                best = penalty;
            }
            if (!penalty)
                break;
        }
        order[pos] = pick;
        taken[pick] = 1;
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
        if (!ents[i].is_dir && lib_is_audio(ents[i].name))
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
static char cur_codec[8];            /* "FLAC", "MP3", "WAV" or "AIFF" */

/* Reads what Now Playing shows about the file, and remembers it for the
 * next start. */
static void track_info(const char *path)
{
    snprintf(cur_path, sizeof cur_path, "%s", path);
    counted = 0;
    ab_a = ab_b = -1;
    tags_read(path, &cur_tags);       /* empty strings if no tags */
    struct stat sb;
    cur_size = stat(path, &sb) == 0 ? (unsigned long long)sb.st_size : 0;
    snprintf(cur_codec, sizeof cur_codec, "%s", lib_codec(path));
    settings_save_last(path);
    settings_save_int("lastpos", 0);
}

/* ---- the queue ---- */

static void q_insert(int at, const char *path)
{
    if (nq >= Q_MAX)
        return;
    q_edit = 0;
    memmove(uq[at + 1], uq[at], (size_t)(nq - at) * LIB_PATH);
    snprintf(uq[at], LIB_PATH, "%s", path);
    nq++;
    q_dirty = 1;
}

static void q_remove(int i)
{
    if (i < 0 || i >= nq)
        return;
    q_edit = 0;
    memmove(uq[i], uq[i + 1], (size_t)(nq - i - 1) * LIB_PATH);
    nq--;
    q_dirty = 1;
}

static int cue_playing = 0;

/* What plays next, one after the other: the songs added by hand, then the rest
 * of the list that plays, in its order (shuffled or not). With repeat it goes
 * round to the song before this one. The Queue screen shows exactly this. */
static int up_n(void)
{
    if (cue_playing)
        return 0;
    return nq + (nplist < 1 ? 0 : opt_repeat != REP_OFF && pidx >= 0 ? nplist - 1 : nplist - 1 - pidx);
}

static int up_pos(int i)
{
    return (pidx + 1 + i - nq) % nplist;
}

static int up_path(int i, char *out, unsigned size)
{
    if (i < 0 || i >= up_n())
        return -1;
    if (i >= nq)
        return pl_path(up_pos(i), out, size);
    snprintf(out, size, "%s", uq[i]);
    return 0;
}

static void up_clamp(void)
{
    int n = up_n();
    if (q_cursor >= n)
        q_cursor = n > 0 ? n - 1 : 0;
    if (q_top > q_cursor)
        q_top = q_cursor;
}

/* The first one plays now: the cursor stays on the song it was on. */
static void up_shift(void)
{
    if (q_cursor > 0)
        q_cursor--;
    if (q_top > 0)
        q_top--;
    up_clamp();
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

/* The list that plays is kept too (file "playing"), so that switching the V1 off
 * loses neither the list nor its shuffled order. First line: 1 for a folder or 0,
 * how many songs, the folder. Then a line per song as they play: a hash of its
 * path and its number in the list. A folder in its own order needs no songs. */
static void pl_save(void)
{
    int n = psrc == SRC_FOLDER && !opt_shuffle ? 0 : nplist;
    size_t cap = LIB_PATH + 32 + (size_t)n * 24, at;
    char *text = malloc(cap), p[LIB_PATH];
    pl_dirty = 0;
    if (!text)
        return;
    at = (size_t)snprintf(text, cap, "%d %d %s\n", psrc == SRC_FOLDER, n, pdir);
    for (int i = 0; i < n; i++)
        if (pl_path(i, p, sizeof p) == 0)
            at += (size_t)snprintf(text + at, cap - at, "%016llx %x\n",
                                   (unsigned long long)path_hash(p), (unsigned)order[i]);
    (void)settings_write("playing", text);
    free(text);
}

typedef struct { uint64_t h; int i; } hash_t;

static int cmp_hash(const void *a, const void *b)
{
    const hash_t *x = a, *y = b;
    return x->h < y->h ? -1 : x->h > y->h;
}

/* Brings the kept list back, standing on `path`. Songs that left the card are
 * passed over; new ones in a folder come last. Returns 0 when there is none, or
 * it has nothing to do with `path`; pl_wait then says it may work later. */
static int pl_load(const char *path)
{
    char file[1024], line[LIB_PATH + 64], p[LIB_PATH];
    settings_path(file, sizeof file, "playing");
    FILE *f = fopen(file, "r");
    if (!f)
        return 0;
    int folder = 0, n = 0, skip = 0;
    if (!fgets(line, sizeof line, f) || sscanf(line, "%d %d %n", &folder, &n, &skip) < 2 ||
        n < 0 || n > LIB_MAX || (!folder && !n)) {
        fclose(f);
        return 0;
    }
    line[strcspn(line, "\r\n")] = '\0';
    const char *in = line + skip;
    const idx_t *x = index_get();
    int have = folder ? lib_scan(in, chain_ents, LIB_MAX) : x->n;
    if (have <= 0) {
        fclose(f);
        pl_wait = !folder;
        return 0;
    }
    hash_t *all = malloc((size_t)have * sizeof *all);
    int *num = malloc((size_t)have * sizeof *num);     /* each song's number in the kept list */
    int *mem = malloc(3 * LIB_MAX * sizeof *mem);
    if (!all || !num || !mem) {
        free(all);
        free(num);
        free(mem);
        fclose(f);
        return 0;
    }
    int *song = mem, *now = mem + LIB_MAX, *play = mem + 2 * LIB_MAX;
    int na = 0, np = 0, at = -1;
    for (int i = 0; i < have; i++) {
        num[i] = -1;
        if (folder && (chain_ents[i].is_dir || !lib_is_audio(chain_ents[i].name) ||
                       lib_join(p, sizeof p, in, chain_ents[i].name) != 0))
            continue;
        all[na++] = (hash_t){path_hash(folder ? p : x->t[i].path), i};
    }
    qsort(all, (size_t)na, sizeof all[0], cmp_hash);
    for (int i = 0; i < LIB_MAX; i++)
        song[i] = now[i] = -1;
    while (np < n && fgets(p, sizeof p, f)) {
        unsigned long long h;
        unsigned k;
        if (sscanf(p, "%llx %x", &h, &k) != 2 || k >= LIB_MAX)
            break;
        hash_t want = {h, 0};
        const hash_t *got = bsearch(&want, all, (size_t)na, sizeof all[0], cmp_hash);
        play[np++] = (int)k;
        if (got) {
            song[k] = got->i;
            num[got->i] = (int)k;
        }
    }
    fclose(f);
    nplist = 0;
    psrc = folder ? SRC_FOLDER : SRC_PATHS;
    snprintf(pdir, sizeof pdir, "%s", folder ? in : "");
    if (folder) {
        for (int a = 0; a < have; a++) {               /* the folder as it is today */
            if (chain_ents[a].is_dir || !lib_is_audio(chain_ents[a].name))
                continue;
            if (num[a] >= 0)
                now[num[a]] = nplist;
            plist[nplist++] = chain_ents[a];
        }
    } else {
        for (int k = 0; k < LIB_MAX; k++)
            if (song[k] >= 0) {
                now[k] = nplist;
                snprintf(ppaths[nplist++], LIB_PATH, "%s", x->t[song[k]].path);
            }
    }
    memset(taken, 0, sizeof taken);
    int k = 0;
    for (int i = 0; i < np; i++) {
        int li = now[play[i]];
        if (li >= 0 && !taken[li]) {
            taken[li] = 1;
            order[k++] = li;
        }
    }
    for (int li = 0; li < nplist; li++)
        if (!taken[li])
            order[k++] = li;
    free(all);
    free(num);
    free(mem);
    for (int i = 0; at < 0 && i < nplist; i++)
        if (pl_path(i, p, sizeof p) == 0 && strcmp(p, path) == 0)
            at = i;
    /* A song out of the queue is on no list: go on where the list was left. */
    int left = at < 0 ? list_left : -1;
    from_queue = left >= 0 && nplist > 0;
    if (from_queue)
        at = left < nplist ? left : nplist - 1;
    if (at < 0)
        nplist = 0;
    pidx = at;
    return at >= 0;
}

/* The next song is out of the queue (on), or on the list again. Where the list
 * was left is kept for the next start of the V1. */
static void off_list(int on)
{
    int left = on ? pidx : -1;
    if (left != list_left)
        settings_save_int("listpos", left);
    list_left = left;
    from_queue = on;
}

static void lists_save(void)
{
    if (q_dirty)
        q_save();
    if (pl_dirty)
        pl_save();
}

/* The folder after `from` in Files order, depth first (its subfolders, then
 * the next folder beside it, then beside its parent...), that holds music.
 * Returns 0 with the folder in `out` and its first file in `first`. */
static int next_music_folder(const char *from, char *out, unsigned size, char *first,
                             unsigned fsize)
{
    char cur[LIB_PATH], next[LIB_PATH];
    size_t rl = strlen(root);
    if (strncmp(from, root, rl) != 0 || (from[rl] != '/' && from[rl] != '\0'))
        return -1;
    snprintf(cur, sizeof cur, "%s", from);
    int scans = 0, descend = 1;
    while (scans < CHAIN_MAX_SCANS) {
        int found = 0;
        if (descend) {
            int n = lib_scan(cur, chain_ents, LIB_MAX);
            scans++;
            if (n > 0 && chain_ents[0].is_dir &&
                lib_join(next, sizeof next, cur, chain_ents[0].name) == 0)
                found = 1;
        }
        while (!found && scans < CHAIN_MAX_SCANS) {
            if (strlen(cur) <= rl)
                return -1;                    /* past the last folder of the card */
            char *slash = strrchr(cur, '/');
            if (!slash || (size_t)(slash - cur) < rl)
                return -1;
            char name[LIB_NAME];
            snprintf(name, sizeof name, "%s", slash + 1);
            *slash = '\0';                    /* cur is now the parent */
            int n = lib_scan(cur, chain_ents, LIB_MAX);
            scans++;
            for (int i = 0; i + 1 < n && chain_ents[i].is_dir; i++) {
                if (strcmp(chain_ents[i].name, name) == 0) {
                    if (chain_ents[i + 1].is_dir &&
                        lib_join(next, sizeof next, cur, chain_ents[i + 1].name) == 0)
                        found = 1;
                    break;
                }
            }
        }
        if (!found)
            return -1;
        int n = lib_scan(next, chain_ents, LIB_MAX);
        scans++;
        for (int i = 0; i < n; i++) {
            if (!chain_ents[i].is_dir && lib_is_audio(chain_ents[i].name)) {
                snprintf(out, size, "%s", next);
                snprintf(first, fsize, "%s", chain_ents[i].name);
                return 0;
            }
        }
        snprintf(cur, sizeof cur, "%s", next);
        descend = 1;
    }
    return -1;
}

/* The next folder for the folder playing now, kept until that changes (the
 * Now Playing screen asks on every draw). */
static int chain_next(void)
{
    if (strcmp(chain_from, pdir) != 0) {
        snprintf(chain_from, sizeof chain_from, "%s", pdir);
        chain_ok = next_music_folder(pdir, chain_dir, sizeof chain_dir, chain_first,
                                     sizeof chain_first) == 0;
    }
    return chain_ok;
}

/* Makes `folder` the play list, at its file `first`. */
static void enter_folder(const char *folder, const char *first)
{
    int n = lib_scan(folder, chain_ents, LIB_MAX), at = 0;
    psrc = SRC_FOLDER;
    nplist = 0;
    for (int i = 0; i < n; i++) {
        if (chain_ents[i].is_dir || !lib_is_audio(chain_ents[i].name))
            continue;
        if (strcmp(chain_ents[i].name, first) == 0)
            at = nplist;
        plist[nplist++] = chain_ents[i];
    }
    snprintf(pdir, sizeof pdir, "%s", folder);
    build_order(at, &pidx);
    off_list(0);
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
    if (p < 0 && opt_chain && psrc == SRC_FOLDER && pdir[0] && chain_next() &&
        lib_join(path, size, chain_dir, chain_first) == 0)
        return NX_FOLDER;
    return NX_NONE;
}

/* To Now Playing; Back will leave it to this screen. A queue that was itself
 * opened from Now Playing is no place to go back to: the two would lead to
 * each other and never out. */
static void now_show(void)
{
    resume_screen = 0;
    if (mode != MODE_NOW && !(mode == MODE_QUEUE && q_back == MODE_NOW) &&
        !(mode == MODE_TRACKS && trk_back == MODE_NOW))
        now_back = mode;
    if (mode == MODE_TRACKS || mode == MODE_FAVS || mode == MODE_RECENT || mode == MODE_TOP ||
        mode == MODE_PLTRACKS || mode == MODE_SMART || mode == MODE_SEARCH)
        song_list = mode;
    else if (mode == MODE_BROWSE || mode == MODE_GROUP)
        song_list = MODE_BROWSE;
    mode = MODE_NOW;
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

static int cue_track_idx = -1;
static char cue_audio_path[LIB_PATH];
static void cue_sync_live(void);
static int cue_jump_track(int track_idx, int show_msg);
static int cue_skip(int dir);
static void siggen_stop(void);
static void hp_toast(const char *msg);

static unsigned long long start_at_ms;  /* the next start_track begins here */
static int jack_lent;                    /* a song gave the jack to a tool: 1 it played, 2 paused */
static unsigned long long jack_ms;       /* and it was here */
static void start_track(const char *path, int show);
static int dac_has_jack(void);

/* Loads and plays `path`; show: switch to Now Playing. */
static void start_track(const char *path, int show)
{
    if (dac_has_jack())
        return;
    jack_lent = 0;
    siggen_stop();
    if (profui_noisy()) {                    /* it has the jack */
        profui_close();
        mode = MODE_HOME;
    }
    cue_playing = 0;
    cue_track_idx = -1;
    char p[LIB_PATH];
    snprintf(p, sizeof p, "%s", path);   /* path may point into the queue */
    track_info(p);
    unsigned long long at = 0;
    if (resume_path[0] && strcmp(resume_path, p) == 0 && opt_resume)
        at = resume_ms;
    if (start_at_ms)
        at = start_at_ms;
    start_at_ms = 0;
    resume_path[0] = '\0';
    if (engine_play_at(p, at) == 0 && show) {
        now_show();
    }
    queue_next();
    pos_save_at = now_cache + POS_SAVE_MS;
    dirty = 1;
}

/* Plays list entry pos; show: switch to Now Playing. */
static void play_pos_show(int pos, int show)
{
    char path[LIB_PATH];
    if (pl_path(pos, path, sizeof path) != 0)
        return;
    pidx = pos;
    off_list(0);
    start_track(path, show);
}

static void play_pos(int pos)
{
    play_pos_show(pos, 1);
}

/* Plays queue entry i now (it leaves the queue). */
static void play_queued(int i, int show)
{
    if (i < 0 || i >= nq)
        return;
    char path[LIB_PATH];
    snprintf(path, sizeof path, "%s", uq[i]);
    q_remove(i);
    off_list(1);
    start_track(path, show);
}

/* Starts what decide_next() chose. Returns 0 when there is nothing. */
static int play_next_of(int kind, const char *path, int pos)
{
    now_dir = 1;
    switch (kind) {
    case NX_SAME:
        start_track(path, 0);
        return 1;
    case NX_QUEUE:
        play_queued(0, 0);
        up_shift();
        return 1;
    case NX_LIST:
        pidx = pos;
        off_list(0);
        start_track(path, 0);
        up_shift();
        return 1;
    case NX_FOLDER:
        enter_folder(chain_dir, chain_first);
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
    if (cur_path[0] && engine_state() != ENG_STOPPED) {
        unsigned long long pos_ms = engine_elapsed_ms();
        settings_save_int("lastpos", (int)(pos_ms / 1000));
        char fld[V1_BM_PATH_MAX];
        v1_bm_folder_of(cur_path, fld, sizeof fld);
        if (fld[0] && v1_bm_find_folder(&bm_store, fld) >= 0) {
            if (v1_bm_set(&bm_store, cur_path, (uint64_t)pos_ms, (int64_t)time(NULL)) == 0) {
                bm_dirty = 1;
                (void)v1_bm_save_settings(&bm_store);
                bm_dirty = 0;
            }
        }
    }
}

static int vol_cap(void)
{
    return VOL_MAX - 2 * opt_maxvol;
}

/* "Center", or which side is turned down and by how much. */
static void balance_text(char *out, unsigned size, int hd)
{
    int a = hd < 0 ? -hd : hd;
    if (!hd)
        snprintf(out, size, "Center");
    else
        snprintf(out, size, "%c -%d.%d dB", hd > 0 ? 'L' : 'R', a / 2, a % 2 ? 5 : 0);
}

static int keys_custom(void)
{
    for (int i = 0; i < N_KEYS; i++)
        if (key_map[i] != i)
            return 1;
    return 0;
}

/* The job of the key that sent `a` (Buttons page). ACT_NONE: drop it (a
 * repeat of a held key that now plays or pauses). */
static action_t remap_key(action_t a)
{
    for (int i = 0; i < N_KEYS; i++) {
        if (key_acts[i] == a) {
            action_t job = key_acts[key_map[i]];
            return job == ACT_PLAYPAUSE && key_repeats > 0 ? ACT_NONE : job;
        }
    }
    return a;
}

static void set_volume(int delta)
{
    int v = engine_volume() + delta;
    if (v < 0)
        v = 0;
    if (v > vol_cap())
        v = vol_cap();
    engine_set_volume(v);
    settings_save_volume(v);
    vol_until_ms = last_key_ms + VOL_SHOW_MS;   /* ui_mark ran just before */
    vol_shown = 1;
    toast[0] = '\0';                          /* its strip is where the volume shows */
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
        slide_from = (*tp - old_tp) * list_row_h();
        slide_at = last_key_ms;
    } else {
        slide_from = 0;
    }
    if (step > 1)
        jump_until_ms = last_key_ms + JUMP_SHOW_MS;
    dirty = 1;
}

/* The list is the folder of `path`, standing on it. */
static int pl_find_folder(const char *path)
{
    char folder[LIB_PATH];
    snprintf(folder, sizeof folder, "%s", path);
    char *slash = strrchr(folder, '/');
    if (!slash)
        return 0;
    *slash = '\0';
    enter_folder(folder, slash + 1);
    return nplist > 0;
}

/* Plays the track the last run stopped on, from where it was, and goes on with
 * the list it was in; with its folder when that is not known. */
static int resume_last(void)
{
    if (!resume_path[0])
        return 0;
    if (pl_load(resume_path)) {
        start_track(resume_path, 1);
        return 1;
    }
    int wait = pl_wait;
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
            if (wait) {                  /* the kept list stays as it is until the index is here */
                pl_wait = 1;
                pl_dirty = 0;
            }
            return 1;
        }
    }
    resume_path[0] = '\0';
    return 0;
}

static void open_now(void)
{
    if (usbdac_active()) {
        open_dac();
        dirty = 1;
        return;
    }
    if (!cur_path[0]) {
        if (!resume_last())
            show_toast("Nothing is playing");
        return;
    }
    now_show();
    dirty = 1;
}

/* ---- Artists and Albums, from the card index ----
 * Lists hold indexes into index_get(); they are rebuilt whenever a newer
 * index arrives. Filters are copies of names, so they survive that. */

typedef struct {
    int rep;      /* artists: a credit; albums: a track, -1 for "All songs" */
    int count;    /* tracks */
    int sub;      /* artists: albums; albums: 1 if several artists */
} grp_t;

static int v_ids[IDX_MAX];
static grp_t art[IDX_MAX], alb[IDX_MAX + 1];
static int nart, nalb, n_albums_all;
static grp_t *all_alb;               /* every album, whatever the Albums list shows */
static int trk[IDX_MAX], ntrk;
static char f_artist[TAG_MAX], f_album[TAG_MAX];   /* "" = all */
static char f_aa[TAG_MAX];           /* the album's album artist, when f_aa_on */
static int f_aa_on;
static int f_whole;                  /* 1: the whole album, not only f_artist's songs; 2: all by f_by */
static char f_by[TAG_MAX];

/* More like the song that plays: its album; when it is alone on it (a single),
 * all by its artist; else its folder. Kept, as the quick panel asks at every
 * frame. */
enum { LIKE_FOLDER, LIKE_ALBUM, LIKE_ARTIST };
static struct {
    char path[LIB_PATH], name[TAG_MAX];
    int n, kind;
} like;
static char f_genre[TAG_MAX];        /* Genres: the tracks of this genre; "" = none */
static int art_cursor, art_top, alb_cursor, alb_top, trk_cursor, trk_top;
static mode_t_ alb_back = MODE_HOME;
static char menu_artist[TAG_MAX], menu_album[TAG_MAX], menu_aa[TAG_MAX], menu_genre[TAG_MAX];
static int menu_aa_on;
/* Artists list from the album artist tag (falls back to the track artist). */
static int opt_aa_list;
#define GEN_MAX 1024
static grp_t gen[GEN_MAX];
static int ngen, gen_cursor, gen_top;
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
    int c = fold_cmp(cnames + p->name, cnames + q->name);
    if (!c)
        c = fold_cmp(ix(p->id)->album, ix(q->id)->album);
    return c ? c : cmp_in_album(ix(p->id), ix(q->id));
}

static void build_credits(void)
{
    const idx_t *x = index_get();
    static char names[ARTIST_SPLIT_MAX][ARTIST_NAME];
    ncred = 0;
    cn_len = 0;
    for (int i = 0; i < x->n; i++) {
        const idx_track_t *t = &x->t[i];
        int k = artist_split(opt_aa_list && t->albumartist[0] ? t->albumartist : t->artist, names,
                             ARTIST_SPLIT_MAX);
        for (int j = 0; j < k; j++)
            add_credit(names[j], i);
    }
    qsort(cred, (size_t)ncred, sizeof cred[0], cmp_credit);
}

static const char *genre_of(const idx_track_t *t)
{
    return t->genre[0] ? t->genre : "Unknown genre";
}

/* Two albums of one name are two albums when their album artists differ
 * ("Greatest Hits"); untagged tracks group by the name alone. */
static int cmp_album(const void *a, const void *b)
{
    const idx_track_t *x = ix(*(const int *)a), *y = ix(*(const int *)b);
    int c = fold_cmp(x->album, y->album);
    if (!c)
        c = fold_cmp(x->albumartist, y->albumartist);
    return c ? c : cmp_in_album(x, y);
}

/* What a list of tracks is made of: "" (or aa NULL) matches anything. */
typedef struct {
    const char *artist, *album, *aa, *genre;
} sel_t;

static int sel_match(const idx_track_t *t, const sel_t *s)
{
    if (s->album[0] && strcasecmp(t->album, s->album) != 0)
        return 0;
    if (s->aa && strcasecmp(t->albumartist, s->aa) != 0)
        return 0;
    return !s->genre[0] || strcasecmp(genre_of(t), s->genre) == 0;
}

/* The tracks a selection names, by album, then disc and track number, then
 * file name. */
static int select_sel(const sel_t *s, int *out)
{
    const idx_t *x = index_get();
    int n = 0;
    if (s->artist[0]) {
        /* Credits are sorted by name, and a track names an artist once. */
        for (int c = 0; c < ncred; c++) {
            if (strcasecmp(cname(c), s->artist) != 0 || !sel_match(ix(cred[c].id), s))
                continue;
            out[n++] = cred[c].id;
        }
    } else {
        for (int i = 0; i < x->n; i++)
            if (sel_match(&x->t[i], s))
                out[n++] = i;
    }
    qsort(out, (size_t)n, sizeof out[0], cmp_album);
    return n;
}

/* Tracks of `artist` ("" = any) and `album` ("" = any). */
static int select_ids(const char *artist, const char *album, int *out)
{
    sel_t s = {artist, album, NULL, ""};
    return select_sel(&s, out);
}

/* The tracks of the screen's own filters (the Tracks list). */
static int select_screen(int *out)
{
    sel_t s = {f_whole == 2 ? f_by : f_whole ? "" : f_artist, f_album, f_aa_on ? f_aa : NULL, f_genre};
    return select_sel(&s, out);
}

/* The tracks the open menu is for (a whole artist, album or genre). */
static int select_menu(int *out)
{
    sel_t s = {menu_artist, menu_album, menu_aa_on ? menu_aa : NULL, menu_genre};
    return select_sel(&s, out);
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
        const idx_track_t *r = na && alb[na - 1].rep >= 0 ? ix(alb[na - 1].rep) : NULL;
        if (r && strcasecmp(r->album, t->album) == 0 &&
            strcasecmp(r->albumartist, t->albumartist) == 0) {
            alb[na - 1].count++;
            if (strcasecmp(r->artist, t->artist) != 0)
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
        /* An artist's albums start with "All songs". */
        memmove(alb + 1, alb, (size_t)nalb * sizeof alb[0]);
        alb[0] = (grp_t){-1, n, 0};
        nalb++;
    }
}

static void build_tracks(void)
{
    ntrk = select_screen(trk);
}

static int cmp_genre(const void *a, const void *b)
{
    const idx_track_t *x = ix(*(const int *)a), *y = ix(*(const int *)b);
    int c = fold_cmp(genre_of(x), genre_of(y));
    return c ? c : strcmp(x->path, y->path);
}

/* Genres by name, "Unknown genre" (untagged) with the rest. */
static void build_genres(void)
{
    const idx_t *x = index_get();
    for (int i = 0; i < x->n; i++)
        v_ids[i] = i;
    qsort(v_ids, (size_t)x->n, sizeof v_ids[0], cmp_genre);
    ngen = 0;
    for (int k = 0; k < x->n; k++) {
        const idx_track_t *t = ix(v_ids[k]);
        if (ngen && strcasecmp(genre_of(ix(gen[ngen - 1].rep)), genre_of(t)) == 0) {
            gen[ngen - 1].count++;
            if (strcasecmp(ix(v_ids[k - 1])->album, t->album) != 0)
                gen[ngen - 1].sub++;
        } else if (ngen < GEN_MAX) {
            gen[ngen++] = (grp_t){v_ids[k], 1, 1};
        }
    }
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
    like.path[0] = '\0';
    build_artists();
    build_genres();
    int n = select_ids("", "", v_ids);
    n_albums_all = group_albums(n);
    grp_t *keep = realloc(all_alb, (size_t)(n_albums_all + 1) * sizeof *keep);
    if (keep)
        memcpy(all_alb = keep, alb, (size_t)n_albums_all * sizeof *keep);
    else
        n_albums_all = 0;
    build_albums();
    build_tracks();
    search_run(1);
    clamp_cursor(&gen_cursor, &gen_top, ngen);
    clamp_cursor(&art_cursor, &art_top, nart);
    clamp_cursor(&alb_cursor, &alb_top, nalb);
    clamp_cursor(&trk_cursor, &trk_top, ntrk);
    if (scroll_pending && index_get()->n) {
        scroll_pending = 0;
        scroll_restore_current();
    }
    if (pl_wait && cur_path[0] && index_get()->n) {   /* the song began without its list */
        pl_wait = 0;
        if (pl_load(cur_path) || pl_find_folder(cur_path))
            queue_next();
    }
    dirty = 1;
}

static void open_albums(const char *artist, mode_t_ back)
{
    snprintf(f_artist, sizeof f_artist, "%s", artist);
    f_album[0] = f_genre[0] = '\0';
    f_aa_on = f_whole = 0;
    build_albums();
    alb_cursor = alb_top = 0;
    alb_back = back;
    mode = MODE_ALBUMS;
    dirty = 1;
}

/* ---- jump by letter: lists sorted by name ---- */

static const char *stor_name(int i);  /* i < 0: the marked one */

/* The name a list is sorted by, or NULL for lists in another order. */
static const char *key_at(int i)
{
    switch (mode) {
    case MODE_BROWSE:
        return nents ? ents[i].name : NULL;
    case MODE_ARTISTS:
        return nart ? cname(art[i].rep) : NULL;
    case MODE_ALBUMS:   /* all albums by name; an artist's start with "All songs" */
        return !f_artist[0] && nalb ? ix(alb[i].rep)->album : NULL;
    case MODE_GENRES:
        return ngen ? genre_of(ix(gen[i].rep)) : NULL;
    case MODE_STORAGE:
        return stor_name(i);
    default:
        return NULL;
    }
}

/* 'A'-'Z' for a letter, with an accent or not, '#' for digits and signs, 1 for other scripts. */
static int letter_of(const char *s)
{
    int c = s ? fold_first(s) : 0;
    if (c >= 'a' && c <= 'z')
        return c - 32;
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
    const char *k = c >= 0 ? key_at(c) : mode == MODE_STORAGE ? stor_name(-1) : NULL;
    return k ? letter_of(k) : 0;
}

/* ---- search: letters picked with the keys, results as you type ----
 * Every word typed must start a word of the title, artist, album or file name.
 * Accents and signs are not needed: NGOT finds "Ngọt", DONT finds "Don't". */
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
/* Artists and albums whose own name matches stand before the songs: at most
 * S_ARTISTS and S_ALBUMS, those with two songs or more (one song is a result
 * itself). The rows of the results are these, then sres[]. */
#define S_ARTISTS 2
#define S_ALBUMS 1
static struct { int album, rep, n, rank; } s_grp[S_ARTISTS + S_ALBUMS];
static int n_sgrp;

/* The keys that lead to a song after what is typed; the others are left out,
 * so the way to the next letter is short. */
static uint8_t s_live[N_PICK];
static uint8_t s_rank[IDX_MAX];      /* how good a match is: 1 best, 0 none */

static int pick_of(char c)
{
    const char *p = c ? strchr(pick_chars, c >= 'a' && c <= 'z' ? c - 32 : c) : NULL;
    return p ? (int)(p - pick_chars) : -1;
}

/* Marks the letters after w in hay, both as fold_words writes them. */
static void mark_next(const char *hay, const char *w)
{
    size_t l = strlen(w);
    int digit = w[l - 1] >= '0' && w[l - 1] <= '9';
    for (const char *p = hay; (p = strstr(p, w)) != NULL; p++) {
        char c = p[l];
        if (c == ' ') {                   /* "24K" is two words, but typed as one */
            c = p[l + 1];
            if ((c >= '0' && c <= '9') == digit)
                continue;
        }
        int k = pick_of(c);
        if (k >= 0)
            s_live[k] = 1;
    }
}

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

/* The key `step` places on from k, over the ones that lead nowhere. */
static int pick_step(int k, int step)
{
    do
        k = (k + step + N_PICK) % N_PICK;
    while (!s_live[k]);
    return k;
}

static int cmp_result(const void *a, const void *b)
{
    int i = *(const int *)a, j = *(const int *)b;
    if (s_rank[i] != s_rank[j])
        return s_rank[i] < s_rank[j] ? -1 : 1;
    int c = fold_cmp(ix(i)->title, ix(j)->title);
    return c ? c : fold_cmp(ix(i)->artist, ix(j)->artist);
}

/* 1 the whole name, 2 its start, 3 every word starts one in it, 0 no match. */
static int name_rank(const char *name, const char *whole, char (*w)[SQ_MAX * 2 + 2], int nw)
{
    char f[TAG_MAX + LIB_NAME];
    fold_words(f, sizeof f, name);
    for (int k = 0; k < nw; k++)
        if (!strstr(f, w[k]))
            return 0;
    size_t l = strlen(whole);
    return strncmp(f, whole, l) != 0 ? 3 : f[l] == '\0' || strcmp(f + l, " ") == 0 ? 1 : 2;
}

/* Keeps the best `max` of one kind in s_grp, from `first` on. */
static void grp_offer(int first, int max, int album, int rep, int n, int rank)
{
    int at = n_sgrp;
    while (at > first && (s_grp[at - 1].rank > rank || (s_grp[at - 1].rank == rank && s_grp[at - 1].n < n)))
        at--;
    if (at >= first + max)
        return;
    if (n_sgrp < first + max)
        n_sgrp++;
    memmove(&s_grp[at + 1], &s_grp[at], (size_t)(n_sgrp - at - 1) * sizeof s_grp[0]);
    s_grp[at].album = album;
    s_grp[at].rep = rep;
    s_grp[at].n = n;
    s_grp[at].rank = rank;
}

static int s_rows(void)
{
    return n_sgrp + nsres;
}

/* Fold names once per library revision. Keep the cache bounded on the V1;
 * tracks beyond the budget still use the same on-demand matching. */
#define SEARCH_POOL_BYTES (768 * 1024)
static char **search_fields;
static char *search_pool;
static size_t search_used;
static unsigned search_generation;

static void search_cache_prepare(const idx_t *idx)
{
    unsigned gen = index_generation();
    if (search_fields && search_generation == gen)
        return;
    free(search_fields);
    free(search_pool);
    search_fields = NULL;
    search_pool = NULL;
    search_used = 0;
    search_generation = gen;
    if (!idx->n)
        return;
    search_fields = calloc((size_t)idx->n * 4, sizeof *search_fields);
    search_pool = malloc(SEARCH_POOL_BYTES);
    if (!search_fields || !search_pool) {
        free(search_fields);
        free(search_pool);
        search_fields = NULL;
        search_pool = NULL;
    }
}

static void search_track_fields(int i, const idx_track_t *t,
                                char scratch[4][TAG_MAX + LIB_NAME], const char *out[4])
{
    char **cached = search_fields ? search_fields + (size_t)i * 4 : NULL;
    if (cached && cached[0]) {
        for (int j = 0; j < 4; j++)
            out[j] = cached[j];
        return;
    }
    char file[LIB_NAME];
    snprintf(file, sizeof file, "%s", base_name(t->path));
    char *dot = strrchr(file, '.');
    if (dot)
        *dot = '\0';
    const char *raw[4] = {t->title, t->artist, t->album, file};
    size_t bytes = 0;
    for (int j = 0; j < 4; j++) {
        fold_words(scratch[j], TAG_MAX + LIB_NAME, raw[j]);
        out[j] = scratch[j];
        bytes += strlen(scratch[j]) + 1;
    }
    if (!cached || bytes > SEARCH_POOL_BYTES - search_used)
        return;
    for (int j = 0; j < 4; j++) {
        size_t len = strlen(scratch[j]) + 1;
        cached[j] = search_pool + search_used;
        memcpy(cached[j], scratch[j], len);
        out[j] = cached[j];
        search_used += len;
    }
}

static void search_run(int keep_cursor)
{
    nsres = s_total = n_sgrp = 0;
    if (!keep_cursor)
        s_cursor = s_top = 0;
    const idx_t *x = index_get();
    if (sq_len)
        search_cache_prepare(x);
    static char w[SQ_MAX][SQ_MAX * 2 + 2];     /* the words typed */
    int nw = 0;
    char whole[SQ_MAX * 2 + 2];
    fold_words(whole, sizeof whole, sq);
    for (int i = 0; i < sq_len;) {
        char one[SQ_MAX + 1];
        int l = 0;
        while (i < sq_len && sq[i] == ' ')
            i++;
        while (i < sq_len && sq[i] != ' ')
            one[l++] = sq[i++];
        one[l] = '\0';
        fold_words(w[nw], sizeof w[nw], one);
        if (w[nw][0])
            nw++;
    }
    int open = nw && sq[sq_len - 1] != ' ';    /* the last word can go on */
    memset(s_live, !open, sizeof s_live);
    memset(s_rank, 0, sizeof s_rank);
    for (int i = 0; nw && i < x->n; i++) {
        const idx_track_t *t = &x->t[i];
        char scratch[4][TAG_MAX + LIB_NAME];
        const char *f[4];                     /* title, artist, album, file name */
        search_track_fields(i, t, scratch, f);
        int ok = 1, in[4] = {1, 1, 1, 1};
        for (int k = 0; ok && k < nw; k++) {
            ok = 0;
            for (int j = 0; j < 4; j++) {
                int hit = strstr(f[j], w[k]) != NULL;
                ok |= hit;
                in[j] &= hit;
            }
        }
        if (!ok)
            continue;
        s_total++;
        s_rank[i] = strncmp(f[0], whole, strlen(whole)) == 0 ? 1 : in[0] ? 2 : in[1] ? 3 : 4;
        for (int j = 0; open && j < 4; j++)
            mark_next(f[j], w[nw - 1]);
    }
    /* More than fit: the best ones. */
    for (int r = 1; r <= 4; r++)
        for (int i = 0; s_total && i < x->n && nsres < SEARCH_MAX; i++)
            if (s_rank[i] == r)
                sres[nsres++] = i;
    qsort(sres, (size_t)nsres, sizeof sres[0], cmp_result);
    if (nw && strlen(whole) > 2) {            /* " d": one letter says too little */
        int r;
        for (int i = 0; i < nart; i++)
            if (art[i].count > 1 && (r = name_rank(cname(art[i].rep), whole, w, nw)) != 0)
                grp_offer(0, S_ARTISTS, 0, i, art[i].count, r);
        int first = n_sgrp;
        for (int i = 0; all_alb && i < n_albums_all; i++) {
            const char *name = ix(all_alb[i].rep)->album;
            if (all_alb[i].count > 1 && strcmp(name, "Unknown album") != 0 &&
                (r = name_rank(name, whole, w, nw)) != 0)
                grp_offer(first, S_ALBUMS, 1, i, all_alb[i].count, r);
        }
    }
    if (!s_total)
        memset(s_live, 1, sizeof s_live);
    s_live[pick_of(' ')] = open;
    s_live[PICK_DEL] = sq_len > 0;
    s_live[PICK_OK] = sq_len > 0;
    if (!s_live[s_pick]) {        /* to the nearest letter that is left, else to OK */
        int best = PICK_OK, near = N_PICK;
        for (int k = 0; k < N_CHARS; k++) {
            int d = abs(k - s_pick);
            if (d > N_PICK - d)
                d = N_PICK - d;
            if (s_live[k] && pick_chars[k] != ' ' && d < near) {
                near = d;
                best = k;
            }
        }
        s_pick = best;
    }
    if (s_cursor >= s_rows())
        s_cursor = s_rows() > 0 ? s_rows() - 1 : 0;
    if (s_top > s_cursor)
        s_top = s_cursor;
    if (!s_rows())
        s_focus = 0;
    dirty = 1;
}

static void search_results(void)
{
    if (s_rows()) {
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

static void open_artist(const char *name, mode_t_ back);
static void open_album(const idx_track_t *r, mode_t_ back);

/* The artist or album of result row i, or NULL for a song. */
static const char *grp_name(int i)
{
    if (i >= n_sgrp)
        return NULL;
    return s_grp[i].album ? ix(all_alb[s_grp[i].rep].rep)->album : cname(art[s_grp[i].rep].rep);
}

static void search_action(action_t a)
{
    if (s_focus) {
        switch (a) {
        case ACT_NEXT:
        case ACT_PREV:
            list_move(&s_cursor, &s_top, s_rows(), rows(), a);
            break;
        case ACT_PLAYPAUSE:
            if (!s_rows())
                break;
            if (s_cursor < n_sgrp) {
                f_artist[0] = '\0';
                if (s_grp[s_cursor].album)
                    open_album(ix(all_alb[s_grp[s_cursor].rep].rep), MODE_SEARCH);
                else
                    open_artist(grp_name(s_cursor), MODE_SEARCH);
            } else if (strcmp(cur_path, sres_path(s_cursor - n_sgrp)) == 0 && engine_state() != ENG_STOPPED)
                open_now();
            else
                play_paths(sres_path, nsres, s_cursor - n_sgrp);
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
        s_pick = pick_step(s_pick, 1);
        break;
    case ACT_PREV:
        s_pick = pick_step(s_pick, -1);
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

/* The artist's albums; the songs at once when there is only one album. */
static void open_artist(const char *name, mode_t_ back)
{
    open_albums(name, back);
    if (nalb != 2 || alb[0].rep >= 0)         /* "All songs" and that one */
        return;
    f_album[0] = f_genre[0] = '\0';
    f_aa_on = f_whole = 0;
    build_tracks();
    trk_cursor = trk_top = 0;
    trk_back = back;
    mode = MODE_TRACKS;
}

/* The songs of the album of r (all of it, or f_artist's part). */
static void open_album(const idx_track_t *r, mode_t_ back)
{
    f_genre[0] = '\0';
    f_whole = 0;
    snprintf(f_album, sizeof f_album, "%s", r->album);
    snprintf(f_aa, sizeof f_aa, "%s", r->albumartist);
    f_aa_on = 1;
    build_tracks();
    trk_cursor = trk_top = 0;
    trk_back = back;
    mode = MODE_TRACKS;
    dirty = 1;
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
            open_artist(cname(art[art_cursor].rep), MODE_ARTISTS);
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
        if (alb[alb_cursor].rep >= 0) {
            open_album(ix(alb[alb_cursor].rep), MODE_ALBUMS);
            break;
        }
        f_genre[0] = f_album[0] = '\0';
        f_whole = f_aa_on = 0;
        build_tracks();
        trk_cursor = trk_top = 0;
        trk_back = MODE_ALBUMS;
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
        mode = trk_back;
        dirty = 1;
        break;
    default:
        break;
    }
}

static void genres_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
    case ACT_PREV:
        list_move(&gen_cursor, &gen_top, ngen, rows(), a);
        break;
    case ACT_PLAYPAUSE:
        if (!ngen)
            break;
        snprintf(f_genre, sizeof f_genre, "%s", genre_of(ix(gen[gen_cursor].rep)));
        f_artist[0] = f_album[0] = '\0';
        f_whole = 0;
        f_aa_on = 0;
        build_tracks();
        trk_cursor = trk_top = 0;
        trk_back = MODE_GENRES;
        mode = MODE_TRACKS;
        dirty = 1;
        break;
    case ACT_BACK:
        mode = MODE_HOME;
        dirty = 1;
        break;
    default:
        break;
    }
}

/* ---- playlists: .m3u / .m3u8 files on the card ---- */

static char m3u_files[PL_FILES][LIB_PATH];
static int nm3u, m3u_cursor, m3u_top;
static m3u_t plm;                    /* the playlist open */
static int plm_cursor, plm_top;
static char plm_name[LIB_NAME];

static void m3u_title(const char *path, char *out, unsigned size)
{
    snprintf(out, size, "%s", base_name(path));
    char *dot = strrchr(out, '.');
    if (dot && dot != out)
        *dot = '\0';
}

static void open_playlists(void)
{
    nm3u = m3u_find(root, m3u_files, PL_FILES);
    clamp_cursor(&m3u_cursor, &m3u_top, nm3u);
    mode = MODE_PLAYLISTS;
}

static const char *plm_path(int i)
{
    return m3u_path(&plm, i);
}

static void playlists_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
    case ACT_PREV:
        list_move(&m3u_cursor, &m3u_top, nm3u, rows(), a);
        break;
    case ACT_PLAYPAUSE: {
        if (!nm3u)
            break;
        int n = m3u_load(m3u_files[m3u_cursor], root, &plm);
        if (n <= 0) {
            char msg[64];
            if (n < 0)
                snprintf(msg, sizeof msg, "Can't read this playlist");
            else if (plm.missing)
                snprintf(msg, sizeof msg, "None of its %d songs are on the card", plm.missing);
            else
                snprintf(msg, sizeof msg, "This playlist is empty");
            show_toast(msg);
            break;
        }
        m3u_title(m3u_files[m3u_cursor], plm_name, sizeof plm_name);
        plm_cursor = plm_top = 0;
        mode = MODE_PLTRACKS;
        dirty = 1;
        break;
    }
    case ACT_BACK:
        mode = MODE_HOME;
        dirty = 1;
        break;
    default:
        break;
    }
}

static void pltracks_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
    case ACT_PREV:
        list_move(&plm_cursor, &plm_top, plm.n, rows(), a);
        break;
    case ACT_PLAYPAUSE:
        if (!plm.n)
            break;
        if (strcmp(cur_path, plm_path(plm_cursor)) == 0 && engine_state() != ENG_STOPPED)
            open_now();
        else
            play_paths(plm_path, plm.n, plm_cursor);
        break;
    case ACT_BACK:
        mode = MODE_PLAYLISTS;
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
        } else if (lib_is_cue(e.name)) {
            (void)ui_cue_open_path(path);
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
    if (!seek_until_ms)
        seek_from_ms = (long long)el;
    seek_until_ms = last_key_ms + SEEK_SHOW_MS;
    long long step = key_repeats < 15 ? 3000 : key_repeats < 40 ? 8000 : 20000;
    long long to = (long long)el + dir_sign * step;
    if (to < 0)
        to = 0;
    if (len && (unsigned long long)to >= len)
        to = (long long)len - 1000;
    engine_seek((unsigned long long)to);
    dirty = 1;
}

/* A skip can be a slip: Prev soon after Next goes back to the place the song
 * was left at, not to its start. */
#define UNDO_MS 10000
static struct {
    char path[LIB_PATH], next[LIB_PATH];  /* the song left, and the one that came */
    char folder[LIB_PATH];                /* played as a folder: which; "" = another list */
    int pos, from_queue, next_queued;
    unsigned long long ms;                /* where it was left; 0 = nothing to undo */
    long at;
} undo;

static int undo_in_list(void)
{
    char path[LIB_PATH];
    return pl_path(undo.pos, path, sizeof path) == 0 && strcmp(path, undo.path) == 0;
}

static int undo_ready(void)
{
    if (!undo.ms || cue_playing || now_cache - undo.at > UNDO_MS || strcmp(undo.next, cur_path) != 0)
        return 0;
    if (undo.from_queue)
        return 1;
    if (undo.folder[0] && psrc == SRC_FOLDER)
        return 1;                             /* the skip may have gone on to the next folder */
    return undo_in_list();
}

static int skip_undo(int show)
{
    if (!undo_ready())
        return 0;
    if (undo.next_queued) {
        q_insert(0, undo.next);               /* it still waits */
        queue_changed();
    }
    if (!undo.from_queue && !undo_in_list())  /* another folder, or shuffled since */
        enter_folder(undo.folder, strrchr(undo.path, '/') + 1);
    else
        pidx = undo.pos;
    off_list(undo.from_queue);
    start_at_ms = undo.ms;
    undo.ms = 0;
    start_track(undo.path, show);
    return 1;
}

/* Next (d > 0) or previous track. show: a previous track opens Now Playing
 * (the keys do; a remote command keeps the screen as it is). Returns 0 when
 * there was no next track. */
static int do_skip_show(int d, int show)
{
    now_dir = d > 0 ? 1 : -1;
    seek_until_ms = 0;
    if (cue_playing)
        return cue_skip(d) == 0;
    if (d > 0) {
        char path[LIB_PATH];
        int pos, kind = decide_next(0, path, sizeof path, &pos);
        unsigned long long el = engine_state() == ENG_STOPPED ? 0 : engine_elapsed_ms();
        char left[LIB_PATH], left_dir[LIB_PATH];
        int left_pos = pidx, left_queue = from_queue;
        snprintf(left, sizeof left, "%s", cur_path);
        snprintf(left_dir, sizeof left_dir, "%s", psrc == SRC_FOLDER ? pdir : "");
        if (!play_next_of(kind, path, pos)) {
            show_toast("End of the list");
            return 0;
        }
        if (el > 3000) {
            snprintf(undo.path, sizeof undo.path, "%s", left);
            snprintf(undo.next, sizeof undo.next, "%s", cur_path);
            snprintf(undo.folder, sizeof undo.folder, "%s", left_dir);
            undo.pos = left_pos;
            undo.from_queue = left_queue;
            undo.next_queued = kind == NX_QUEUE;
            undo.ms = el;
            undo.at = now_cache;
        } else if (now_cache - undo.at <= UNDO_MS) {
            undo.at = now_cache;   /* Next twice: the place is still kept, two Prev away */
        }
    } else {
        if (skip_undo(show))
            return 1;
        if (pidx < 0) {
            play_pos_show(0, show);   /* only queued tracks played so far */
            return 1;
        }
        /* Within the first 3 s, go to the previous track; after, restart this one. */
        if (engine_elapsed_ms() > 3000)
            play_pos_show(pidx, show);
        else if (pidx > 0)
            play_pos_show(pidx - 1, show);
        else if (opt_repeat != REP_OFF && nplist > 0)
            play_pos_show(nplist - 1, show);
        else
            play_pos_show(0, show);
    }
    return 1;
}

static void do_skip(int d)
{
    (void)do_skip_show(d, 1);
}

/* Puts cursor *cur on row i, in the middle of the screen when it was not
 * already on it. */
static void show_row(int *cur, int *tp, int n, int i)
{
    if (i < 0 || i >= n || *cur == i)
        return;
    *cur = i;
    *tp = i - rows() / 2;
    if (*tp > n - rows())
        *tp = n - rows();
    if (*tp < 0)
        *tp = 0;
}

static int row_playing(const char *(*get)(int), int n)
{
    for (int i = 0; i < n; i++)
        if (strcmp(get(i), cur_path) == 0)
            return i;
    return -1;
}

static const char *trk_path(int i)
{
    return ix(trk[i])->path;
}

static const char *fav_path(int i)
{
    return favs[i];
}

/* Leaving Now Playing for the list the music came from: on the song that
 * plays now, not the one it began with. A song from the queue is not in it. */
static void list_follow(void)
{
    if (!cur_path[0] || from_queue || cue_playing)
        return;
    switch (mode) {
    case MODE_BROWSE: {
        char folder[LIB_PATH];
        snprintf(folder, sizeof folder, "%s", cur_path);
        char *slash = strrchr(folder, '/');
        if (!slash || psrc != SRC_FOLDER)
            break;
        *slash = '\0';
        if (strcmp(folder, dir) != 0) {        /* it went on to the next folder */
            snprintf(dir, sizeof dir, "%s", folder);
            reload(NULL);
        }
        for (int i = 0; i < nents; i++)
            if (strcmp(ents[i].name, slash + 1) == 0)
                show_row(&cursor, &top, nents, i);
        break;
    }
    case MODE_TRACKS: show_row(&trk_cursor, &trk_top, ntrk, row_playing(trk_path, ntrk)); break;
    case MODE_FAVS: show_row(&fav_cursor, &fav_top, nfav, row_playing(fav_path, nfav)); break;
    case MODE_TOP: show_row(&top_cursor, &top_top, ntop, row_playing(top_path, ntop)); break;
    case MODE_RECENT: show_row(&rec_cursor, &rec_top, nrecent, row_playing(recent_path, nrecent)); break;
    case MODE_PLTRACKS: show_row(&plm_cursor, &plm_top, plm.n, row_playing(plm_path, plm.n)); break;
    case MODE_SEARCH: {
        int i = row_playing(sres_path, nsres);
        show_row(&s_cursor, &s_top, s_rows(), i < 0 ? -1 : i + n_sgrp);
        break;
    }
    default: break;
    }
}

static int like_song(void)
{
    const idx_t *x = index_get();
    if (like.n == x->n && strcmp(like.path, cur_path) == 0)
        return like.kind;
    snprintf(like.path, sizeof like.path, "%s", cur_path);
    like.n = x->n;
    like.kind = LIKE_FOLDER;
    const idx_track_t *t = index_find(cur_path);
    if (!t)
        return like.kind;
    if (strcmp(t->album, "Unknown album") != 0) {
        sel_t s = {"", t->album, t->albumartist, ""};
        if (select_sel(&s, v_ids) > 1) {
            snprintf(like.name, sizeof like.name, "%s", t->album);
            return like.kind = LIKE_ALBUM;
        }
    }
    if (strcmp(t->artist, "Unknown artist") != 0)
        for (int c = 0; c < ncred; c++)
            if (ix(cred[c].id) == t && select_ids(cname(c), "", v_ids) > 1) {
                snprintf(like.name, sizeof like.name, "%s", cname(c));
                return like.kind = LIKE_ARTIST;
            }
    return like.kind;
}

static void open_song_folder(void)
{
    char *slash = strrchr(cur_path, '/');
    if (!slash)
        return;
    snprintf(dir, sizeof dir, "%.*s", (int)(slash - cur_path), cur_path);
    reload(slash + 1);
    mode = MODE_BROWSE;
}

/* Opens it on the song. Back from there is the song again. */
static void open_like_song(void)
{
    int kind = like_song();
    const idx_track_t *t = index_find(cur_path);
    if (kind != LIKE_FOLDER && t) {
        f_genre[0] = '\0';
        /* f_artist stays: the list of albums is by it */
        f_whole = kind == LIKE_ALBUM ? 1 : 2;
        snprintf(f_by, sizeof f_by, "%s", like.name);
        snprintf(f_album, sizeof f_album, "%s", kind == LIKE_ALBUM ? t->album : "");
        snprintf(f_aa, sizeof f_aa, "%s", t->albumartist);
        f_aa_on = kind == LIKE_ALBUM;
        build_tracks();
        trk_cursor = trk_top = 0;
        show_row(&trk_cursor, &trk_top, ntrk, row_playing(trk_path, ntrk));
        /* Music from a list of tracks came from this very screen: Back from
         * the song is then the list before it, or the two would circle. */
        if (now_back == MODE_TRACKS)
            now_back = trk_back;
        trk_back = MODE_NOW;
        mode = MODE_TRACKS;
    } else {
        open_song_folder();
    }
    dirty = 1;
}

/* Controls > Back to list: where the song was picked, on the song. */
static void open_song_list(void)
{
    if (cue_playing) {
        mode = MODE_CUE;
    } else if (song_list == MODE_BROWSE) {
        open_song_folder();
    } else {
        mode = song_list;
        list_follow();
    }
    dirty = 1;
}

static const char *song_list_name(void)
{
    static char name[LIB_PATH];
    switch (cue_playing ? MODE_CUE : song_list) {
    case MODE_TRACKS: return "Songs";
    case MODE_FAVS: return "Favourites";
    case MODE_RECENT: return "History";
    case MODE_TOP: return "Most played";
    case MODE_PLTRACKS: return "Playlist";
    case MODE_SMART: return "Songs";
    case MODE_SEARCH: return "Search";
    case MODE_CUE: return "Tracks";
    default: break;
    }
    snprintf(name, sizeof name, "%s", cur_path);
    char *slash = strrchr(name, '/');
    if (slash)
        *slash = '\0';
    return base_name(name);
}

static void now_action(action_t a)
{
    if (resume_screen) {
        if (a == ACT_PLAYPAUSE) {
            resume_screen = 0;
            if (!resume_last())
                mode = MODE_HOME;
            dirty = 1;
        } else if (a == ACT_BACK) {
            resume_screen = 0;
            mode = MODE_HOME;
            dirty = 1;
        }
        return;
    }
    eng_state_t s = engine_state();
    switch (a) {
    case ACT_PLAYPAUSE:
        if (s == ENG_STOPPED) {
            if (cue_playing)
                (void)ui_cue_play_track(cue_track_idx >= 0 ? cue_track_idx : 0);
            else if (from_queue || pidx < 0)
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
        list_follow();
        dirty = 1;
        break;
    default:
        break;
    }
}

static void open_dac(void)
{
    mode = MODE_DAC;
    dirty = 1;
}

const char *ui_device_name(void)
{
    return opt_device_name;
}

int ui_set_device_name(const char *name)
{
    if (!name)
        return -1;
    char clean[32];
    size_t n = 0;
    for (const unsigned char *p = (const unsigned char *)name; *p && n + 1 < sizeof clean; p++) {
        if (*p >= 0x20 && *p <= 0x7E)
            clean[n++] = (char)*p;
    }
    while (n > 0 && clean[n - 1] == ' ')
        n--;
    clean[n] = '\0';
    const char *start = clean;
    while (*start == ' ')
        start++;
    if (!*start)
        start = V1_DEFAULT_DEVICE_NAME;
    snprintf(opt_device_name, sizeof opt_device_name, "%s", start);
    char line[40];
    snprintf(line, sizeof line, "%s\n", opt_device_name);
    (void)settings_write("device_name", line);
    dirty = 1;
    return 0;
}

/* The start screen draws before ui_init, so both read it. The key is not the
 * old "accent": every player starts on Paper once, whatever was saved there. */
static void style_load(void)
{
    int s = settings_load_int("style", UI_ACCENT_PAPER);
    ui_theme_accent = s < 0 || s >= UI_ACCENT_COUNT ? UI_ACCENT_PAPER : s;
}

int ui_accent(void)
{
    return ui_theme_accent;
}

int ui_set_accent(int accent)
{
    if (accent < 0 || accent >= UI_ACCENT_COUNT)
        return -1;
    ui_theme_accent = accent;
    (void)settings_save_int("style", ui_theme_accent);
    dirty = 1;
    return 0;
}

void ui_dac_open(void)
{
    open_dac();
}

static int run_tool(const char *prog, const char *arg);
static const char *env_or(const char *name, const char *def);
static int usb_exported(void);

/* v1-usbdisk: PLAYER_USBDISK, else the copy v1_disk.sh puts in /usr/data
 * (survives updates), else the one in our OS image. */
static const char *usbdisk_tool(void)
{
    const char *v = getenv("PLAYER_USBDISK");
    if (v && *v)
        return v;
    if (access("/usr/data/bin/v1-usbdisk", X_OK) == 0)
        return "/usr/data/bin/v1-usbdisk";
    return "/usr/bin/v1-usbdisk";
}

static int hp_music;
static void hp_to_jack(const char *why);
static void jack_take(void);
static void jack_give(void);

/* The Mac plays, the V1 sounds. Everything else that makes sound goes first, and
 * the song waits where it was. 0 when the switch has begun. */
static int usbdac_begin(void)
{
    if (usbdac_active())
        return 0;
    uk_drop();
    if (usb_state != USB_OFF) {
        show_toast("Stop USB storage first");
        return -1;
    }
    if (bt_inited && bt_dac.state != BTD_OFF && bt_dac.state != BTD_FAILED) {
        show_toast("Stop Bluetooth DAC first");
        return -1;
    }
    siggen_stop();
    save_position();
    if (hp.state != HP_OFF) {            /* else the volume keys would be theirs */
        if (hp_music)
            hp_to_jack("Headphones off");
        bthp_quit(&hp);
    }
    throwui_stop();                      /* there will be no music to send */
    jack_take();                         /* waits for the engine, fade included */
    if (jack_lent)
        jack_lent = 2;
    jack_give();
    return usbdac_start();
}

/* While the computer has the jack nothing else may write to it. */
static int dac_has_jack(void)
{
    if (!usbdac_active())
        return 0;
    show_toast("Stop USB DAC first");
    return 1;
}

static void dac_action(action_t a)
{
    usbdac_info_t u;
    usbdac_get_info(&u);
    switch (a) {
    case ACT_PLAYPAUSE:
        if (u.state == USBDAC_STARTING || u.state == USBDAC_STOPPING)
            break;
        if (!usbdac_active()) {
            (void)usbdac_begin();        /* the screen says how it goes */
        } else {
            char to[LIB_PATH];
            snprintf(to, sizeof to, "%s/Rewind", root);
            if (rw_save(to) != 0)
                show_toast(rw_poll(NULL, 0, NULL) == RW_SAVING ? "Still saving" : "Nothing was played yet");
        }
        dirty = 1;
        break;
    case ACT_BACK:
        if (u.state != USBDAC_OFF && u.state != USBDAC_FAILED && u.state != USBDAC_STOPPING)
            usbdac_stop();
        mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        dirty = 1;
        break;
    default:
        break;
    }
}

static void usb_begin(void);
static void usb_begin_iso(const v1_iso_entry_t *entry);
static void usb_end(void);

/* ---- Audio modem page ----
 * Loads custom TX messages from <root>/modem.txt (falling back to a built-in
 * default) and streams FSK audio out the 3.5 mm jack using an 8 KB symbol
 * buffer so even 240-byte payloads never pressure the V1's 64 MB RAM.
 * Receiving is not offered: the V1 has no audio input (docs/hardware.md). */
#define MODEM_TX_TEXT "Hello V1"
static modem_msg_t modem_msgs[MODEM_MAX_MSGS];
static int modem_n = 0;
static int modem_idx = 0;
static int modem_top = 0;
static int modem_from_card = 0;
static unsigned modem_tx_count = 0;
static unsigned modem_last_frames = 0;

static void modem_sync_scroll(void)
{
    int vis = TOOL_ROWS;
    if (modem_idx < modem_top)
        modem_top = modem_idx;
    if (modem_idx >= modem_top + vis)
        modem_top = modem_idx - vis + 1;
    if (modem_top < 0)
        modem_top = 0;
}

static void modem_load_messages(void)
{
    int n = modem_load_card(root, modem_msgs, MODEM_MAX_MSGS);
    if (n > 0) {
        modem_n = n;
        modem_from_card = 1;
    } else {
        memset(&modem_msgs[0], 0, sizeof modem_msgs[0]);
        snprintf(modem_msgs[0].label, sizeof modem_msgs[0].label, "Default");
        snprintf(modem_msgs[0].text, sizeof modem_msgs[0].text, "%s", MODEM_TX_TEXT);
        modem_n = 1;
        modem_from_card = 0;
    }
    if (modem_idx < 0 || modem_idx >= modem_n)
        modem_idx = 0;
    modem_sync_scroll();
}

static void open_modem(void)
{
    modem_load_messages();
    mode = MODE_MODEM;
    dirty = 1;
}

typedef struct {
    unsigned syms_written;
} modem_sink_ctx_t;

static int modem_audio_sink(const int16_t *stereo, unsigned frames, void *ctx)
{
    modem_sink_ctx_t *sc = (modem_sink_ctx_t *)ctx;
#ifdef PLAYER_ALSA
    (void)sc;
    return audio_write(stereo, frames);
#else
    /* Host build: emit the first two symbols to audio_write so host peak
     * checks see real FSK output without sleeping 10+ s on long frames. */
    if (sc->syms_written < 2u) {
        sc->syms_written++;
        return audio_write(stereo, frames);
    }
    return 0;
#endif
}

/* A tool wants to be heard: the song leaves the jack, and is told to go on by
 * jack_give(). The engine stops on its own thread, after a fade: waited for, or
 * both would write. */
static void jack_take(void)
{
    eng_state_t st = engine_state();
    jack_lent = !cur_path[0] || cue_playing || st == ENG_STOPPED ? 0 : st == ENG_PLAYING ? 1 : 2;
    jack_ms = engine_elapsed_ms();
    if (st != ENG_STOPPED) {
        save_position();
        engine_halt();
        for (int i = 0; i < 400 && engine_state() != ENG_STOPPED; i++)
            usleep(5000);
    }
    audio_close();
}

/* The song goes on where it was; one that was paused waits there for Play. */
static void jack_give(void)
{
    int was = jack_lent;
    jack_lent = 0;
    if (was == 1) {
        start_at_ms = jack_ms;
        start_track(cur_path, 0);
    } else if (was == 2) {
        snprintf(resume_path, sizeof resume_path, "%s", cur_path);
        resume_ms = jack_ms;
    }
}

static int modem_tx_(void)
{
    if (modem_n <= 0)
        modem_load_messages();
    const modem_msg_t *m = &modem_msgs[modem_idx];
    unsigned len = (unsigned)strlen(m->text);
    if (len == 0 || len > MODEM_MAX_PAYLOAD) {
        show_toast("That message is empty");
        return -1;
    }
    modem_cfg_t c;
    modem_default_cfg(&c);
    if (audio_open(c.rate, 2) != 0) {
        show_toast("Audio busy");
        return -1;
    }
    modem_sink_ctx_t sctx = {0};
    unsigned written = modem_modulate_stream(&c, (const uint8_t *)m->text, len,
                                             modem_audio_sink, &sctx);
    audio_close();
    if (written == 0) {
        show_toast("Could not send it");
        return -1;
    }
    modem_tx_count++;
    modem_last_frames = written;
    {
        char msg[48];
        snprintf(msg, sizeof msg, "Sent: %.24s", m->label);
        show_toast(msg);
    }
    dirty = 1;
    return 0;
}

static int modem_tx(void)
{
    if (dac_has_jack())
        return -1;
    siggen_stop();
    jack_take();
    int rc = modem_tx_();
    jack_give();
    return rc;
}

static void modem_action(action_t a)
{
    if (modem_n <= 0)
        modem_load_messages();
    switch (a) {
    case ACT_NEXT:
        if (modem_n > 1) {
            modem_idx = (modem_idx + 1) % modem_n;
            modem_sync_scroll();
            dirty = 1;
        }
        break;
    case ACT_PREV:
        if (modem_n > 1) {
            modem_idx = (modem_idx + modem_n - 1) % modem_n;
            modem_sync_scroll();
            dirty = 1;
        }
        break;
    case ACT_PLAYPAUSE:
        (void)modem_tx();
        break;
    case ACT_BACK:
        mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        dirty = 1;
        break;
    default:
        break;
    }
}

void ui_modem_open(void) { home_group = -1; open_modem(); }

int ui_modem_reload(void)
{
    modem_load_messages();
    dirty = 1;
    return modem_n;
}

int ui_modem_count(void)
{
    if (modem_n <= 0)
        modem_load_messages();
    return modem_n;
}

int ui_modem_from_card(void)
{
    if (modem_n <= 0)
        modem_load_messages();
    return modem_from_card;
}

int ui_modem_select(int idx)
{
    if (modem_n <= 0)
        modem_load_messages();
    if (idx < 0 || idx >= modem_n)
        return -1;
    modem_idx = idx;
    modem_sync_scroll();
    dirty = 1;
    return 0;
}

int ui_modem_tx(void) { return modem_tx(); }

void ui_modem_status(int *idx, int *count, int *from_card,
                     unsigned *tx_count, unsigned *last_frames,
                     char *label, size_t lcap, char *text, size_t tcap)
{
    if (modem_n <= 0)
        modem_load_messages();
    if (idx) *idx = modem_idx;
    if (count) *count = modem_n;
    if (from_card) *from_card = modem_from_card;
    if (tx_count) *tx_count = modem_tx_count;
    if (last_frames) *last_frames = modem_last_frames;
    if (label && lcap) snprintf(label, lcap, "%s", modem_msgs[modem_idx].label);
    if (text && tcap) snprintf(text, tcap, "%s", modem_msgs[modem_idx].text);
}

/* ---- Audio-to-IR Remote Blaster page ----
 * Drives a passive anti-parallel dual-IR LED 3.5 mm plug using inverted-phase
 * stereo bursts (L = +sin, R = -sin -> 36/38/40 kHz optical pulse rate at 2x
 * differential drive, zero extra hardware) across a 24-code TV & Projector library,
 * TV-B-Gone Power-Off Sweep, and Flipper Zero .ir files from /card/ir/. */
#define IR_CUSTOM_MAX 32
static v1_ir_cat_t ir_cat = V1_IR_CAT_ALL;
static int ir_cursor = 3;       /* 0 = Library filter, 1 = Carrier PCM, 2 = Power Sweep, 3.. = presets */
static int ir_top = 0;
static int ir_preset_idx = 0;   /* 0..builtin-1 = built-in; builtin..builtin+custom-1 = card .ir */
static unsigned ir_rate = 48000u;
static unsigned ir_tx_count = 0;
static unsigned ir_last_frames = 0;
static int ir_last_idx = -1;
static v1_ir_custom_t ir_custom[IR_CUSTOM_MAX];
static int ir_custom_n = 0;
static int ir_scene_page = 0, ir_scene_cursor = 0;

/* AV scenes use only the named, built-in TV/projector commands. */
typedef struct {
    const char *name;
    const char *keys[3];
    int count;
} ir_scene_t;
static const ir_scene_t ir_scenes[] = {
    {"LG quieter", {"LG TV Vol -", "LG TV Vol -", "LG TV Vol -"}, 3},
    {"LG louder", {"LG TV Vol +", "LG TV Vol +", "LG TV Vol +"}, 3},
    {"Samsung source + mute", {"Samsung Source", "Samsung Mute"}, 2},
    {"Epson source + mute", {"Epson Source", "Epson AV Mute"}, 2},
};
#define IR_SCENE_N ((int)(sizeof ir_scenes / sizeof ir_scenes[0]))

static int ir_total_presets(void)
{
    return v1_ir_preset_count() + ir_custom_n;
}

static int ir_get_preset_any(int global_idx, v1_ir_preset_t *out)
{
    if (!out || global_idx < 0)
        return 0;
    int builtin = v1_ir_preset_count();
    if (global_idx < builtin) {
        const v1_ir_preset_t *p = v1_ir_preset_get(global_idx);
        if (!p) return 0;
        *out = *p;
        return 1;
    }
    int cidx = global_idx - builtin;
    if (cidx >= 0 && cidx < ir_custom_n) {
        v1_ir_custom_as_preset(&ir_custom[cidx], out);
        return 1;
    }
    return 0;
}

static int ir_count_in_cat_all(v1_ir_cat_t cat)
{
    int total = ir_total_presets();
    if (cat == V1_IR_CAT_ALL)
        return total;
    int count = 0;
    for (int i = 0; i < total; i++) {
        v1_ir_preset_t p;
        if (ir_get_preset_any(i, &p) && p.category == cat)
            count++;
    }
    return count;
}

static int ir_index_in_cat_all(v1_ir_cat_t cat, int pos)
{
    if (pos < 0)
        return -1;
    int total = ir_total_presets();
    if (cat == V1_IR_CAT_ALL)
        return pos < total ? pos : -1;
    int seen = 0;
    for (int i = 0; i < total; i++) {
        v1_ir_preset_t p;
        if (ir_get_preset_any(i, &p) && p.category == cat) {
            if (seen == pos)
                return i;
            seen++;
        }
    }
    return -1;
}

static int ir_total_rows(void) { return 4 + ir_count_in_cat_all(ir_cat); }
static int ir_scene_row(void) { return 3 + ir_count_in_cat_all(ir_cat); }

static int ir_find_pos_in_cat(v1_ir_cat_t cat, int global_idx)
{
    int n = ir_count_in_cat_all(cat);
    for (int i = 0; i < n; i++) {
        if (ir_index_in_cat_all(cat, i) == global_idx)
            return i;
    }
    return -1;
}

static void ir_sync_scroll(void)
{
    int vis = TOOL_ROWS;
    if (ir_cursor < ir_top)
        ir_top = ir_cursor;
    if (ir_cursor >= ir_top + vis)
        ir_top = ir_cursor - vis + 1;
    if (ir_top < 0)
        ir_top = 0;
}

static void ir_reload_custom(void)
{
    ir_custom_n = v1_ir_load_card_dir(root, ir_custom, IR_CUSTOM_MAX);
}

static void open_ir(void)
{
    ir_scene_page = 0;
    ir_reload_custom();
    if (ir_preset_idx < 0 || ir_preset_idx >= ir_total_presets())
        ir_preset_idx = 0;
    int pos = ir_find_pos_in_cat(ir_cat, ir_preset_idx);
    if (pos < 0) {
        ir_cat = V1_IR_CAT_ALL;
        pos = ir_preset_idx;
    }
    if (ir_cursor < 0 || ir_cursor >= ir_total_rows())
        ir_cursor = 3 + pos;
    ir_sync_scroll();
    mode = MODE_IR;
    dirty = 1;
}

static int ir_tx_one(const v1_ir_preset_t *p, int global_idx, int show_msg)
{
    siggen_stop();
    if (!p)
        return -1;
    unsigned cap = v1_ir_preset_frames(p, ir_rate);
    if (cap == 0) {
        if (show_msg) show_toast("That sound rate does not work");
        return -1;
    }
    int16_t *st = calloc((size_t)cap * 2u, sizeof *st);
    if (!st) {
        if (show_msg) show_toast("Out of memory");
        return -1;
    }
    unsigned written = v1_ir_modulate_preset(p, ir_rate, st, cap);
    if (written == 0) {
        free(st);
        if (show_msg) show_toast("Could not make that code");
        return -1;
    }
    if (audio_open(ir_rate, 2) != 0) {
        free(st);
        if (show_msg) show_toast("Audio busy");
        return -1;
    }
    audio_write(st, written);
    audio_close();
    free(st);

    ir_tx_count++;
    ir_last_frames = written;
    ir_last_idx = global_idx;
    if (show_msg) {
        char msg[48];
        snprintf(msg, sizeof msg, "Sent: %.32s", p->name);
        show_toast(msg);
    }
    return 0;
}

static int ir_tx_(void)
{
    v1_ir_preset_t p;
    if (!ir_get_preset_any(ir_preset_idx, &p))
        return -1;
    int rc = ir_tx_one(&p, ir_preset_idx, 1);
    dirty = 1;
    return rc;
}

static int ir_tx(void)
{
    if (dac_has_jack())
        return -1;
    siggen_stop();
    jack_take();
    int rc = ir_tx_();
    jack_give();
    return rc;
}

static int ir_sweep_tx_(v1_ir_cat_t cat)
{
    int sent = 0;
    unsigned total_frames = 0;
    int total = ir_total_presets();
    for (int i = 0; i < total; i++) {
        v1_ir_preset_t p;
        if (!ir_get_preset_any(i, &p))
            continue;
        if (cat != V1_IR_CAT_ALL && p.category != cat)
            continue;
        if (!v1_ir_is_power_preset(&p))
            continue;
        if (ir_tx_one(&p, i, 0) != 0)
            break;
        total_frames += ir_last_frames;
        sent++;
    }
    if (sent == 0) {
        show_toast("No power keys in this list");
        return -1;
    }
    ir_last_frames = total_frames;
    {
        char msg[48];
        snprintf(msg, sizeof msg, "Sent %d power keys", sent);
        show_toast(msg);
    }
    dirty = 1;
    return sent;
}

static int ir_sweep_tx(v1_ir_cat_t cat)
{
    if (dac_has_jack())
        return -1;
    siggen_stop();
    jack_take();
    int rc = ir_sweep_tx_(cat);
    jack_give();
    return rc;
}

static const char *ir_cat_text(void)
{
    return ir_cat == V1_IR_CAT_TV ? "TVs" : ir_cat == V1_IR_CAT_PROJ ? "Projectors" : "All";
}

static void ir_scene_send(int scene)
{
    if (scene < 0 || scene >= IR_SCENE_N || dac_has_jack())
        return;
    const ir_scene_t *s = &ir_scenes[scene];
    int sent = 0;
    siggen_stop();
    jack_take();
    for (int k = 0; k < s->count; k++) {
        const v1_ir_preset_t *p = NULL;
        for (int i = 0; i < v1_ir_preset_count(); i++) {
            const v1_ir_preset_t *candidate = v1_ir_preset_get(i);
            if (candidate && strcmp(candidate->name, s->keys[k]) == 0) {
                p = candidate;
                break;
            }
        }
        if (!p || ir_tx_one(p, -1, 0) != 0)
            break;
        sent++;
        if (k + 1 < s->count)
            usleep(250000);
    }
    jack_give();
    char msg[48];
    snprintf(msg, sizeof msg, "Scene: %d/%d commands sent", sent, s->count);
    show_toast(msg);
    dirty = 1;
}

static void ir_action(action_t a)
{
    if (ir_scene_page) {
        if (a == ACT_NEXT)
            ir_scene_cursor = (ir_scene_cursor + 1) % IR_SCENE_N;
        else if (a == ACT_PREV)
            ir_scene_cursor = (ir_scene_cursor + IR_SCENE_N - 1) % IR_SCENE_N;
        else if (a == ACT_PLAYPAUSE)
            ir_scene_send(ir_scene_cursor);
        else if (a == ACT_BACK)
            ir_scene_page = 0;
        dirty = 1;
        return;
    }
    int total = ir_total_rows();
    switch (a) {
    case ACT_NEXT:
        ir_cursor = (ir_cursor + 1) % total;
        if (ir_cursor >= 3) {
            int g = ir_index_in_cat_all(ir_cat, ir_cursor - 3);
            if (g >= 0)
                ir_preset_idx = g;
        }
        ir_sync_scroll();
        dirty = 1;
        break;
    case ACT_PREV:
        ir_cursor = (ir_cursor + total - 1) % total;
        if (ir_cursor >= 3) {
            int g = ir_index_in_cat_all(ir_cat, ir_cursor - 3);
            if (g >= 0)
                ir_preset_idx = g;
        }
        ir_sync_scroll();
        dirty = 1;
        break;
    case ACT_PLAYPAUSE:
        if (ir_cursor == 0) {
            ir_cat = (v1_ir_cat_t)(((int)ir_cat + 1) % 3);
            if (ir_find_pos_in_cat(ir_cat, ir_preset_idx) < 0) {
                int first = ir_index_in_cat_all(ir_cat, 0);
                if (first >= 0)
                    ir_preset_idx = first;
            }
            ir_top = 0;
            {
                char msg[40];
                snprintf(msg, sizeof msg, "%s: %d codes", ir_cat_text(), ir_count_in_cat_all(ir_cat));
                show_toast(msg);
            }
            dirty = 1;
        } else if (ir_cursor == 1) {
            ir_rate = (ir_rate == 48000u) ? 96000u : 48000u;
            show_toast(ir_rate == 96000u ? "Sound rate: 96 kHz" : "Sound rate: 48 kHz");
            dirty = 1;
        } else if (ir_cursor == 2) {
            (void)ir_sweep_tx(ir_cat);
        } else if (ir_cursor == ir_scene_row()) {
            ir_scene_page = 1;
            dirty = 1;
        } else {
            int g = ir_index_in_cat_all(ir_cat, ir_cursor - 3);
            if (g >= 0)
                ir_preset_idx = g;
            (void)ir_tx();
        }
        break;
    case ACT_BACK:
        mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        dirty = 1;
        break;
    default:
        break;
    }
}

void ui_ir_open(void) { home_group = -1; open_ir(); }

int ui_ir_reload_custom(void)
{
    ir_reload_custom();
    dirty = 1;
    return ir_custom_n;
}

int ui_ir_custom_count(void) { return ir_custom_n; }
int ui_ir_total_count(void) { return ir_total_presets(); }

int ui_ir_get_custom_info(int cidx, char *name, size_t ncap, char *proto, size_t pcap,
                          unsigned *addr, unsigned *cmd, int *cat)
{
    if (cidx < 0 || cidx >= ir_custom_n)
        return -1;
    const v1_ir_custom_t *c = &ir_custom[cidx];
    if (name && ncap) snprintf(name, ncap, "%s", c->name);
    if (proto && pcap) snprintf(proto, pcap, "%s", v1_ir_proto_name(c->proto));
    if (addr) *addr = c->address;
    if (cmd) *cmd = c->command;
    if (cat) *cat = (int)c->category;
    return 0;
}

int ui_ir_set_cat(int cat)
{
    if (cat < 0 || cat > 2)
        return -1;
    ir_cat = (v1_ir_cat_t)cat;
    int pos = ir_find_pos_in_cat(ir_cat, ir_preset_idx);
    if (pos < 0) {
        int first = ir_index_in_cat_all(ir_cat, 0);
        if (first >= 0) {
            ir_preset_idx = first;
            pos = 0;
        }
    }
    ir_cursor = (pos >= 0) ? (3 + pos) : 0;
    ir_top = 0;
    ir_sync_scroll();
    dirty = 1;
    return 0;
}

int ui_ir_cat(void) { return (int)ir_cat; }

int ui_ir_select(int idx)
{
    if (idx < 0 || idx >= ir_total_presets())
        return -1;
    ir_preset_idx = idx;
    int pos = ir_find_pos_in_cat(ir_cat, idx);
    if (pos < 0) {
        ir_cat = V1_IR_CAT_ALL;
        pos = idx;
    }
    ir_cursor = 3 + pos;
    ir_sync_scroll();
    dirty = 1;
    return 0;
}

int ui_ir_set_rate(unsigned rate_hz)
{
    if (rate_hz != 48000u && rate_hz != 96000u)
        return -1;
    ir_rate = rate_hz;
    dirty = 1;
    return 0;
}

int ui_ir_blast(void)
{
    return ir_tx();
}

int ui_ir_sweep(int cat)
{
    v1_ir_cat_t target = (cat < 0 || cat > 2) ? ir_cat : (v1_ir_cat_t)cat;
    return ir_sweep_tx(target);
}

void ui_ir_status(int *preset_idx, unsigned *rate_hz,
                  unsigned *tx_count, unsigned *last_frames)
{
    if (preset_idx)  *preset_idx  = ir_preset_idx;
    if (rate_hz)     *rate_hz     = ir_rate;
    if (tx_count)    *tx_count    = ir_tx_count;
    if (last_frames) *last_frames = ir_last_frames;
}

/* ---- Audio Lab Signal & Sweep Generator (Tools > SigGen) ---- */
static const unsigned sig_freqs[] = { 100u, 440u, 1000u, 5000u, 10000u };
static const int sig_amps[] = { 8192, 16384, 23170 };
static const char *const sig_level_names[] = { "-12 dB", "-6 dB", "-3 dB" };
static const char *const sig_wave_names[] = { "Sine", "Square", "Pink noise", "Sweep" };
static v1_sig_wave_t sig_wave = V1_SIG_SINE;
static int sig_freq_idx = 2;    /* 1000 Hz default */
static int sig_invert_r = 0;    /* 0 = In-Phase (L=R), 1 = Inverted (L=-R) */
static int sig_level_idx = 0;   /* -12 dBFS */
static int sig_cursor = 0;      /* 0=Wave, 1=Freq, 2=Phase, 3=Level, 4=Tone Output */
static unsigned sig_tx_count = 0;
static unsigned sig_last_frames = 0;
static pthread_mutex_t sig_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_t sig_thread;
static int sig_thread_alive = 0;
static int sig_running = 0;
static int sig_stop_req = 0;
static unsigned sig_gen_ver = 0;
static long sig_last_draw_ms = 0;

static void *siggen_thread_fn(void *arg)
{
    (void)arg;
    const unsigned rate = 48000u;
    const unsigned chunk_frames = 1024u;
    int16_t chunk[1024 * 2];

    v1_siggen_t g;
    unsigned seen_ver;
    v1_sig_wave_t cur_wave;

    pthread_mutex_lock(&sig_mu);
    cur_wave = sig_wave;
    v1_siggen_init(&g, sig_wave, rate, sig_freqs[sig_freq_idx], sig_amps[sig_level_idx]);
    v1_siggen_set_phase_invert(&g, sig_invert_r);
    if (sig_wave == V1_SIG_SWEEP)
        v1_siggen_set_sweep(&g, 20u, 20000u, 2000u);
    seen_ver = sig_gen_ver;
    pthread_mutex_unlock(&sig_mu);

    for (;;) {
        pthread_mutex_lock(&sig_mu);
        if (sig_stop_req) {
            pthread_mutex_unlock(&sig_mu);
            break;
        }
        if (sig_gen_ver != seen_ver) {
            v1_sig_wave_t nw = sig_wave;
            unsigned nf = sig_freqs[sig_freq_idx];
            int na = sig_amps[sig_level_idx];
            int ni = sig_invert_r;
            seen_ver = sig_gen_ver;
            pthread_mutex_unlock(&sig_mu);

            g.wave = nw;
            g.freq_hz = nf;
            g.amp = na;
            v1_siggen_set_phase_invert(&g, ni);
            if (nw == V1_SIG_SWEEP && cur_wave != V1_SIG_SWEEP)
                v1_siggen_set_sweep(&g, 20u, 20000u, 2000u);
            cur_wave = nw;
        } else {
            pthread_mutex_unlock(&sig_mu);
        }

        v1_siggen_fill(&g, chunk, chunk_frames);
        if (audio_write(chunk, chunk_frames) != 0)
            break;

        pthread_mutex_lock(&sig_mu);
        sig_last_frames += chunk_frames;
        pthread_mutex_unlock(&sig_mu);
    }

    audio_close();
    pthread_mutex_lock(&sig_mu);
    sig_running = 0;
    pthread_mutex_unlock(&sig_mu);
    return NULL;
}

static void siggen_stop(void)
{
    if (!sig_thread_alive)
        return;
    pthread_mutex_lock(&sig_mu);
    sig_stop_req = 1;
    pthread_mutex_unlock(&sig_mu);
    (void)pthread_join(sig_thread, NULL);
    sig_thread_alive = 0;
    pthread_mutex_lock(&sig_mu);
    sig_running = 0;
    sig_stop_req = 0;
    pthread_mutex_unlock(&sig_mu);
    jack_give();
    dirty = 1;
}

static int siggen_start(void)
{
    if (dac_has_jack())
        return -1;
    if (sig_thread_alive) {
        pthread_mutex_lock(&sig_mu);
        int alive = sig_running;
        pthread_mutex_unlock(&sig_mu);
        if (alive)
            return 0;
        siggen_stop();
    }
    jack_take();
    if (audio_open(48000u, 2) != 0) {
        jack_give();
        show_toast("Audio busy");
        return -1;
    }
    pthread_mutex_lock(&sig_mu);
    sig_stop_req = 0;
    sig_last_frames = 0;
    sig_tx_count++;
    sig_running = 1;
    pthread_mutex_unlock(&sig_mu);

    if (pthread_create(&sig_thread, NULL, siggen_thread_fn, NULL) != 0) {
        pthread_mutex_lock(&sig_mu);
        sig_running = 0;
        pthread_mutex_unlock(&sig_mu);
        audio_close();
        jack_give();
        show_toast("The tone did not start");
        return -1;
    }
    sig_thread_alive = 1;
    sig_last_draw_ms = now_cache;
    {
        char msg[48];
        snprintf(msg, sizeof msg, "%s on", sig_wave_names[sig_wave]);
        show_toast(msg);
    }
    dirty = 1;
    return 0;
}

static void open_siggen(void)
{
    mode = MODE_SIGGEN;
    dirty = 1;
}

static int siggen_emit_burst_(void)
{
    siggen_stop();
    const unsigned rate = 48000u;
    const unsigned frames = (sig_wave == V1_SIG_SWEEP) ? 24000u : 12000u;
    int16_t *st = calloc((size_t)frames * 2u, sizeof *st);
    if (!st) {
        show_toast("Out of memory");
        return -1;
    }
    v1_siggen_t g;
    v1_siggen_init(&g, sig_wave, rate, sig_freqs[sig_freq_idx], sig_amps[sig_level_idx]);
    v1_siggen_set_phase_invert(&g, sig_invert_r);
    if (sig_wave == V1_SIG_SWEEP)
        v1_siggen_set_sweep(&g, 20u, 20000u, 500u);
    v1_siggen_fill(&g, st, frames);
    if (audio_open(rate, 2) != 0) {
        free(st);
        show_toast("Audio busy");
        return -1;
    }
    audio_write(st, frames);
    audio_close();
    free(st);
    pthread_mutex_lock(&sig_mu);
    sig_tx_count++;
    sig_last_frames = frames;
    pthread_mutex_unlock(&sig_mu);
    {
        char msg[48];
        snprintf(msg, sizeof msg, "%s sent", sig_wave_names[sig_wave]);
        show_toast(msg);
    }
    dirty = 1;
    return 0;
}

static int siggen_emit_burst(void)
{
    if (dac_has_jack())
        return -1;
    siggen_stop();
    jack_take();
    int rc = siggen_emit_burst_();
    jack_give();
    return rc;
}

static void siggen_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
        sig_cursor = (sig_cursor + 1) % 5;
        dirty = 1;
        break;
    case ACT_PREV:
        sig_cursor = (sig_cursor + 4) % 5;
        dirty = 1;
        break;
    case ACT_PLAYPAUSE:
        if (sig_cursor == 0) {
            pthread_mutex_lock(&sig_mu);
            sig_wave = (v1_sig_wave_t)(((int)sig_wave + 1) % 4);
            sig_gen_ver++;
            pthread_mutex_unlock(&sig_mu);
            dirty = 1;
        } else if (sig_cursor == 1) {
            pthread_mutex_lock(&sig_mu);
            sig_freq_idx = (sig_freq_idx + 1) % (int)(sizeof sig_freqs / sizeof sig_freqs[0]);
            sig_gen_ver++;
            pthread_mutex_unlock(&sig_mu);
            dirty = 1;
        } else if (sig_cursor == 2) {
            static const char *const ch_toast[4] = {
                "Both sides the same",
                "Right side flipped",
                "Left side only",
                "Right side only"
            };
            pthread_mutex_lock(&sig_mu);
            sig_invert_r = (sig_invert_r + 1) % 4;
            sig_gen_ver++;
            int ir = sig_invert_r;
            pthread_mutex_unlock(&sig_mu);
            show_toast(ch_toast[ir]);
            dirty = 1;
        } else if (sig_cursor == 3) {
            pthread_mutex_lock(&sig_mu);
            sig_level_idx = (sig_level_idx + 1) % 3;
            sig_gen_ver++;
            pthread_mutex_unlock(&sig_mu);
            dirty = 1;
        } else {
            if (ui_siggen_running()) {
                siggen_stop();
                show_toast("Tone off");
            } else {
                (void)siggen_start();
            }
        }
        break;
    case ACT_BACK:
        siggen_stop();
        mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        dirty = 1;
        break;
    default:
        break;
    }
}

void ui_siggen_open(void) { home_group = -1; open_siggen(); }

int ui_siggen_config(int wave, unsigned freq_hz, int invert_r, int level_idx)
{
    pthread_mutex_lock(&sig_mu);
    if (wave >= 0 && wave <= 3)
        sig_wave = (v1_sig_wave_t)wave;
    if (freq_hz > 0) {
        int best = 0;
        unsigned best_d = 0xFFFFFFFFu;
        for (int i = 0; i < (int)(sizeof sig_freqs / sizeof sig_freqs[0]); i++) {
            unsigned d = freq_hz > sig_freqs[i] ? (freq_hz - sig_freqs[i]) : (sig_freqs[i] - freq_hz);
            if (d < best_d) { best_d = d; best = i; }
        }
        sig_freq_idx = best;
    }
    if (invert_r >= 0 && invert_r <= 3)
        sig_invert_r = invert_r;
    if (level_idx >= 0 && level_idx < 3)
        sig_level_idx = level_idx;
    sig_gen_ver++;
    pthread_mutex_unlock(&sig_mu);
    dirty = 1;
    return 0;
}

int ui_siggen_start(void) { return siggen_start(); }

void ui_siggen_stop(void) { siggen_stop(); }

int ui_siggen_running(void)
{
    pthread_mutex_lock(&sig_mu);
    int r = sig_running;
    pthread_mutex_unlock(&sig_mu);
    return r;
}

int ui_siggen_burst(void) { return siggen_emit_burst(); }

void ui_siggen_status(int *wave, unsigned *freq_hz, int *invert_r,
                      int *level_idx, unsigned *tx_count, unsigned *last_frames)
{
    pthread_mutex_lock(&sig_mu);
    if (wave) *wave = (int)sig_wave;
    if (freq_hz) *freq_hz = sig_freqs[sig_freq_idx];
    if (invert_r) *invert_r = sig_invert_r;
    if (level_idx) *level_idx = sig_level_idx;
    if (tx_count) *tx_count = sig_tx_count;
    if (last_frames) *last_frames = sig_last_frames;
    pthread_mutex_unlock(&sig_mu);
}

/* ---- Offline RFC 6238 TOTP 2FA Vault & Scannable QR Screen (Tools > Vault) ---- */
static const v1_vault_entry_t vault_demo_entries[] = {
    { "GitHub Ops",   "A sample account", "JBSWY3DPEHPK3PXP",
      "Lab Wi-Fi QR", "WIFI:T:WPA;S:V1-AudioLab;P:CS43131-V1;;" },
    { "Lab SSH Root", "A sample account", "GEZDGNBVGY3TQOJQ",
      "V1 SSH Key QR", "ssh-ed25519 v1@10.66.0.1" },
    { "HomeLab VPN",  "A sample account", "MFRGGZDFMZTWQ2LK",
      "To add it to a phone", "otpauth://totp/V1:Ops?secret=JBSWY3DPEHPK3PXP" },
};
#define N_VAULT_DEMO ((int)(sizeof vault_demo_entries / sizeof vault_demo_entries[0]))

static v1_vault_entry_t vault_entries[KS_MAX];
static ks_entry_t vault_login[KS_MAX];   /* the same, as they are typed */
static int vault_step;                   /* what the next Play types */
static int vault_due;                    /* Play came with a code about to end: the next one is typed */
static int vault_n = 0;
static int vault_from_card = 0;
static int vault_idx = 0;
static int vault_qr = 0;
static int64_t vault_drawn_sec = 0;
#define VAULT_LATE_S 4                   /* a code that ends sooner is not typed */
static int vault_clock_override_on = 0;
static int64_t vault_clock_override_sec = 0;

/* What the card has: logins.txt, then vault.txt. */
static int vault_card(ks_entry_t *out)
{
    static char text[KS_TEXT_MAX];
    static const char *const file[] = {"logins.txt", "vault.txt"};
    char path[LIB_PATH];
    int n = 0;
    for (int i = 0; root[0] && i < 2; i++) {
        snprintf(path, sizeof path, "%s/%s", root, file[i]);
        FILE *f = fopen(path, "rb");
        if (!f)
            continue;
        size_t k = fread(text, 1, sizeof text - 1, f);
        fclose(f);
        text[k] = '\0';
        n += ks_parse(text, i, out, n, KS_MAX);
    }
    ks_wipe(text, sizeof text);
    return n;
}

static int vault_card_has(void)
{
    char p[LIB_PATH];
    snprintf(p, sizeof p, "%s/logins.txt", root);
    if (access(p, F_OK) == 0)
        return 1;
    snprintf(p, sizeof p, "%s/vault.txt", root);
    return access(p, F_OK) == 0;
}

/* Zeros over them, then gone. A card may keep an old copy where nobody can reach it
 * without tools; the guide says so. */
static int vault_card_erase(void)
{
    static const char *const file[] = {"logins.txt", "vault.txt"};
    int rc = 0;
    for (int i = 0; i < 2; i++) {
        char p[LIB_PATH], z[512] = {0};
        struct stat st;
        snprintf(p, sizeof p, "%s/%s", root, file[i]);
        if (stat(p, &st) != 0)
            continue;
        FILE *f = fopen(p, "r+b");
        for (long k = 0; f && k < (long)st.st_size; k += (long)sizeof z)
            if (fwrite(z, 1, sizeof z, f) != sizeof z)
                rc = -1;
        if (!f || fflush(f) != 0 || fsync(fileno(f)) != 0)
            rc = -1;
        if (f)
            fclose(f);
        if (unlink(p) != 0)
            rc = -1;
    }
    return rc;
}

static void vault_load_entries(void)
{
    vault_from_card = 0;
    vault_n = 0;
    for (const ks_entry_t *e; (e = safe_get(vault_n)) != NULL; vault_n++)
        vault_login[vault_n] = *e;
    vault_from_card = vault_n > 0;
    if (!vault_n && (vault_n = vault_card(vault_login)) > 0)      /* a safe may hold only passkeys */
        vault_from_card = 1;
    for (int i = 0; i < vault_n; i++) {       /* the QR and all that comes with a code */
        char line[200];
        const ks_entry_t *e = &vault_login[i];
        snprintf(line, sizeof line, "%s | %s | %.23s", e->name, e->secret[0] ? e->secret : "AA", e->user);
        if (v1_vault_parse(line, &vault_entries[i], 1) != 1) {
            memset(&vault_entries[i], 0, sizeof vault_entries[i]);
            snprintf(vault_entries[i].label, sizeof vault_entries[i].label, "%s", e->name);
        }
        if (!e->secret[0])
            vault_entries[i].b32_secret[0] = vault_entries[i].qr_payload[0] = '\0';
        ks_wipe(line, sizeof line);
    }
    if (!vault_from_card) {
        memset(vault_login, 0, sizeof vault_login);
        for (vault_n = 0; vault_n < N_VAULT_DEMO; vault_n++) {
            vault_entries[vault_n] = vault_demo_entries[vault_n];
            snprintf(vault_login[vault_n].name, sizeof vault_login[0].name, "%s", vault_entries[vault_n].label);
            snprintf(vault_login[vault_n].secret, sizeof vault_login[0].secret, "%s", vault_entries[vault_n].b32_secret);
        }
    }
    if (vault_idx < 0 || vault_idx >= vault_n)
        vault_idx = 0;
    vault_step = vault_due = 0;
}

static int64_t vault_now_sec(void)
{
    if (vault_clock_override_on)
        return vault_clock_override_sec;
    return (int64_t)time(NULL);
}

static void vault_compute(int idx, int *out_code, int *out_rem, int *out_synced)
{
    if (vault_n <= 0)
        vault_load_entries();
    if (idx < 0 || idx >= vault_n) idx = 0;
    int64_t now = vault_now_sec();
    int synced = v1_totp_clock_valid(now);
    if (out_synced) *out_synced = synced;
    if (!synced) {
        if (out_code) *out_code = -1;
        if (out_rem) *out_rem = 0;
        return;
    }
    uint8_t sec[40];
    int slen = v1_base32_decode(vault_entries[idx].b32_secret, sec, sizeof sec);
    int code = (slen > 0) ? v1_totp_generate(sec, (size_t)slen, (uint64_t)now, 30u) : 0;
    int rem = 30 - (int)((uint64_t)now % 30u);
    if (out_code) *out_code = code < 0 ? 0 : code;
    if (out_rem) *out_rem = rem;
}

static void open_vault(void)
{
    vault_qr = 0;
    mode = MODE_VAULT;
    dirty = 1;
    vault_load_entries();
    if (!usbdac_active() && usb_state == USB_OFF)
        uk_want(UK_KEYBOARD);                      /* ready by the time an account is chosen */
}

/* Types the next step of the chosen login into the computer. */
static void vault_type(void)
{
    int code = -1, rem = 30, synced = 0;
    const ks_entry_t *e = &vault_login[vault_idx];
    vault_due = 0;
    if (usbdac_active() || usb_state != USB_OFF) {
        show_toast(usbdac_active() ? "Stop USB DAC first" : "Stop USB storage first");
        return;
    }
    uk_state_t k = uk_state();
    if (k == UK_FAILED || k == UK_OFF) {
        uk_want(UK_KEYBOARD);
        show_toast(k == UK_FAILED ? uk_why() : "Getting ready to type…");
        return;
    }
    if (k != UK_READY || !usbdac_cable()) {
        show_toast(k == UK_TYPING ? "Still typing" : k == UK_READY ? "Plug the V1 into the computer" : "One moment…");
        return;
    }
    if (ks_needs_code(e, vault_step)) {
        vault_compute(vault_idx, &code, &rem, &synced);
        if (!synced) {
            show_toast("Join Wi-Fi to set the clock");
            return;
        }
        if (rem <= VAULT_LATE_S) {       /* it would be over before the computer looks */
            vault_due = 1;
            show_toast("Waits for the next code");
            return;
        }
    }
    uk_clear();
    if (ks_type(e, vault_step, code, uk_add, NULL) != 0 || uk_send() != 0) {
        uk_clear();
        show_toast("It has a letter the V1 cannot type");
        return;
    }
    vault_step = (vault_step + 1) % ks_steps(e);
    show_toast("Typed");
}

static void vault_leave(void)
{
    uk_want(0);
    vault_qr = vault_due = 0;
    mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
    dirty = 1;
}

static void passkey_key(action_t a)
{
    if (passkey_action(a, last_key_ms, key_repeats)) {
        uk_want(0);
        mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
    }
    dirty = 1;
}

static void vault_action(action_t a)
{
    if (vault_n <= 0)
        vault_load_entries();
    switch (a) {
    case ACT_NEXT:
    case ACT_PREV:
        vault_idx = (vault_idx + (a == ACT_NEXT ? 1 : vault_n - 1)) % vault_n;
        vault_step = vault_due = 0;
        dirty = 1;
        break;
    case ACT_PLAYPAUSE:
        if (vault_qr)
            vault_qr = 0;
        else
            vault_type();
        dirty = 1;
        break;
    case ACT_BACK:
        if (vault_qr) {
            vault_qr = 0;
            dirty = 1;
        } else {
            vault_leave();
        }
        break;
    default:
        break;
    }
}

static void open_passkey(void)
{
    if (usbdac_active() || usb_state != USB_OFF) {
        show_toast(usbdac_active() ? "Stop USB DAC first" : "Stop USB storage first");
        return;
    }
    passkey_open();
    mode = MODE_PASSKEY;
    dirty = 1;
}

/* A site asks: its question comes up wherever you are. */
static void passkey_up(long now_ms)
{
    menu_on = quick_on = plug_on = usbi_on = 0;
    mode = MODE_PASSKEY;
    if (!screen_on) {
        screen_on = 1;
        backlight_set(1);
    }
    last_key_ms = now_ms;
    dirty = 1;
}

/* 1: draw again. The keyboard goes on while the page is not open. */
static int vault_tick(long now_ms)
{
    int d = uk_tick(now_ms);
    if (vault_due && mode == MODE_VAULT) {
        int rem = 0;
        vault_compute(vault_idx, NULL, &rem, NULL);
        if (rem > VAULT_LATE_S) {
            vault_type();
            d = 1;
        }
    }
    return d;
}

void ui_vault_open(void) { home_group = -1; open_vault(); }

int ui_vault_reload(void)
{
    vault_load_entries();
    dirty = 1;
    return vault_n;
}

int ui_vault_count(void)
{
    if (vault_n <= 0)
        vault_load_entries();
    return vault_n;
}

int ui_vault_from_card(void)
{
    if (vault_n <= 0)
        vault_load_entries();
    return vault_from_card;
}

int ui_vault_clock_synced(void)
{
    return v1_totp_clock_valid(vault_now_sec());
}

void ui_vault_set_clock_override(int enabled, int64_t unix_sec)
{
    vault_clock_override_on = enabled ? 1 : 0;
    vault_clock_override_sec = unix_sec;
    dirty = 1;
}

int ui_vault_select(int idx)
{
    if (vault_n <= 0)
        vault_load_entries();
    if (idx < 0 || idx >= vault_n)
        return -1;
    vault_idx = idx;
    dirty = 1;
    return 0;
}

int ui_vault_set_qr(int on)
{
    vault_qr = on ? 1 : 0;
    dirty = 1;
    return 0;
}

int ui_vault_entry_label(int idx, char *out, size_t cap)
{
    if (vault_n <= 0)
        vault_load_entries();
    if (!out || cap == 0 || idx < 0 || idx >= vault_n)
        return -1;
    snprintf(out, cap, "%s", vault_entries[idx].label);
    return 0;
}

void ui_vault_status(int *idx, int *qr_mode, int *code, int *rem_sec,
                     char *label, size_t lcap, char *qr_text, size_t qcap)
{
    if (vault_n <= 0)
        vault_load_entries();
    int c = 0, r = 30, synced = 1;
    vault_compute(vault_idx, &c, &r, &synced);
    if (idx) *idx = vault_idx;
    if (qr_mode) *qr_mode = vault_qr;
    if (code) *code = c;
    if (rem_sec) *rem_sec = r;
    if (label && lcap) snprintf(label, lcap, "%s", vault_entries[vault_idx].label);
    if (qr_text && qcap) snprintf(qr_text, qcap, "%s", vault_entries[vault_idx].qr_payload);
}

/* ---- A file of the card (This V1 > Card, Play on it): its words, or its bytes
 * and its SHA-256 when asked for ---- */
#define HEX_PAGE_BYTES 48u
#define HEX_AUTO_BYTES (1u << 20)     /* so small that it is added up at once */
#define HEX_CHUNK (128u * 1024)       /* read per round, so that keys and music go on */
static char hex_path[LIB_PATH];
static unsigned long long hex_offset, hex_size, hex_done;
static uint8_t hex_buf[HEX_PAGE_BYTES];
static size_t hex_buf_len;
static char hex_sha256[65];
static v1_sha256_ctx_t hex_ctx;
static FILE *hex_f;                   /* open while it is added up */
static int hex_bad;

/* A file of words is shown as words: what the tools save (netdiag.txt, the
 * Wi-Fi list), lyrics, cue sheets. Lines wrap; the starts of the pages passed
 * are kept for the way back. */
#define TXT_MAX (1u << 20)
#define TXT_ROWS 14
#define TXT_ROW_H 16
static char *txt;                     /* the whole file, or NULL: not words */
static int txt_len, txt_on;           /* on: the words, not the bytes */
static int *txt_pages, txt_page, txt_cap;

static void txt_close(void)
{
    free(txt);
    free(txt_pages);
    txt = NULL;
    txt_pages = NULL;
    txt_len = txt_on = txt_page = txt_cap = 0;
}

static void txt_load(void)
{
    txt_close();
    if (!hex_size || hex_size > TXT_MAX)
        return;
    FILE *f = fopen(hex_path, "rb");
    if (!f)
        return;
    txt = malloc((size_t)hex_size + 1);
    txt_len = txt ? (int)fread(txt, 1, (size_t)hex_size, f) : 0;
    fclose(f);
    int bad = !txt_len;
    for (int i = 0; i < txt_len && i < 4096 && !bad; i++) {
        unsigned char c = (unsigned char)txt[i];
        bad = c == 127 || (c < 32 && c != '\n' && c != '\r' && c != '\t' && c != '\f' && c != 27);
    }
    if (!bad) {
        txt_pages = malloc(64 * sizeof *txt_pages);
        bad = !txt_pages;
    }
    if (bad) {
        txt_close();
        return;
    }
    txt[txt_len] = '\0';
    txt_cap = 64;
    txt_pages[0] = txt_len >= 3 && memcmp(txt, "\xEF\xBB\xBF", 3) == 0 ? 3 : 0;
    txt_on = 1;
}

/* The line that starts at `at`, fit to the screen, in out; where the next starts. */
static int txt_line(int at, char *out, size_t cap)
{
    size_t n = 0;
    while (n + 1 < cap && at + (int)n < txt_len && txt[at + (int)n] != '\n') {
        unsigned char c = (unsigned char)txt[at + (int)n];
        out[n++] = c < 32 || c == 127 ? ' ' : (char)c;
    }
    out[n] = '\0';
    size_t fit = (size_t)gfx_text_fit(&font_g9, out, 212);
    if (fit >= n)
        return at + (int)n + (at + (int)n < txt_len && txt[at + (int)n] == '\n');
    if (!fit)
        fit = 1;
    out[fit] = '\0';
    at += (int)fit;
    if (at < txt_len && txt[at] == ' ')
        at++;
    return at;
}

/* Where the page after this one starts. */
static int txt_next_page(void)
{
    char l[256];
    int at = txt_pages[txt_page];
    for (int i = 0; i < TXT_ROWS && at < txt_len; i++)
        at = txt_line(at, l, sizeof l);
    return at;
}

static void txt_turn(int fwd)
{
    if (!fwd) {
        txt_page -= txt_page > 0;
        return;
    }
    int at = txt_next_page();
    if (at >= txt_len)
        return;
    if (txt_page + 1 >= txt_cap) {
        int *p = realloc(txt_pages, (size_t)txt_cap * 2 * sizeof *p);
        if (!p)
            return;
        txt_pages = p;
        txt_cap *= 2;
    }
    txt_pages[++txt_page] = at;
}

static void hex_load_page(void)
{
    hex_buf_len = 0;
    FILE *f = fopen(hex_path, "rb");
    hex_bad = !f;
    if (!f)
        return;
    if (fseeko(f, (off_t)hex_offset, SEEK_SET) == 0)
        hex_buf_len = fread(hex_buf, 1, sizeof hex_buf, f);
    fclose(f);
}

static void hex_stop(void)
{
    if (hex_f)
        fclose(hex_f);
    hex_f = NULL;
}

static void hex_start(void)
{
    hex_stop();
    hex_sha256[0] = '\0';
    hex_done = 0;
    v1_sha256_init(&hex_ctx);
    hex_f = fopen(hex_path, "rb");
}

/* One more piece. 1 when the picture changed. */
static int hex_tick(void)
{
    static uint8_t b[HEX_CHUNK];
    if (!hex_f)
        return 0;
    size_t n = fread(b, 1, sizeof b, hex_f);
    if (n) {
        v1_sha256_update(&hex_ctx, b, n);
        hex_done += n;
        return 1;
    }
    if (ferror(hex_f))
        show_toast("Could not read all of it");
    else
        v1_sha256_final_hex(&hex_ctx, hex_sha256);
    hex_stop();
    return 1;
}

void ui_file_open(const char *path)
{
    struct stat st;
    snprintf(hex_path, sizeof hex_path, "%s", path);
    hex_size = stat(path, &st) == 0 ? (unsigned long long)st.st_size : 0;
    hex_offset = 0;
    hex_sha256[0] = '\0';
    hex_stop();
    hex_load_page();
    if (hex_size <= HEX_AUTO_BYTES) {
        hex_start();
        while (hex_f)
            (void)hex_tick();
    }
    txt_load();
    mode = MODE_HEX;
    dirty = 1;
}

const char *ui_file_sha(void) { return hex_sha256; }
int ui_file_busy(void) { return hex_f != NULL; }

static void hex_action(action_t a)
{
    if (txt_on && (a == ACT_NEXT || a == ACT_PREV)) {
        txt_turn(a == ACT_NEXT);
        dirty = 1;
        return;
    }
    switch (a) {
    case ACT_NEXT:
        if (hex_offset + HEX_PAGE_BYTES < hex_size)
            hex_offset += HEX_PAGE_BYTES;
        hex_load_page();
        break;
    case ACT_PREV:
        hex_offset -= hex_offset < HEX_PAGE_BYTES ? hex_offset : HEX_PAGE_BYTES;
        hex_load_page();
        break;
    case ACT_PLAYPAUSE:
        if (txt)
            txt_on = !txt_on;
        else if (hex_f)
            hex_stop();
        else if (!hex_sha256[0])
            hex_start();
        break;
    case ACT_BACK:
        hex_stop();
        txt_close();
        mode = MODE_STORAGE;
        break;
    default:
        break;
    }
    dirty = 1;
}

/* ---- Pocket Net Diagnostics (Tools > Net Diag) ---- */
static v1_netdiag_snapshot_t net_snap;
static int net_initialized = 0;
static int net_view = 0;       /* 0=Ifaces/Routes, 1=ARP, 2=Ping/TCP */
static int net_target_idx = 0; /* 0=Gateway/Loopback, 1=127.0.0.1, 2=1.1.1.1, 3=8.8.8.8 */
static int net_port_idx = 4;   /* default :3000 */
static int net_exported = 0;
static const uint16_t net_preset_ports[6] = { 22u, 53u, 80u, 443u, 3000u, 8080u };

static const char *net_active_target(void)
{
    switch (net_target_idx & 3) {
    case 0: return net_snap.default_gw[0] ? net_snap.default_gw : "127.0.0.1";
    case 1: return "127.0.0.1";
    case 2: return "1.1.1.1";
    default: return "8.8.8.8";
    }
}

void ui_netdiag_refresh(void)
{
    v1_netdiag_refresh(&net_snap);
    net_initialized = 1;
    dirty = 1;
}

static void open_netdiag(void)
{
    ui_netdiag_refresh();
    mode = MODE_NETDIAG;
    dirty = 1;
}

void ui_netdiag_open(void)
{
    open_netdiag();
}

int ui_netdiag_set_view(int view)
{
    if (view < 0 || view > 2)
        return -1;
    net_view = view;
    dirty = 1;
    return 0;
}

int ui_netdiag_probe(const char *host, uint16_t port, int is_ping)
{
    if (!net_initialized)
        v1_netdiag_refresh(&net_snap);
    const char *tgt = (host && host[0]) ? host : net_active_target();
    v1_net_probe_t res;
    int rc;
    if (is_ping)
        rc = v1_netdiag_ping_probe(tgt, 500u, &res);
    else
        rc = v1_netdiag_tcp_probe(tgt, port ? port : net_preset_ports[net_port_idx], 500u, &res);
    net_snap.last_probe = res;
    net_view = 2;
    dirty = 1;
    return rc;
}

int ui_netdiag_export(void)
{
    if (!net_initialized)
        v1_netdiag_refresh(&net_snap);
    errno = 0;
    if (v1_netdiag_export_card(root, &net_snap) == 0) {
        net_exported = 1;
        show_toast("Saved to netdiag.txt");
        dirty = 1;
        return 0;
    }
    fail_toast("Export failed", errno, "");
    return -1;
}

void ui_netdiag_get_snapshot(v1_netdiag_snapshot_t *out)
{
    if (!out)
        return;
    if (!net_initialized)
        v1_netdiag_refresh(&net_snap);
    *out = net_snap;
}

int ui_netdiag_view(void) { return net_view; }
int ui_netdiag_exported(void) { return net_exported; }

static void netdiag_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
        net_view = (net_view + 1) % 3;
        dirty = 1;
        break;
    case ACT_PREV:
        net_view = (net_view + 2) % 3;
        dirty = 1;
        break;
    case ACT_PLAYPAUSE:
        if (net_view == 2) {
            (void)ui_netdiag_probe(net_active_target(), net_preset_ports[net_port_idx], 0);
        } else {
            ui_netdiag_refresh();
            show_toast("Looked again");
        }
        break;
    case ACT_BACK:
        mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        dirty = 1;
        break;
    default:
        break;
    }
}

/* ---- This V1 (Tools): how it is now and was in the last two hours, and behind
 * the rows what happened to it (the black box, diag.h), its card, its programs and
 * the machine. The battery has its own screen in Settings. ---- */
#define SYS_LIST_ROWS ((PART_END - PART_TOP) / PART_ROW2)
#define SYS_ROW_H PART_ROW2
#define SYS_POWER_ROWS 3
#define SYS_PAST_ROWS 10
#define SYS_LIVE_MS 2000
/* SYS_DISKS and SYS_POWER are the second and third page of Machine. */
enum { SYS_NOW, SYS_PAST, SYS_CARD, SYS_PROGRAMS, SYS_MACHINE, N_SYS, SYS_DISKS = N_SYS, SYS_POWER, N_SYS_PAGES };
static const char *const sys_names[N_SYS_PAGES] = {"This V1", "What happened", "Card", "Programs", "Machine",
                                                   "Machine", "Machine"};
static v1_sysinfo_t sys_info;
static int sys_view;               /* the open page; SYS_NOW: the rows */
static int sys_row = SYS_PAST;     /* the marked row, by its page */
static int sys_top;                /* first visible row of a page */
static int sys_cpu = -1;           /* percent, since the last look */
static unsigned long long sys_busy, sys_all;
static long sys_live_ms;
static unsigned long long stor_total_kb, stor_free_kb;   /* the card */
static bb_event_t sys_ev[BB_MAX_EVENTS];
static int sys_nev;

/* How busy the processor was since the last call. */
static void sysinfo_cpu(void)
{
    char line[160] = "";
    unsigned long long busy, all;
    FILE *f = fopen("/proc/stat", "r");
    if (!f)
        return;
    if (fgets(line, sizeof line, f) && v1_sys_parse_cpu(line, &busy, &all) == 0) {
        if (sys_all && all > sys_all && busy >= sys_busy)
            sys_cpu = (int)((busy - sys_busy) * 100 / (all - sys_all));
        sys_busy = busy;
        sys_all = all;
    }
    fclose(f);
}

static void sysinfo_refresh(void)
{
    v1_sysinfo_refresh(&sys_info);
    sysinfo_cpu();
    sys_nev = bb_get_events(diag_blackbox(), sys_ev, BB_MAX_EVENTS);
    if (v1_sys_space(root, &stor_total_kb, &stor_free_kb) != 0)
        stor_total_kb = stor_free_kb = 0;
    sys_live_ms = now_cache;
}

static void sysinfo_tick(long now_ms)
{
    if (sys_view != SYS_NOW || now_ms - sys_live_ms < SYS_LIVE_MS)
        return;
    sys_live_ms = now_ms;
    v1_sysinfo_quick(&sys_info);
    sysinfo_cpu();
    dirty = 1;
}

static void open_sysinfo(void)
{
    sys_view = SYS_NOW;
    sys_row = SYS_PAST;
    sys_top = 0;
    sys_all = 0;
    sys_cpu = -1;
    sysinfo_refresh();
    mode = MODE_SYSINFO;
    dirty = 1;
}

static int sysinfo_rows(void)
{
    switch (sys_view) {
    case SYS_PAST: return sys_nev;
    case SYS_PROGRAMS: return sys_info.n_procs;
    case SYS_DISKS: return sys_info.n_mounts;
    case SYS_POWER: return sys_info.n_supplies;
    default: return 0;
    }
}

static int sysinfo_page(void)
{
    return sys_view == SYS_POWER ? SYS_POWER_ROWS : sys_view == SYS_PAST ? SYS_PAST_ROWS : SYS_LIST_ROWS;
}

static void open_storage(void);

static void sysinfo_action(action_t a)
{
    int d = a == ACT_NEXT ? 1 : a == ACT_PREV ? -1 : 0;
    dirty = 1;
    if (sys_view == SYS_NOW) {
        if (d) {
            sys_row = 1 + (sys_row - 1 + d + N_SYS - 1) % (N_SYS - 1);
        } else if (a == ACT_BACK) {
            mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        } else if (a == ACT_PLAYPAUSE && sys_row == SYS_CARD) {
            open_storage();
        } else if (a == ACT_PLAYPAUSE) {
            sysinfo_refresh();
            sys_view = sys_row;
            sys_top = 0;
        }
        return;
    }
    if (d) {
        if (sys_top + d >= 0 && sys_top + d + sysinfo_page() <= sysinfo_rows()) {
            sys_top += d;
        } else if (sys_view >= SYS_MACHINE) {     /* its three pages, one after the other */
            sys_view = SYS_MACHINE + (sys_view - SYS_MACHINE + d + 3) % 3;
            sys_top = 0;
        }
    } else if (a == ACT_PLAYPAUSE) {
        sysinfo_refresh();
        sys_top = 0;
        show_toast("Looked again");
    } else if (a == ACT_BACK) {
        sys_view = SYS_NOW;
    }
}

#define STOR_ROWS 7
static char stor_root[LIB_PATH];   /* where the explorer opened; BACK stops here */
static char stor_path[LIB_PATH];   /* folder being listed */
#define STOR_MAX 4096
static v1_sys_entry_t *stor_ents;
static int stor_capacity, stor_loaded;
static int stor_n;
static int stor_sel;
static int stor_top;
static int stor_err;               /* folder could not be read */
static void card_reread(void);

#define STOR_MARK_MAX 64
typedef enum { SV_LIST, SV_MENU, SV_EDIT, SV_CONFIRM, SV_RECOVER, SV_JOB, SV_RESULT } stor_view_t;
typedef enum { SW_COPY, SW_MOVE, SW_TRASH, SW_RESTORE, SW_RENAME } stor_work_t;
enum { SM_OPEN, SM_MARK, SM_COPY, SM_MOVE, SM_RENAME, SM_NEW, SM_PASTE,
       SM_TRASH, SM_RESTORE, SM_OPEN_TRASH, SM_CLEAR, SM_BATCH, SM_N };
static const char *const stor_menu_names[SM_N] = {
    "Open / inspect", "Mark / unmark", "Copy to clipboard", "Move to clipboard",
    "Rename", "New folder", "Paste here", "Move to trash", "Restore from trash",
    "Open trash", "Clear marks", "Rename marked"
};
static stor_view_t stor_view;
static int stor_menu_ids[SM_N], stor_menu_n, stor_menu_sel, stor_menu_top;
static char stor_marks[STOR_MARK_MAX][LIB_PATH], stor_clip[STOR_MARK_MAX][LIB_PATH];
static int stor_mark_n, stor_clip_n, stor_clip_move;
static char stor_work_src[STOR_MARK_MAX][LIB_PATH], stor_target[LIB_PATH];
static int stor_work_n, stor_work_i, stor_ok, stor_failed, stor_error, stor_cancelled;
static int stor_copy_running, stor_changed, stor_from_clip, stor_yes;
static int stor_recovery_job, stor_recovery_rollback;
static stor_work_t stor_work_kind;
static char stor_edit_text[LIB_NAME], stor_edit_src[LIB_PATH];
static int stor_edit_new, stor_edit_key;
/* The first three choices are actions; the rest append a character. */
static const char stor_letters[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -_().";
#define STOR_KEYS (3 + (int)sizeof stor_letters - 1)

static int stor_path_under(const char *parent, const char *path)
{
    size_t n = strlen(parent);
    return strncmp(parent, path, n) == 0 && (path[n] == '\0' || path[n] == '/');
}

static int stor_trash_path(char *out, unsigned cap)
{
    return lib_join(out, cap, stor_root, ".trash");
}

static int stor_in_trash(const char *path)
{
    char trash[LIB_PATH];
    return stor_trash_path(trash, sizeof trash) == 0 && stor_path_under(trash, path);
}

static int stor_selected(char out[LIB_PATH])
{
    return stor_n && lib_join(out, LIB_PATH, stor_path, stor_ents[stor_sel].name) == 0;
}

static int stor_mark_index(const char *path)
{
    for (int i = 0; i < stor_mark_n; i++)
        if (!strcmp(path, stor_marks[i])) return i;
    return -1;
}

/* Moving a playing file or its parent would invalidate the player's path. */
static int stor_playing_under(const char *path)
{
    return cur_path[0] && engine_state() != ENG_STOPPED && stor_path_under(path, cur_path);
}

static void stor_menu_add(int id) { stor_menu_ids[stor_menu_n++] = id; }

static void stor_menu_open(void)
{
    stor_menu_n = stor_menu_sel = stor_menu_top = 0;
    if (stor_n) {
        stor_menu_add(SM_OPEN);
        stor_menu_add(SM_MARK);
    }
    if (stor_n || stor_mark_n) {
        stor_menu_add(SM_COPY);
        stor_menu_add(SM_MOVE);
    }
    if (stor_n) stor_menu_add(SM_RENAME);
    if (stor_mark_n > 1) stor_menu_add(SM_BATCH);
    if (!stor_in_trash(stor_path)) stor_menu_add(SM_NEW);
    if (stor_clip_n) stor_menu_add(SM_PASTE);
    if (stor_in_trash(stor_path)) {
        if (stor_n || stor_mark_n) stor_menu_add(SM_RESTORE);
    } else if (stor_n || stor_mark_n) stor_menu_add(SM_TRASH);
    stor_menu_add(SM_OPEN_TRASH);
    if (stor_mark_n) stor_menu_add(SM_CLEAR);
    stor_view = SV_MENU;
    dirty = 1;
}

/* Marked paths can span folders. With no marks, use the highlighted entry. */
static int stor_selection(char out[][LIB_PATH])
{
    if (stor_mark_n) {
        memcpy(out, stor_marks, (size_t)stor_mark_n * LIB_PATH);
        return stor_mark_n;
    }
    return stor_selected(out[0]) ? 1 : 0;
}

static void stor_confirm_selection(stor_work_t kind, int paste)
{
    stor_work_kind = kind;
    stor_from_clip = paste;
    if (paste) {
        stor_work_n = stor_clip_n;
        memcpy(stor_work_src, stor_clip, (size_t)stor_clip_n * LIB_PATH);
    } else stor_work_n = stor_selection(stor_work_src);
    snprintf(stor_target, sizeof stor_target, "%s", stor_path);
    if (stor_work_n) {
        stor_yes = 0;
        stor_view = SV_CONFIRM;
    } else stor_view = SV_LIST;
    dirty = 1;
}

static void stor_reload(void);

static void stor_work_finish(int cancelled)
{
    stor_cancelled = cancelled;
    stor_copy_running = 0;
    if (stor_from_clip || stor_work_kind != SW_COPY) stor_clip_n = 0;
    stor_mark_n = 0;
    if (stor_changed) card_reread();
    if (mode == MODE_STORAGE) {
        stor_reload();
        stor_view = fo_recovery_pending() ? SV_RECOVER : SV_RESULT;
    } else stor_view = SV_LIST;
    stor_recovery_job = stor_recovery_rollback = 0;
    dirty = 1;
}

static void stor_work_start(void)
{
    stor_work_i = stor_ok = stor_failed = stor_error = stor_cancelled = 0;
    stor_copy_running = stor_changed = 0;
    stor_view = SV_JOB;
    dirty = 1;
}

static void stor_work_cancel(void)
{
    if (stor_copy_running) fo_copy_cancel();
    stor_work_finish(1);
}

static int stor_destination(const char *src, char dst[LIB_PATH])
{
    if (stor_work_kind == SW_RENAME) {
        struct stat st;
        const char *slash = strrchr(src, '/'), *dot = strrchr(base_name(src), '.');
        if (!slash || lstat(src, &st) != 0) return -1;
        if (S_ISDIR(st.st_mode) || !dot || dot == base_name(src)) dot = "";
        if (snprintf(dst, LIB_PATH, "%.*s/%s_%03d%s", (int)(slash - src), src,
                     stor_target, stor_work_i + 1, dot) >= LIB_PATH) {
            errno = ENAMETOOLONG; return -1;
        }
    } else if (stor_work_kind == SW_TRASH) {
        char trash[LIB_PATH];
        if (!stor_path_under(stor_root, src) || stor_in_trash(src) ||
            stor_trash_path(trash, sizeof trash) ||
            snprintf(dst, LIB_PATH, "%s%s", trash, src + strlen(stor_root)) >= LIB_PATH) {
            errno = EINVAL; return -1;
        }
    } else if (stor_work_kind == SW_RESTORE) {
        char trash[LIB_PATH];
        if (stor_trash_path(trash, sizeof trash) || !stor_path_under(trash, src) ||
            !src[strlen(trash)] ||
            snprintf(dst, LIB_PATH, "%s%s", stor_root, src + strlen(trash)) >= LIB_PATH) {
            errno = EINVAL; return -1;
        }
    } else if (lib_join(dst, LIB_PATH, stor_target, base_name(src))) {
        errno = ENAMETOOLONG; return -1;
    }
    if (stor_work_kind == SW_TRASH || stor_work_kind == SW_RESTORE) {
        char parent[LIB_PATH];
        snprintf(parent, sizeof parent, "%s", dst);
        char *slash = strrchr(parent, '/');
        if (!slash) { errno = EINVAL; return -1; }
        *slash = '\0';
        if (fo_mkdirs(stor_root, parent)) return -1;
        stor_changed = 1;
    }
    return 0;
}

static void stor_work_tick(void)
{
    if (stor_view != SV_JOB) return;
    if (stor_copy_running) {
        fo_copy_tick();
        fo_progress_t p = fo_progress();
        if (p.state == FO_COPYING || p.state == FO_ROLLING_BACK) return;
        stor_copy_running = 0;
        if (p.state == FO_DONE || p.state == FO_ROLLED_BACK) stor_ok++;
        else { stor_failed++; stor_error = p.error; }
        if (p.state == FO_DONE) stor_changed = 1;
        stor_work_i++;
        if (p.state != FO_DONE && p.state != FO_ROLLED_BACK && fo_recovery_pending())
            stor_work_i = stor_work_n;
        dirty = 1;
    }
    if (stor_work_i >= stor_work_n) { stor_work_finish(0); return; }
    const char *src = stor_work_src[stor_work_i];
    char dst[LIB_PATH];
    int rc = 0;
    if (stor_work_kind != SW_COPY && stor_playing_under(src)) { errno = EBUSY; rc = -1; }
    else if (stor_destination(src, dst)) rc = -1;
    else if (stor_work_kind == SW_COPY) {
        rc = fo_copy_begin(stor_root, src, dst);
        if (!rc) { stor_copy_running = 1; dirty = 1; return; }
    } else {
        rc = fo_move(stor_root, src, dst);
        if (!rc) stor_changed = 1;
    }
    if (rc) { stor_failed++; stor_error = errno; }
    else stor_ok++;
    stor_work_i++;
    dirty = 1;
}

static const char *stor_name(int i)
{
    return stor_n ? stor_ents[i < 0 ? stor_sel : i].name : NULL;
}

static void stor_fix_top(void)
{
    if (stor_sel < stor_top)
        stor_top = stor_sel;
    if (stor_sel >= stor_top + STOR_ROWS)
        stor_top = stor_sel - STOR_ROWS + 1;
}

static void stor_reload(void)
{
    stor_loaded = 1;
    int n = v1_sys_list_dir_grow(stor_path, &stor_ents, &stor_capacity, STOR_MAX);
    stor_err = n < 0;
    stor_n = n < 0 ? 0 : n;
    /* A large folder should not pin its allocation after navigating away. */
    if (n >= 0 && stor_capacity > 128 && n < stor_capacity / 4) {
        int cap = 64;
        while (cap < n) cap *= 2;
        v1_sys_entry_t *p = realloc(stor_ents, (size_t)cap * sizeof *p);
        if (p) { stor_ents = p; stor_capacity = cap; }
    }
    if (stor_sel >= stor_n)
        stor_sel = stor_n > 0 ? stor_n - 1 : 0;
    stor_fix_top();
    if (v1_sys_space(stor_path, &stor_total_kb, &stor_free_kb) != 0)
        stor_total_kb = stor_free_kb = 0;
}

/* Lists path from the top. path may be stor_path itself. */
static void stor_goto(const char *path)
{
    if (path != stor_path)
        snprintf(stor_path, sizeof stor_path, "%s", path);
    stor_sel = stor_top = 0;
    stor_reload();
}

static void open_storage(void)
{
    stor_view = fo_recovery_pending() ? SV_RECOVER : SV_LIST;
    stor_mark_n = stor_clip_n = 0;
    if (stor_view == SV_RECOVER) stor_yes = fo_recovery_is_rollback();
    snprintf(stor_root, sizeof stor_root, "%s", root);
    size_t n = strlen(stor_root);
    while (n > 1 && stor_root[n - 1] == '/') stor_root[--n] = '\0';
    stor_goto(stor_root);
    mode = MODE_STORAGE;
    dirty = 1;
}

static void stor_enter(const char *name)
{
    char next[LIB_PATH];
    size_t len = strlen(stor_path);
    const char *sep = (len > 0 && stor_path[len - 1] == '/') ? "" : "/";
    if (snprintf(next, sizeof next, "%s%s%s", stor_path, sep, name) >= (int)sizeof next) {
        show_toast("Path too long");
        return;
    }
    stor_goto(next);
}

/* Returns 0 when already at the explorer's root. */
static int stor_up(void)
{
    if (strcmp(stor_path, stor_root) == 0)
        return 0;
    char *slash = strrchr(stor_path, '/');
    if (!slash)
        return 0;
    if (slash == stor_path)
        slash[1] = '\0';   /* keep "/" */
    else
        *slash = '\0';
    if (strlen(stor_path) < strlen(stor_root))
        stor_goto(stor_root);
    else
        stor_goto(stor_path);
    return 1;
}

static int stor_song(void)
{
    return stor_n && !stor_ents[stor_sel].is_dir && lib_is_audio(stor_name(-1));
}

static void storage_list_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
    case ACT_PREV:
        list_move(&stor_sel, &stor_top, stor_n, STOR_ROWS, a);
        dirty = 1;
        break;
    case ACT_PLAYPAUSE:
        if (stor_n > 0) {
            const v1_sys_entry_t *e = &stor_ents[stor_sel];
            char full[LIB_PATH];
            if (e->is_dir) {
                stor_enter(e->name);
            } else if (lib_join(full, sizeof full, stor_path, e->name) != 0) {
                show_toast("Path too long");
            } else if (!lib_is_audio(e->name)) {
                ui_file_open(full);
            } else if (strcmp(cur_path, full) == 0 && engine_state() != ENG_STOPPED) {
                open_now();
            } else {
                enter_folder(stor_path, e->name);   /* as in Folders */
                play_pos(pidx);
            }
            dirty = 1;
        }
        break;
    case ACT_PLAY_HOLD:                        /* a song's bytes */
        if (stor_song()) {
            char full[LIB_PATH];
            if (lib_join(full, sizeof full, stor_path, stor_name(-1)) == 0)
                ui_file_open(full);
        }
        break;
    case ACT_BACK:
        if (!stor_up())
            mode = MODE_SYSINFO;               /* This V1, on Card */
        dirty = 1;
        break;
    default:
        break;
    }
}

static void stor_edit_open(int is_new)
{
    stor_edit_new = is_new;
    stor_edit_text[0] = stor_edit_src[0] = '\0';
    if (!is_new) {
        if (!stor_selected(stor_edit_src)) return;
        snprintf(stor_edit_text, sizeof stor_edit_text, "%s", base_name(stor_edit_src));
    }
    stor_edit_key = 3;
    stor_view = SV_EDIT;
    dirty = 1;
}

static void stor_edit_save(void)
{
    const char *name = stor_edit_text;
    size_t n = strlen(name);
    if (!n || name[0] == '.' || name[0] == ' ' || name[n - 1] == '.' || name[n - 1] == ' ' ||
        strpbrk(name, "/\\:*?\"<>|") || strpbrk(name, "\r\n\t")) {
        show_toast("Choose a valid file name");
        return;
    }
    if (stor_edit_new == 2) {
        stor_work_kind = SW_RENAME;
        stor_from_clip = 0;
        stor_work_n = stor_selection(stor_work_src);
        snprintf(stor_target, sizeof stor_target, "%s", name);
        stor_yes = 0;
        stor_view = SV_CONFIRM;
        dirty = 1;
        return;
    }
    char dst[LIB_PATH];
    if (lib_join(dst, sizeof dst, stor_path, name)) { show_toast("Path too long"); return; }
    if (!stor_edit_new && !strcmp(dst, stor_edit_src)) { stor_view = SV_LIST; dirty = 1; return; }
    if (!stor_edit_new && stor_playing_under(stor_edit_src)) {
        show_toast("Stop playback before moving this file");
        return;
    }
    int rc = stor_edit_new ? fo_mkdir(stor_root, dst) : fo_move(stor_root, stor_edit_src, dst);
    if (rc) {
        char msg[64];
        snprintf(msg, sizeof msg, "Could not save: %.42s", strerror(errno));
        show_toast(msg);
        return;
    }
    card_reread();
    stor_reload();
    stor_mark_n = stor_clip_n = 0;  /* paths may have changed */
    stor_view = SV_LIST;
    show_toast(stor_edit_new ? "Folder created" : "Renamed");
    dirty = 1;
}

static void stor_edit_pick(void)
{
    size_t n = strlen(stor_edit_text);
    if (stor_edit_key == 0) { stor_edit_save(); return; }
    if (stor_edit_key == 1) {
        if (n) {
            do { n--; } while (n && ((unsigned char)stor_edit_text[n] & 0xc0) == 0x80);
            stor_edit_text[n] = '\0';
        }
    } else if (stor_edit_key == 2) stor_edit_text[0] = '\0';
    else if (n + 1 < sizeof stor_edit_text) {
        stor_edit_text[n] = stor_letters[stor_edit_key - 3];
        stor_edit_text[n + 1] = '\0';
    }
    dirty = 1;
}

static void stor_menu_pick(int id)
{
    char path[LIB_PATH];
    stor_view = SV_LIST;
    switch (id) {
    case SM_OPEN:
        if (stor_song()) {
            char full[LIB_PATH];
            if (lib_join(full, sizeof full, stor_path, stor_name(-1)) == 0)
                ui_file_open(full);
        } else {
            storage_list_action(ACT_PLAYPAUSE);
        }
        break;
    case SM_MARK:
        if (stor_selected(path)) {
            int i = stor_mark_index(path);
            if (i >= 0) {
                stor_mark_n--;
                if (i < stor_mark_n) memmove(stor_marks[i], stor_marks[i + 1], (size_t)(stor_mark_n - i) * LIB_PATH);
            } else if (stor_mark_n < STOR_MARK_MAX) snprintf(stor_marks[stor_mark_n++], LIB_PATH, "%s", path);
            else show_toast("Too many marked entries");
        }
        break;
    case SM_COPY:
    case SM_MOVE:
        stor_clip_n = stor_selection(stor_clip);
        stor_clip_move = id == SM_MOVE;
        show_toast(stor_clip_move ? "Move: choose a folder, then Paste" : "Copy: choose a folder, then Paste");
        break;
    case SM_RENAME: stor_edit_open(0); break;
    case SM_NEW: stor_edit_open(1); break;
    case SM_BATCH: stor_edit_open(2); break;
    case SM_PASTE: stor_confirm_selection(stor_clip_move ? SW_MOVE : SW_COPY, 1); break;
    case SM_TRASH: stor_confirm_selection(SW_TRASH, 0); break;
    case SM_RESTORE: stor_confirm_selection(SW_RESTORE, 0); break;
    case SM_OPEN_TRASH: {
        struct stat st;
        if (!stor_trash_path(path, sizeof path) && stat(path, &st) == 0 && S_ISDIR(st.st_mode)) stor_goto(path);
        else show_toast("Trash is empty");
        break;
    }
    case SM_CLEAR: stor_mark_n = 0; break;
    }
    dirty = 1;
}

static void storage_action(action_t a)
{
    if (stor_view == SV_LIST) {
        if (a == ACT_PLAY_HOLD) stor_menu_open();
        else storage_list_action(a);
        return;
    }
    if (stor_view == SV_MENU) {
        if (a == ACT_BACK || a == ACT_PLAY_HOLD) stor_view = SV_LIST;
        else if (a == ACT_NEXT || a == ACT_PREV) {
            stor_menu_sel = (stor_menu_sel + (a == ACT_NEXT ? 1 : stor_menu_n - 1)) % stor_menu_n;
            if (stor_menu_sel < stor_menu_top) stor_menu_top = stor_menu_sel;
            if (stor_menu_sel >= stor_menu_top + 7) stor_menu_top = stor_menu_sel - 6;
        } else if (a == ACT_PLAYPAUSE) stor_menu_pick(stor_menu_ids[stor_menu_sel]);
    } else if (stor_view == SV_EDIT) {
        if (a == ACT_BACK) stor_view = SV_LIST;
        else if (a == ACT_PLAY_HOLD) stor_edit_save();
        else if (a == ACT_NEXT || a == ACT_PREV)
            stor_edit_key = (stor_edit_key + (a == ACT_NEXT ? 1 : STOR_KEYS - 1)) % STOR_KEYS;
        else if (a == ACT_PLAYPAUSE) stor_edit_pick();
    } else if (stor_view == SV_CONFIRM) {
        if (a == ACT_BACK || a == ACT_PLAY_HOLD) stor_view = SV_LIST;
        else if (a == ACT_NEXT || a == ACT_PREV) stor_yes = !stor_yes;
        else if (a == ACT_PLAYPAUSE) {
            if (stor_yes) stor_work_start();
            else stor_view = SV_LIST;
        }
    } else if (stor_view == SV_RECOVER) {
        if (a == ACT_BACK || a == ACT_PLAY_HOLD) stor_view = SV_LIST;
        else if (a == ACT_NEXT || a == ACT_PREV) stor_yes = !stor_yes;
        else if (a == ACT_PLAYPAUSE) {
            if (fo_recovery_is_rollback() && !stor_yes) {
                stor_view = SV_LIST;
                dirty = 1;
                return;
            }
            char recover_src[LIB_PATH], recover_dst[LIB_PATH];
            int rc = fo_recovery_paths(recover_src, recover_dst);
            if (!rc) rc = stor_yes ? fo_recovery_rollback() : fo_recovery_resume();
            if (rc < 0) show_toast(strerror(errno));
            else {
                stor_work_kind = SW_COPY;
                stor_work_n = 1;
                stor_work_i = stor_ok = stor_failed = stor_error = stor_cancelled = 0;
                snprintf(stor_work_src[0], LIB_PATH, "%s", recover_src);
                snprintf(stor_target, sizeof stor_target, "%s", recover_dst);
                stor_copy_running = 1;
                stor_changed = 0;
                stor_recovery_job = 1;
                stor_recovery_rollback = stor_yes;
                stor_view = SV_JOB;
            }
        }
    } else if (stor_view == SV_JOB) {
        if (a == ACT_BACK && !stor_recovery_rollback) stor_work_cancel();
    } else if (stor_view == SV_RESULT && (a == ACT_BACK || a == ACT_PLAYPAUSE)) stor_view = SV_LIST;
    dirty = 1;
}

/* ---- Read-Only Rescue ISO / .img USB Mount (Tools > Rescue ISO) ---- */
static v1_iso_entry_t iso_entries[V1_ISO_MAX_ENTRIES];
static int iso_n = 0;
static int iso_idx = 0;
#define ISO_ROWS 4
static int iso_top = 0;
static int usb_iso_active = 0;
static int usb_iso_cdrom = 0;
static char usb_iso_name[64];
static char usb_iso_path[256];

static int iso_scan(void)
{
    iso_n = v1_iso_scan_dir(root, iso_entries, V1_ISO_MAX_ENTRIES);
    if (iso_idx >= iso_n)
        iso_idx = iso_n > 0 ? iso_n - 1 : 0;
    if (iso_top > iso_idx)
        iso_top = iso_idx;
    return iso_n;
}

static void open_iso(void)
{
    iso_scan();
    mode = MODE_ISO;
    dirty = 1;
}

void ui_iso_open(void) { open_iso(); }

int ui_iso_reload(void)
{
    int n = iso_scan();
    dirty = 1;
    return n;
}

int ui_iso_select(int idx)
{
    if (iso_n == 0)
        iso_scan();
    if (idx < 0 || idx >= iso_n)
        return -1;
    iso_idx = idx;
    if (iso_idx < iso_top) iso_top = iso_idx;
    if (iso_idx >= iso_top + ISO_ROWS) iso_top = iso_idx - ISO_ROWS + 1;
    dirty = 1;
    return 0;
}

int ui_iso_mount(int idx)
{
    if (iso_n == 0)
        iso_scan();
    if (idx < 0)
        idx = iso_idx;
    if (idx < 0 || idx >= iso_n) {
        show_toast("Pick an image first");
        return -1;
    }
    if (usb_state != USB_OFF) {
        show_toast("Eject the USB drive first");
        return -1;
    }
    iso_idx = idx;
    usb_begin_iso(&iso_entries[idx]);
    return usb_state != USB_OFF ? 0 : -1;
}

int ui_iso_eject(void)
{
    if (usb_state == USB_ON || usb_state == USB_STARTING) {
        usb_end();
        return 0;
    }
    return -1;
}

int ui_iso_count(void)
{
    if (iso_n == 0)
        iso_scan();
    return iso_n;
}

int ui_iso_get_entry(int idx, v1_iso_entry_t *out)
{
    if (!out)
        return -1;
    if (iso_n == 0)
        iso_scan();
    if (idx < 0 || idx >= iso_n)
        return -1;
    *out = iso_entries[idx];
    return 0;
}

void ui_iso_status(int *idx, int *count, int *mounted, int *cdrom,
                   char *active_name, size_t acap, char *selected_name, size_t scap)
{
    if (iso_n == 0)
        iso_scan();
    if (idx) *idx = iso_idx;
    if (count) *count = iso_n;
    if (mounted) *mounted = (usb_iso_active && (usb_state == USB_ON || usb_state == USB_STARTING)) ? 1 : 0;
    if (cdrom) *cdrom = usb_iso_active ? usb_iso_cdrom : (iso_n > 0 ? iso_entries[iso_idx].is_iso : 0);
    if (active_name && acap)
        snprintf(active_name, acap, "%s", usb_iso_active ? usb_iso_name : "");
    if (selected_name && scap)
        snprintf(selected_name, scap, "%s", (iso_n > 0 && iso_idx < iso_n) ? iso_entries[iso_idx].name : "");
}

static void iso_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
        if (iso_n > 0) {
            iso_idx = (iso_idx + 1) % iso_n;
            if (iso_idx < iso_top) iso_top = iso_idx;
            if (iso_idx >= iso_top + ISO_ROWS) iso_top = iso_idx - ISO_ROWS + 1;
            dirty = 1;
        }
        break;
    case ACT_PREV:
        if (iso_n > 0) {
            iso_idx = (iso_idx + iso_n - 1) % iso_n;
            if (iso_idx < iso_top) iso_top = iso_idx;
            if (iso_idx >= iso_top + ISO_ROWS) iso_top = iso_idx - ISO_ROWS + 1;
            dirty = 1;
        }
        break;
    case ACT_PLAYPAUSE:
        if (usb_iso_active && (usb_state == USB_ON || usb_state == USB_STARTING)) {
            (void)ui_iso_eject();
        } else if (iso_n > 0) {
            (void)ui_iso_mount(iso_idx);
        } else {
            iso_scan();
            show_toast("Put .iso files in /iso");
        }
        break;
    case ACT_BACK:
        if (usb_iso_active && usb_state == USB_ON) {
            usb_end();
        } else {
            uk_want(0);
            mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
            dirty = 1;
        }
        break;
    default:
        break;
    }
}

/* ---- USB-Serial (CDC-ACM) Pocket Console ---- */

static void serial_ensure_init(void)
{
    if (!ser_inited) {
        v1_serial_init(&ser_con);
        ser_inited = 1;
    }
}

static void open_serial(void)
{
    serial_ensure_init();
    mode = MODE_SERIAL;
    dirty = 1;
}

void ui_serial_open(void) { open_serial(); }

void ui_serial_seed_sim(void)
{
    serial_ensure_init();
    v1_serial_seed_sim(&ser_con);
    dirty = 1;
}

int ui_serial_set_baud(int baud)
{
    serial_ensure_init();
    if (v1_serial_set_baud(&ser_con, baud) != 0)
        return -1;
    char msg[40];
    snprintf(msg, sizeof msg, "%d baud", ser_con.baud);
    show_toast(msg);
    dirty = 1;
    return 0;
}

int ui_serial_send_beacon(void)
{
    serial_ensure_init();
    unsigned up = now_cache > 0 ? (unsigned)(now_cache / 1000L) : 1u;
    int r = v1_serial_send_beacon(&ser_con, opt_device_name, up);
    if (r == 0)
        show_toast("Test line sent");
    dirty = 1;
    return r;
}

int ui_serial_set_frozen(int frozen)
{
    serial_ensure_init();
    ser_con.frozen = frozen ? 1 : 0;
    show_toast(ser_con.frozen ? "Console frozen" : "Console live");
    dirty = 1;
    return 0;
}

void ui_serial_clear(void)
{
    serial_ensure_init();
    v1_serial_clear(&ser_con);
    show_toast("Console cleared");
    dirty = 1;
}

void ui_serial_get_state(v1_serial_console_t *out)
{
    if (!out)
        return;
    serial_ensure_init();
    *out = ser_con;
}

static void serial_action(action_t a)
{
    serial_ensure_init();
    switch (a) {
    case ACT_NEXT:
        if (ser_con.scroll > 0) {
            ser_con.scroll--;
            dirty = 1;
        }
        break;
    case ACT_PREV:
        if (ser_con.count > 10 && ser_con.scroll < ser_con.count - 10) {
            ser_con.scroll++;
            dirty = 1;
        }
        break;
    case ACT_PLAYPAUSE:
        (void)ui_serial_send_beacon();
        break;
    case ACT_BACK:
        mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        dirty = 1;
        break;
    default:
        break;
    }
}

/* ---- Smart Dynamic Playlists (Recently Added, Unplayed, Top 25) ---- */

static int smart_playcount_cb(const char *path, void *ctx)
{
    (void)ctx;
    return ui_plays_of(path);
}

/* Never played, in a new order each time: all of them, else the same few newest
 * ones would always stand first, as in New songs. */
static int smart_unplayed(const idx_t *idx)
{
    int n = 0, all = !idx || !idx->t ? 0 : idx->n < LIB_MAX ? idx->n : LIB_MAX;
    for (int i = 0; i < all; i++)
        if (!plays_of(idx->t[i].path))
            smart_ids[n++] = i;
    for (int i = n - 1; i > 0; i--) {
        int j = rand() % (i + 1), k = smart_ids[i];
        smart_ids[i] = smart_ids[j];
        smart_ids[j] = k;
    }
    return n;
}

static void smart_rebuild(smart_pl_kind_t kind)
{
    if (index_poll())
        index_refresh();
    const idx_t *idx = index_get();
    smart_kind = kind;
    if (kind == SMART_RATED) {
        smart_n = 0;
        for (int value = 5; value >= 1 && smart_n < LIB_MAX; value--)
            for (int i = 0; i < idx->n && smart_n < LIB_MAX; i++)
                if (rating_get(idx->t[i].path) == value)
                    smart_ids[smart_n++] = i;
    } else {
        smart_n = kind == SMART_UNPLAYED ? smart_unplayed(idx)
                  : smart_pl_build(idx, kind, smart_playcount_cb, NULL, smart_ids, SMART_NEW);
    }
    if (smart_cursor >= smart_n)
        smart_cursor = smart_n > 0 ? smart_n - 1 : 0;
    if (smart_top > smart_cursor)
        smart_top = smart_cursor;
}

static const char *smart_get_path(int i)
{
    const idx_t *idx = index_get();
    if (!idx || i < 0 || i >= smart_n)
        return "";
    int tid = smart_ids[i];
    if (tid < 0 || tid >= idx->n)
        return "";
    return idx->t[tid].path ? idx->t[tid].path : "";
}

void ui_smart_open(int kind)
{
    if (kind < 0 || kind >= SMART_KIND_COUNT)
        kind = SMART_RECENT_ADDED;
    smart_cursor = smart_top = 0;
    smart_rebuild((smart_pl_kind_t)kind);
    mode = MODE_SMART;
    dirty = 1;
}

int ui_smart_play(int kind)
{
    if (kind < 0 || kind >= SMART_KIND_COUNT)
        return -1;
    smart_rebuild((smart_pl_kind_t)kind);
    if (smart_n <= 0) {
        show_toast("This list is empty");
        return -1;
    }
    play_paths(smart_get_path, smart_n, 0);
    dirty = 1;
    return 0;
}

void ui_smart_counts(int out[3])
{
    if (!out)
        return;
    if (index_poll())
        index_refresh();
    const idx_t *idx = index_get();
    /* Home and the groups draw this every frame: counting, not building
     * and sorting three playlists, and only when the library or the play
     * counts changed (the build took ~430 ms on the V1). */
    static const idx_t *c_idx;
    static int c_n = -1;
    static unsigned c_gen;
    static int c_cnt[3];
    int n = idx && idx->t ? idx->n : 0;
    if (idx != c_idx || n != c_n || plays_gen != c_gen) {
        int cap = n < SMART_NEW ? n : SMART_NEW;
        int unplayed = 0;
        for (int i = 0; i < n; i++)
            unplayed += !plays_of(idx->t[i].path);
        c_cnt[SMART_RECENT_ADDED] = cap;
        c_cnt[SMART_UNPLAYED] = unplayed;
        c_cnt[SMART_TOP_25] = cap;
        c_idx = idx;
        c_n = n;
        c_gen = plays_gen;
    }
    for (int k = 0; k < 3; k++)
        out[k] = c_cnt[k];
}

int ui_smart_kind(void) { return (int)smart_kind; }
int ui_smart_track_count(void) { return smart_n; }

int ui_smart_get_track(int i, ui_smart_entry_t *out)
{
    if (!out || i < 0 || i >= smart_n)
        return -1;
    const idx_t *idx = index_get();
    if (!idx)
        return -1;
    int tid = smart_ids[i];
    if (tid < 0 || tid >= idx->n)
        return -1;
    const idx_track_t *t = &idx->t[tid];
    memset(out, 0, sizeof *out);
    snprintf(out->path, sizeof out->path, "%s", t->path ? t->path : "");
    snprintf(out->title, sizeof out->title, "%s", t->title ? t->title : "");
    snprintf(out->artist, sizeof out->artist, "%s", t->artist ? t->artist : "");
    out->plays = t->path ? ui_plays_of(t->path) : 0;
    out->mtime = t->mtime;
    return 0;
}

static void smart_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
    case ACT_PREV:
        list_move(&smart_cursor, &smart_top, smart_n, rows(), a);
        break;
    case ACT_PLAYPAUSE:
        if (smart_n > 0) {
            play_paths(smart_get_path, smart_n, smart_cursor);
            dirty = 1;
        }
        break;
    case ACT_BACK:
        mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        dirty = 1;
        break;
    default:
        break;
    }
}

/* ---- A-B Loop, Beat-Jump, LRC Synced Lyrics Scrubber & Sleep Fade APIs ---- */

int ui_ab_set_a(void)
{
    if (!cur_path[0])
        return -1;
    ab_a = (long long)engine_elapsed_ms();
    ab_b = -1;
    show_toast("Repeat starts here");
    dirty = 1;
    return 0;
}

int ui_ab_set_b(void)
{
    if (!cur_path[0])
        return -1;
    unsigned long long len = engine_length_ms();
    long long el = (long long)engine_elapsed_ms();
    if (ab_a < 0)
        ab_a = el > 4000 ? el - 4000 : 0;
    if (el < ab_a + AB_MIN_MS) {
        long long fallback_b = ab_a + 4000;
        if (len > 0 && fallback_b > (long long)len)
            fallback_b = (long long)len;
        if (fallback_b < ab_a + AB_MIN_MS)
            return -1;
        ab_b = fallback_b;
    } else {
        ab_b = el;
    }
    engine_seek((unsigned long long)ab_a);
    show_toast("A-B repeat on");
    dirty = 1;
    return 0;
}

int ui_ab_clear(void)
{
    ab_a = ab_b = -1;
    show_toast("A-B repeat off");
    dirty = 1;
    return 0;
}

void ui_ab_state(long long *a_ms, long long *b_ms)
{
    if (a_ms) *a_ms = ab_a;
    if (b_ms) *b_ms = ab_b;
}

int ui_beat_jump(int delta_ms)
{
    if (!cur_path[0])
        return -1;
    unsigned long long len = engine_length_ms();
    long long target = (long long)engine_elapsed_ms() + (long long)delta_ms;
    if (target < 0)
        target = 0;
    if (len > 500 && target > (long long)(len - 500))
        target = (long long)(len - 500);
    engine_seek((unsigned long long)target);
    dirty = 1;
    return 0;
}

int ui_now_view_get(void) { return opt_view; }

int ui_now_view_set(int view)
{
    if (view < 0 || view >= N_VIEWS)
        return -1;
    opt_view = view;
    settings_save_int("np_view", opt_view);
    dirty = 1;
    return 0;
}

int ui_lyrics_count(void)
{
    lyr_sync();
    return lyr.n;
}

int ui_lyrics_synced(void)
{
    lyr_sync();
    return lyr.synced ? 1 : 0;
}

int ui_lyrics_active_line(void)
{
    lyr_sync();
    return lyr_line(engine_elapsed_ms(), engine_length_ms());
}

int ui_lyrics_get_line(int i, long long *ms_out, char *text_out, size_t cap)
{
    lyr_sync();
    if (i < 0 || i >= lyr.n)
        return -1;
    if (ms_out)
        *ms_out = (long long)lyr.line[i].ms;
    if (text_out && cap > 0)
        snprintf(text_out, cap, "%s", lrc_text(&lyr, i));
    return 0;
}

int ui_lyrics_jump(int i)
{
    lyr_sync();
    if (!cur_path[0] || i < 0 || i >= lyr.n || !lyr.synced || lyr.line[i].ms < 0)
        return -1;
    engine_seek((unsigned long long)lyr.line[i].ms);
    opt_view = VIEW_LYRICS;
    settings_save_int("np_view", opt_view);
    if (mode != MODE_NOW)
        open_now();
    dirty = 1;
    return 0;
}

static void sleep_cancel_fade_restore(void)
{
    if (sleep_fade_active && sleep_base_vol >= 0)
        engine_set_volume(sleep_base_vol);
    sleep_fade_active = 0;
    sleep_base_vol = -1;
}

int ui_sleep_set(int m)
{
    if (m != 0 && m != 15 && m != 30 && m != 60 && m != -1)
        return -1;
    sleep_cancel_fade_restore();
    sleep_ended = 0;
    sleep_mode_val = m;
    if (m == 0) {
        sleep_until = 0;
        opt_sleep = 0;
        show_toast("Sleep timer off");
    } else if (m == -1) {
        sleep_until = 0;
        opt_sleep = 0;
        show_toast("Sleeps after this song");
    } else {
        sleep_until = now_cache + (long)m * 60000L;
        opt_sleep = (m == 15) ? 1 : (m == 30) ? 2 : 4;
        char msg[32];
        snprintf(msg, sizeof msg, "Sleeps in %d min", m);
        show_toast(msg);
    }
    dirty = 1;
    return 0;
}

/* The sleep timer's next choice (d: +1 or -1): Off, the times in
 * sleep_min[], the end of the track. */
static void sleep_step(int d)
{
    int i = sleep_mode_val == -1 ? N_SLEEP : opt_sleep;
    i = (i + d + N_SLEEP + 1) % (N_SLEEP + 1);
    sleep_cancel_fade_restore();
    sleep_ended = 0;
    opt_sleep = i < N_SLEEP ? i : 0;
    sleep_mode_val = i < N_SLEEP ? sleep_min[i] : -1;
    sleep_until = opt_sleep ? now_cache + sleep_min[opt_sleep] * 60000L : 0;
}

static void sleep_text(char *out, unsigned size)
{
    long left = (sleep_until - now_cache + 59999) / 60000;
    if (sleep_until)
        snprintf(out, size, "%ld min", left < 0 ? 0 : left);
    else
        snprintf(out, size, "%s", sleep_mode_val == -1 ? "End of song" : "Off");
}

void ui_sleep_status(int *mode_out, int *rem_sec_out, int *fading_out)
{
    if (mode_out) *mode_out = sleep_mode_val;
    if (fading_out) *fading_out = sleep_fade_active;
    if (rem_sec_out) {
        if (sleep_until > 0) {
            long rem_ms = sleep_until - now_cache;
            *rem_sec_out = rem_ms > 0 ? (int)((rem_ms + 999L) / 1000L) : 0;
        } else if (sleep_mode_val == -1 && cur_path[0]) {
            unsigned long long len = engine_length_ms();
            unsigned long long el = engine_elapsed_ms();
            *rem_sec_out = len > el ? (int)((len - el + 999ULL) / 1000ULL) : 0;
        } else {
            *rem_sec_out = 0;
        }
    }
}

/* ---- Gapless CUE Sheet Album Splitting + ReplayGain & AutoEQ APIs ---- */
static cue_sheet_t active_cue;
static char active_cue_dir[LIB_PATH];
static char cue_file[CUE_STR_MAX];          /* the sheet's FILE that plays now */
static int cue_loaded = 0;
static int cue_cursor = 0;
static int cue_top = 0;

int ui_cue_open_path(const char *cue_path)
{
    if (!cue_path || !*cue_path)
        return -1;
    FILE *f = fopen(cue_path, "rb");
    if (!f) {
        show_toast("Cannot read that CUE file");
        return -1;
    }
    char *buf = malloc(65536u);
    if (!buf) {
        fclose(f);
        return -1;
    }
    size_t rd = fread(buf, 1, 65535u, f);
    buf[rd] = '\0';
    int too_long = rd == 65535u && fgetc(f) != EOF;
    fclose(f);
    if (too_long) {                      /* cut, it would lose tracks without a word */
        free(buf);
        show_toast("That CUE file is too long");
        return -1;
    }
    int rc = cue_parse(buf, 0, &active_cue);
    free(buf);
    if (rc != 0 || active_cue.ntracks <= 0) {
        show_toast("That CUE file has a mistake");
        return -1;
    }
    snprintf(active_cue_dir, sizeof active_cue_dir, "%s", cue_path);
    char *slash = strrchr(active_cue_dir, '/');
    if (slash) *slash = '\0';
    else snprintf(active_cue_dir, sizeof active_cue_dir, "%s", root);
    cue_loaded = 1;
    cue_cursor = 0;
    cue_top = 0;
    mode = MODE_CUE;
    dirty = 1;
    return 0;
}

int ui_cue_open_first(void)
{
    /* Search root and first-level folders for a .cue album image */
    DIR *d = opendir(root);
    if (!d)
        return -1;
    char found[LIB_PATH] = "";
    struct dirent *de;
    while ((de = readdir(d)) != NULL && !found[0]) {
        if (de->d_name[0] == '.') continue;
        char full[LIB_PATH];
        if (lib_join(full, sizeof full, root, de->d_name) != 0) continue;
        if (lib_is_cue(de->d_name)) {
            snprintf(found, sizeof found, "%s", full);
            break;
        }
        struct stat st;
        if (stat(full, &st) == 0 && S_ISDIR(st.st_mode)) {
            DIR *sd = opendir(full);
            if (!sd) continue;
            struct dirent *sde;
            while ((sde = readdir(sd)) != NULL) {
                if (lib_is_cue(sde->d_name)) {
                    (void)lib_join(found, sizeof found, full, sde->d_name);
                    break;
                }
            }
            closedir(sd);
        }
    }
    closedir(d);
    if (!found[0]) {
        show_toast("No CUE file on the card");
        return -1;
    }
    return ui_cue_open_path(found);
}

static void cue_apply_track_tags(int track_idx)
{
    if (!cue_loaded || track_idx < 0 || track_idx >= active_cue.ntracks)
        return;
    const cue_track_t *tr = &active_cue.tracks[track_idx];
    cue_track_idx = track_idx;
    cue_cursor = track_idx;
    int vis = rows();
    if (cue_cursor < cue_top)
        cue_top = cue_cursor;
    if (cue_cursor >= cue_top + vis)
        cue_top = cue_cursor - vis + 1;
    if (cue_top < 0)
        cue_top = 0;

    if (tr->title[0])
        snprintf(cur_tags.title, sizeof cur_tags.title, "%02d. %s", tr->number, tr->title);
    else
        snprintf(cur_tags.title, sizeof cur_tags.title, "Track %02d", tr->number);
    if (tr->performer[0])
        snprintf(cur_tags.artist, sizeof cur_tags.artist, "%s", tr->performer);
    else if (active_cue.performer[0])
        snprintf(cur_tags.artist, sizeof cur_tags.artist, "%s", active_cue.performer);
    if (active_cue.title[0])
        snprintf(cur_tags.album, sizeof cur_tags.album, "%s", active_cue.title);
}

static void cue_sync_live(void)
{
    if (!cue_playing || !cue_loaded || active_cue.ntracks <= 0)
        return;
    if (!cur_path[0] || strcmp(cur_path, cue_audio_path) != 0) {
        cue_playing = 0;
        cue_track_idx = -1;
        return;
    }
    eng_state_t st = engine_state();
    if (st == ENG_STOPPED)
        return;
    unsigned long long total = engine_length_ms();
    for (int i = active_cue.ntracks - 1; i >= 0; i--) {   /* the last track of this file */
        cue_track_t *last = &active_cue.tracks[i];
        if (strcmp(last->file, cue_file) != 0)
            continue;
        if (total > last->start_ms && last->end_ms == 0)
            last->end_ms = total;
        break;
    }

    unsigned long long el = engine_elapsed_ms();
    if (opt_repeat == REP_ONE && cue_track_idx >= 0 && cue_track_idx < active_cue.ntracks) {
        const cue_track_t *cur = &active_cue.tracks[cue_track_idx];
        if (cur->end_ms > cur->start_ms && el >= cur->end_ms) {
            engine_seek((unsigned long long)cur->start_ms);
            dirty = 1;
            return;
        }
    }
    int live_idx = cue_track_in_file(&active_cue, cue_file, el);
    if (live_idx >= 0 && live_idx != cue_track_idx) {
        cue_apply_track_tags(live_idx);
        dirty = 1;
    }
}

static int cue_jump_track(int track_idx, int show_msg)
{
    if (!cue_loaded || track_idx < 0 || track_idx >= active_cue.ntracks || dac_has_jack())
        return -1;
    const cue_track_t *tr = &active_cue.tracks[track_idx];
    char audio_path[LIB_PATH];
    const char *file = tr->file[0] ? tr->file : active_cue.file;
    if (lib_join(audio_path, sizeof audio_path, active_cue_dir, file) != 0)
        return -1;

    int same_live = cue_playing && cur_path[0] &&
                    strcmp(cur_path, audio_path) == 0 &&
                    engine_state() != ENG_STOPPED;
    if (same_live) {
        engine_seek((unsigned long long)tr->start_ms);
    } else {
        siggen_stop();
        if (engine_play_at(audio_path, (unsigned long long)tr->start_ms) != 0) {
            show_toast("The CUE file's music is missing");
            return -1;
        }
        track_info(audio_path);
        pidx = -1;
        off_list(0);
        engine_set_next(NULL);
        pos_save_at = now_cache + POS_SAVE_MS;
    }
    cue_playing = 1;
    snprintf(cue_audio_path, sizeof cue_audio_path, "%s", audio_path);
    snprintf(cue_file, sizeof cue_file, "%s", file);
    cue_apply_track_tags(track_idx);
    if (show_msg) {
        char msg[48];
        snprintf(msg, sizeof msg, "%02d. %.32s", tr->number, tr->title);
        show_toast(msg);
    }
    dirty = 1;
    return 0;
}

/* Next (dir > 0) or previous CUE track: 0 when it moved, 1 at the end of
 * the sheet, -1 when nothing could play. */
static int cue_skip(int dir)
{
    if (!cue_playing || !cue_loaded || active_cue.ntracks <= 0)
        return -1;
    cue_sync_live();
    int cur = cue_track_idx >= 0 ? cue_track_idx : 0;
    if (dir > 0) {
        if (cur + 1 < active_cue.ntracks)
            return cue_jump_track(cur + 1, 1);
        if (opt_repeat == REP_ALL)
            return cue_jump_track(0, 1);
        show_toast("End of the album");
        return 1;
    }
    unsigned long long el = engine_elapsed_ms();
    uint64_t start = active_cue.tracks[cur].start_ms;
    unsigned long long in_tr = el > start ? el - start : 0;
    if (in_tr > 3000ULL)
        return cue_jump_track(cur, 0);
    if (cur > 0)
        return cue_jump_track(cur - 1, 1);
    if (opt_repeat != REP_OFF)
        return cue_jump_track(active_cue.ntracks - 1, 1);
    return cue_jump_track(0, 0);
}

int ui_cue_play_track(int track_idx)
{
    if (cue_jump_track(track_idx, 1) != 0)
        return -1;
    now_back = MODE_CUE;
    mode = MODE_NOW;
    dirty = 1;
    return 0;
}

static void cue_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
    case ACT_PREV:
        list_move(&cue_cursor, &cue_top, active_cue.ntracks, rows(), a);
        break;
    case ACT_PLAYPAUSE:
        (void)ui_cue_play_track(cue_cursor);
        break;
    case ACT_BACK:
        mode = MODE_BROWSE;
        dirty = 1;
        break;
    default:
        break;
    }
}

void ui_cue_status(int *active, int *ntracks, int *cursor_idx,
                   char *album, size_t acap, char *track_title, size_t tcap)
{
    if (cue_playing)
        cue_sync_live();
    int cur = (cue_playing && cue_track_idx >= 0) ? cue_track_idx : cue_cursor;
    if (active) *active = cue_loaded;
    if (ntracks) *ntracks = cue_loaded ? active_cue.ntracks : 0;
    if (cursor_idx) *cursor_idx = cur;
    if (album && acap) snprintf(album, acap, "%s", cue_loaded ? active_cue.title : "");
    if (track_title && tcap) {
        const char *tt = (cue_loaded && cur >= 0 && cur < active_cue.ntracks)
                             ? active_cue.tracks[cur].title : "";
        snprintf(track_title, tcap, "%s", tt);
    }
}

int ui_replaygain_get(void) { return opt_rg; }

int ui_replaygain_set(int rg_mode)
{
    if (rg_mode < 0 || rg_mode > 2)
        return -1;
    opt_rg = rg_mode;
    settings_save_int("replaygain", opt_rg);
    engine_set_replaygain(opt_rg);
    show_toast(opt_rg == 0 ? "ReplayGain: Off" : opt_rg == 1 ? "ReplayGain: Track" : "ReplayGain: Album");
    dirty = 1;
    return 0;
}

int ui_wifi_radar_export_csv(void)
{
    errno = 0;
    int n = wifi_export_bssid_csv(NULL, 0);
    if (n >= 0)
        show_toast("Networks saved to the card");
    else
        fail_toast("Could not save the list", errno, "");
    dirty = 1;
    return n;
}

void ui_wifi_radar_select_ch(int ch)
{
    wifi_select_channel(ch);
    dirty = 1;
}

int ui_speed_get(void)
{
    return engine_speed();
}

static void speed_apply(int pct)
{
    opt_speed = pct;
    engine_set_speed(pct);
    settings_save_int("speed_pct", pct);
}

/* The next of 0.75x, 1x, 1.25x (d: +1 or -1). */
static void speed_step(int d)
{
    static const int pcts[] = {75, 100, 125};
    int i = opt_speed == 75 ? 0 : opt_speed == 125 ? 2 : 1;
    speed_apply(pcts[(i + d + 3) % 3]);
}

static const char *speed_name(void)
{
    return opt_speed == 75 ? "0.75x" : opt_speed == 125 ? "1.25x" : "1x";
}

int ui_speed_set(int pct)
{
    if (pct != 75 && pct != 100 && pct != 125)
        return -1;
    speed_apply(pct);
    show_toast(pct == 75 ? "Practice: 0.75x (pitch locked)"
               : pct == 125 ? "Practice: 1.25x (pitch locked)"
                            : "Speed: 1.00x (bit-exact)");
    dirty = 1;
    return 0;
}

int ui_bookmark_count(void)
{
    return bm_store.count;
}

int ui_bookmark_get(int idx, v1_bookmark_t *out)
{
    if (!out || idx < 0 || idx >= bm_store.count)
        return -1;
    *out = bm_store.items[idx];
    return 0;
}

int ui_bookmark_save_current(void)
{
    const char *p = cur_path[0] ? cur_path : resume_path;
    if (!p || !p[0])
        return -1;
    unsigned long long pos_ms = cur_path[0] ? engine_elapsed_ms() : resume_ms;
    if (v1_bm_set(&bm_store, p, (uint64_t)pos_ms, (int64_t)time(NULL)) != 0)
        return -1;
    (void)v1_bm_save_settings(&bm_store);
    bm_dirty = 0;
    show_toast("Folder bookmark saved");
    dirty = 1;
    return 0;
}

int ui_bookmark_jump(int idx)
{
    if (idx < 0 || idx >= bm_store.count)
        return -1;
    v1_bookmark_t bm = bm_store.items[idx];
    if (bm.track_path[0] == '\0')
        return -1;
    /* Update directory and load bookmarked track at its saved position */
    snprintf(dir, sizeof dir, "%s", bm.folder);
    reload(base_name(bm.track_path));
    snprintf(resume_path, sizeof resume_path, "%s", bm.track_path);
    resume_ms = bm.pos_ms;
    int saved_opt_resume = opt_resume;
    opt_resume = 1;
    start_track(bm.track_path, 1);
    opt_resume = saved_opt_resume;
    show_toast("Back at the bookmark");
    dirty = 1;
    return 0;
}

int ui_bookmark_clear(int idx)
{
    if (v1_bm_remove(&bm_store, idx) != 0)
        return -1;
    (void)v1_bm_save_settings(&bm_store);
    bm_dirty = 0;
    show_toast("Folder bookmark removed");
    dirty = 1;
    return 0;
}

static void eq_changed(int save);
static const char *sound_name(void);
static void aeq_open(void);
static int aeq_use(int i, char say[64]);

int ui_autoeq_count(void)
{
    char folder[LIB_PATH];
    aeq_n = aeq_find(root, aeq_files, AEQ_FILES, folder, sizeof folder);
    return aeq_n;
}

int ui_autoeq_profile_name(int idx, char *out, size_t cap)
{
    if (aeq_n == 0)
        (void)ui_autoeq_count();
    if (idx < 0 || idx >= aeq_n || !out || !cap)
        return -1;
    aeq_name(aeq_files[idx], out, (unsigned)cap);
    return 0;
}

int ui_autoeq_apply(int idx)
{
    if (idx < 0) {
        eq_cfg.on = 0;
        eq_changed(1);
        show_toast("AutoEQ off");
        dirty = 1;
        return 0;
    }
    if (aeq_n == 0)
        (void)ui_autoeq_count();
    if (idx >= aeq_n)
        return -1;
    char say[64];
    (void)aeq_use(idx, say);
    if (say[0])
        show_toast(say);
    dirty = 1;
    return 0;
}

const char *ui_autoeq_active_name(void) { return aeq_has_cur ? aeq_cur_name : ""; }
int ui_autoeq_eq_on(void) { return eq_cfg.on ? 1 : 0; }

/* ---- Bluetooth headphones (bthp.h) ---- */

static int hp_cursor, hp_top;
static int hp_boot;                  /* connect at the first tick */
static int hp_look;                  /* search once the radio is on */
static int hp_music;                 /* the music goes to them */
static unsigned hp_rate, hp_bits;    /* as told to the engine */
static char hp_forget[18];           /* hold Play again to forget this one */

/* A message that no key asked for: it stays a little longer. */
static void hp_toast(const char *msg)
{
    show_toast(msg);
    toast_until = now_cache + 2 * TOAST_MS;
}

static const char *hp_name(const char *mac)
{
    const bthp_dev_t *d = bthp_find(&hp, mac);
    return d && d->name[0] ? d->name : mac;
}

static void hp_last(char *mac, unsigned size)
{
    char p[256];
    mac[0] = '\0';
    settings_path(p, sizeof p, "bthp_mac");
    FILE *f = fopen(p, "r");
    if (!f)
        return;
    if (fgets(mac, (int)size, f))
        mac[strcspn(mac, "\r\n")] = '\0';
    fclose(f);
}

static void hp_start(void)
{
    char mac[18];
    hp_last(mac, sizeof mac);
    tagui_pause();
    if (bthp_start(&hp, mac, now_cache) != 0)
        show_toast("Bluetooth did not start");
}

/* The rows: headphones, then "Search", then "Turn off". */
static int hp_rows(int idx[BTHP_MAX])
{
    int n = 0;
    for (int pass = 1; pass >= 0; pass--)       /* paired ones first */
        for (int i = 0; i < hp.ndev; i++)
            if (hp.dev[i].audio && hp.dev[i].paired == pass)
                idx[n++] = i;
    return n;
}

static void open_bthp(void)
{
    if (dac_has_jack())
        return;
    if (bt_inited && bt_dac.state != BTD_OFF && bt_dac.state != BTD_FAILED) {
        show_toast("Stop Bluetooth DAC first");
        return;
    }
    hp_cursor = hp_top = 0;
    hp_forget[0] = '\0';
    if (hp.state == HP_OFF) {
        hp_start();
        hp_look = !hp.want[0];
    }
    mode = MODE_BTHP;
    dirty = 1;
}

/* The music back to the jack, paused if it was playing. */
static void hp_to_jack(const char *why)
{
    int was = engine_state() == ENG_PLAYING;
    hp_music = 0;
    engine_set_output(NULL, 0, 0);
    save_position();
    hp_toast(was ? "Headphones gone: paused" : why);
}

static void hp_off(void)
{
    settings_save_int("bthp_on", 0);
    bthp_stop(&hp);
}

/* ---- Battery: use since the cable came out, and what saves power ---- */

#define POWER_TICK_MS 5000
#define WIFI_IDLE_MS 180000              /* unused this long on battery: the radio goes off */

static void battlog_read(void)
{
    char p[LIB_PATH], text[4096];
    settings_path(p, sizeof p, "battery");
    FILE *f = fopen(p, "r");
    battlog_init(&batt_log);
    if (!f)
        return;
    text[fread(text, 1, sizeof text - 1, f)] = '\0';
    fclose(f);
    (void)battlog_load(&batt_log, text);
}

static void battlog_write(void)
{
    char text[4096];
    battlog_save(&batt_log, text, sizeof text);
    settings_write("battery", text);
}

/* Something is on the network, or about to be. */
static int wifi_in_use(void)
{
    return mode == MODE_WIFI || mode == MODE_NETDIAG || mode == MODE_PROF || mode == MODE_THROW || mode == MODE_WAKE ||
           mode == MODE_AIR || cast_listening() || roomui_busy() || wifi_bg_active();
}

static void wifi_save_tick(long now_ms)
{
    int keep = !opt_wifisave || batt_charging;
    if (wifi_boot) {
        if (batt_pct < 0 && now_ms - power_from < POWER_TICK_MS)
            return;                      /* cable or battery: not known yet */
        wifi_boot = 0;
        if (keep || batt_pct < 0)
            wifi_init();
        else
            wifi_asleep = 1;
    }
    if (keep || wifi_in_use()) {
        wifi_used_ms = now_ms;
        if (wifi_asleep) {
            wifi_asleep = 0;
            if (keep)
                wifi_init();             /* join again, as at a start */
        }
    } else if (now_ms - wifi_used_ms >= WIFI_IDLE_MS && batt_pct >= 0 && wifi_radio_on()) {
        wifi_off();
        wifi_asleep = 1;
        dirty = 1;
    }
}

static void power_tick(long now_ms)
{
    if (!power_from) {
        power_from = wifi_used_ms = now_ms ? now_ms : 1;
        power_next = 0;
    }
    if (now_ms < power_next)
        return;
    power_next = now_ms + (wifi_boot ? 250 : POWER_TICK_MS);
    wifi_save_tick(now_ms);
    battnow_t s = {batt_pct, batt_charging, screen_on, engine_state() == ENG_PLAYING,
                   wifi_radio_on()};
    if (battlog_tick(&batt_log, now_ms, &s)) {
        battlog_write();
        if (mode == MODE_BATTERY || mode == MODE_GROUP)
            dirty = 1;
    }
}

/* "83% · 9 h left" */
static void battery_text(char *out, unsigned size)
{
    char t[24];
    int left = battlog_left_min(&batt_log);
    if (batt_pct < 0) {
        snprintf(out, size, "Unknown");
    } else if (batt_charging) {
        snprintf(out, size, batt_pct >= 100 ? "%d%% · Full" : "%d%% · Charging", batt_pct);
    } else if (left >= 0) {
        battlog_time(left >= 120 ? (left + 30) / 60 * 60 : left / 10 * 10, t, sizeof t);
        snprintf(out, size, "%d%% · %s left", batt_pct, t);
    } else {
        snprintf(out, size, "%d%%", batt_pct);
    }
}

static void battery_action(action_t a)
{
    if (a == ACT_BACK) {
        mode = MODE_HOME;       /* ui_action: Settings, on Battery */
        dirty = 1;
    }
}

static void hp_tick(long now_ms)
{
    if (hp_boot) {
        hp_boot = 0;
        hp_start();
    }
    int tried = hp.retry;
    if (bthp_tick(&hp, now_ms) && (mode == MODE_BTHP || mode == MODE_HOME || mode == MODE_NOW || mode == MODE_GROUP))
        dirty = 1;
    if (hp.state == HP_READY) {
        if (tried && !hp.retry && !hp.mac[0])
            settings_save_int("bthp_on", 0);     /* not here: the next start leaves them */
        if (hp_look) {
            hp_look = 0;
            bthp_search(&hp);
        }
    }
    if (hp.state == HP_ON && (!hp_music || hp.rate != hp_rate || hp.bits != hp_bits)) {
        if (!hp_music) {
            char m[64];
            snprintf(m, sizeof m, "Music to %s", hp_name(hp.mac));
            hp_toast(m);
            settings_write("bthp_mac", hp.mac);
            settings_save_int("bthp_on", 1);
        }
        hp_music = 1;
        hp_rate = hp.rate;
        hp_bits = hp.bits;
        engine_set_output(hp.mac, hp_rate, hp_bits);
    } else if (hp.state != HP_ON && hp_music) {
        hp_to_jack("Music to the jack");
    }
    if (engine_output_lost()) {
        save_position();
        hp_toast("Headphones silent: paused");
    }
    input_bt(hp_music);
}

static void bthp_action(action_t a)
{
    int idx[BTHP_MAX], n = hp_rows(idx), total = n + 2;
    if (hp_cursor >= total)
        hp_cursor = total - 1;
    const bthp_dev_t *d = hp_cursor < n ? &hp.dev[idx[hp_cursor]] : NULL;
    if (a != ACT_PLAY_HOLD)
        hp_forget[0] = '\0';
    switch (a) {
    case ACT_NEXT:
        hp_cursor = (hp_cursor + 1) % total;
        break;
    case ACT_PREV:
        hp_cursor = (hp_cursor + total - 1) % total;
        break;
    case ACT_PLAYPAUSE:
        if (d) {
            if (strcmp(d->mac, hp.mac) == 0) {
                bthp_disconnect(&hp);
                settings_save_int("bthp_on", 0);
            } else if (bthp_connect(&hp, d->mac) != 0) {
                show_toast("Bluetooth is not ready");
            }
        } else if (hp_cursor == n) {
            if (hp.state == HP_OFF) {
                hp_start();
                hp_look = 1;
            } else if (hp.state == HP_READY) {
                bthp_search(&hp);
            } else if (hp.state == HP_ON) {
                show_toast("Disconnect first");
            }
        } else {
            hp_off();
            mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        }
        break;
    case ACT_PLAY_HOLD:
        if (!d || !d->paired)
            break;
        if (strcmp(hp_forget, d->mac) == 0) {
            bthp_forget(&hp, d->mac);
            hp_forget[0] = '\0';
            show_toast("Forgotten");
        } else {
            snprintf(hp_forget, sizeof hp_forget, "%s", d->mac);
            show_toast("Hold again to forget");
        }
        break;
    case ACT_BACK:
        mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        break;
    default:
        break;
    }
    dirty = 1;
}

/* A button on the headphones: the music only, whatever is on the screen. */
static void bt_key(action_t a)
{
    rc_cmd_t c;
    char err[64];
    memset(&c, 0, sizeof c);
    c.verb = a == ACT_BT_NEXT ? RC_NEXT : a == ACT_BT_PREV ? RC_PREV : a == ACT_BT_STOP ? RC_PAUSE
                                                                                        : RC_TOGGLE;
    (void)ui_remote(&c, err, sizeof err);
}

/* ---- Bluetooth DAC (A2DP sink, docs/bt-dac.md) ---- */

static void bt_ensure_init(void)
{
    if (!bt_inited) {
        btdac_init(&bt_dac);
        bt_inited = 1;
    }
}

static void open_btdac(void)
{
    bt_ensure_init();
    mode = MODE_BTDAC;
    dirty = 1;
}

/* Turns the sink on: the player lets go of the DAC first. */
static void btdac_begin(void)
{
    bt_ensure_init();
    if (bt_dac.state != BTD_OFF && bt_dac.state != BTD_FAILED)
        return;
    if (dac_has_jack())
        return;
    save_position();
    if (hp.state != HP_OFF) {            /* one radio, one use at a time */
        if (hp_music)
            hp_to_jack("Headphones off");
        bthp_quit(&hp);
    }
    jack_take();         /* waits for the engine (fade included) before the DAC is free */
    jack_lent = 0;       /* the Bluetooth DAC does not give the jack back to the song */
    tagui_pause();
    if (btdac_start(&bt_dac) != 0)
        show_toast(bt_dac.msg[0] ? bt_dac.msg : "Bluetooth DAC failed");
    dirty = 1;
}

static void btdac_action(action_t a)
{
    bt_ensure_init();
    switch (a) {
    case ACT_PLAYPAUSE:
        if (bt_dac.state == BTD_OFF || bt_dac.state == BTD_FAILED)
            btdac_begin();
        else
            btdac_stop(&bt_dac);
        dirty = 1;
        break;
    case ACT_BACK:
        btdac_stop(&bt_dac);
        mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        dirty = 1;
        break;
    default:
        break;
    }
}

/* ---- Ducky Script (HID keyboard injection, docs/security.md scope: a script
 * from the card typing into whatever has focus — no built-in payload, see
 * tools/ducky-examples/README.md) ---- */
#define DUCK_FILES_MAX 16
#define DUCK_SCRIPT_MAX 16384
static char duck_paths[DUCK_FILES_MAX][LIB_PATH];
static char duck_labels[DUCK_FILES_MAX][48];
static int duck_n = 0;
static int duck_idx = 0;
static ducky_summary_t duck_sum;
static int duck_sum_ok = 0;
static ducky_status_t duck_run_status;
static int duck_run_ok = -2;   /* -2 not run yet, 0 ok, -1 error, >0 stopped early */

/* The run itself happens on a worker thread so DELAYs (up to 600000 ms each)
 * don't freeze input/drawing. Everything below is only touched with duck_mu
 * held, except duck_running/duck_run_ok/duck_run_status which the poller in
 * ui_tick() also reads under the lock. */
static pthread_mutex_t duck_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_t duck_thread;
static int duck_running = 0;      /* thread is alive and running a script */
static int duck_abort_req = 0;    /* BACK/PLAY asked the thread to stop */
static int duck_was_running = 0;  /* edge-detect for the ui_tick poller */

static void duck_add_dir(const char *sub)
{
    char dpath[LIB_PATH];
    if (sub && *sub) {
        if (lib_join(dpath, sizeof dpath, root, sub) != 0)
            return;                       /* too long: not some cut-off folder */
    } else {
        snprintf(dpath, sizeof dpath, "%s", root);
    }
    DIR *d = opendir(dpath);
    if (!d)
        return;
    struct dirent *de;
    while ((de = readdir(d)) != NULL && duck_n < DUCK_FILES_MAX) {
        if (de->d_name[0] == '.')
            continue;
        size_t nlen = strlen(de->d_name);
        if (nlen < 4 || strcasecmp(de->d_name + nlen - 4, ".txt") != 0)
            continue;
        char full[LIB_PATH];
        if (lib_join(full, sizeof full, dpath, de->d_name) != 0)
            continue;
        struct stat st;
        if (stat(full, &st) != 0 || !S_ISREG(st.st_mode))
            continue;
        snprintf(duck_paths[duck_n], sizeof duck_paths[duck_n], "%s", full);
        {
            char b[47];
            snprintf(duck_labels[duck_n], sizeof duck_labels[duck_n], "%s",
                     gfx_utf8_prefix(b, sizeof b, de->d_name, 46));
        }
        duck_n++;
    }
    closedir(d);
}

static size_t duck_read_script(const char *path, char *buf, size_t cap)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    size_t len = fread(buf, 1, cap - 1, f);
    fclose(f);
    buf[len] = '\0';
    return len;
}

static void duck_validate_current(void)
{
    static char buf[DUCK_SCRIPT_MAX];
    duck_sum_ok = 0;
    if (duck_n == 0 || duck_idx < 0 || duck_idx >= duck_n)
        return;
    if (duck_read_script(duck_paths[duck_idx], buf, sizeof buf) == 0)
        return;
    if (ducky_validate(buf, &duck_sum) == 0)
        duck_sum_ok = 1;
}

/* By name, as the other scripts are. */
static void duck_sort(void)
{
    char p[LIB_PATH], l[48];
    for (int i = 1; i < duck_n; i++)
        for (int k = i; k > 0 && strcasecmp(duck_labels[k - 1], duck_labels[k]) > 0; k--) {
            memcpy(p, duck_paths[k], sizeof p), memcpy(l, duck_labels[k], sizeof l);
            memcpy(duck_paths[k], duck_paths[k - 1], sizeof p), memcpy(duck_labels[k], duck_labels[k - 1], sizeof l);
            memcpy(duck_paths[k - 1], p, sizeof p), memcpy(duck_labels[k - 1], l, sizeof l);
        }
}

static void duck_scan_card(void)
{
    duck_n = 0;
    duck_add_dir("ducky-examples");
    duck_sort();
    if (duck_idx >= duck_n)
        duck_idx = 0;
    duck_run_ok = -2;
    duck_validate_current();
}

static void open_scripts(void)
{
    duck_scan_card();
    scriptui_open(duck_labels, duck_n);
    mode = MODE_SCRIPTS;
    dirty = 1;
}

/* One script of the list that types: only now is the V1 a keyboard. */
static void open_ducky(int i)
{
    if (i < 0 || i >= duck_n)
        return;
    if (!usbdac_active() && usb_state == USB_OFF)
        uk_want(UK_KEYBOARD);
    duck_idx = i;
    duck_run_ok = -2;
    duck_validate_current();
    mode = MODE_DUCKY;
    dirty = 1;
}

typedef struct { hidkbd_t *kb; } duck_ctx_t;

/* Forwards each chord to the HID gadget and sleeps out each delay. nanosleep
 * (not usleep) because DELAY can legally be up to 600000 ms. Runs on the
 * worker thread; checks duck_abort_req so BACK/PLAY can cut a run short. */
static int duck_emit(void *ctxp, const ducky_event_t *ev)
{
    duck_ctx_t *ctx = (duck_ctx_t *)ctxp;
    pthread_mutex_lock(&duck_mu);
    int aborted = duck_abort_req;
    pthread_mutex_unlock(&duck_mu);
    if (aborted)
        return 1;
    if (ev->kind == DUCKY_EV_KEYS)
        return hidkbd_press(ctx->kb, &ev->rep);
    struct timespec ts;
    ts.tv_sec = ev->ms / 1000;
    ts.tv_nsec = (long)(ev->ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
    return 0;
}

/* Worker thread body. `arg` is a heap buffer (the script text) it owns and
 * frees. Never touches UI state directly — only duck_mu-guarded fields the
 * ui_tick() poller reads, same pattern as cover.c's background loader. */
static void *duck_thread_fn(void *arg)
{
    /* Lower this thread's own niceness (Linux: PRIO_PROCESS + gettid() targets
     * just this thread, not the whole process). On the V1's single core, each
     * keystroke's write()+usleep(2000) in hidkbd_press() was enough to delay
     * the render loop's next tick, showing up as a stutter synced to every
     * key typed out. Niced down, the scheduler prefers the render thread
     * whenever both are runnable, without slowing the script itself (it's
     * already usleep-bound, not CPU-bound). Best-effort: ignore failure. */
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);
    char *buf = (char *)arg;
    hidkbd_t *kb = hidkbd_open(NULL);
    int rc;
    ducky_status_t st;
    memset(&st, 0, sizeof st);
    if (!kb) {
        rc = -1;
        snprintf(st.msg, sizeof st.msg, "The V1 cannot type here");
    } else {
        duck_ctx_t ctx = { kb };
        rc = ducky_run(buf, duck_emit, &ctx, &st);
        hidkbd_close(kb);
    }
    free(buf);
    pthread_mutex_lock(&duck_mu);
    duck_run_ok = rc;
    duck_run_status = st;
    duck_running = 0;
    pthread_mutex_unlock(&duck_mu);
    return NULL;
}

/* Starts the selected script on the worker thread and returns immediately;
 * ui_tick() polls duck_running to update the screen and fire the toast when
 * it finishes, so input stays live for the whole run. */
static void duck_run_current(void)
{
    pthread_mutex_lock(&duck_mu);
    int already = duck_running;
    pthread_mutex_unlock(&duck_mu);
    if (already)
        return;
    if (duck_n == 0 || duck_idx < 0 || duck_idx >= duck_n)
        return;
    char *buf = malloc(DUCK_SCRIPT_MAX);
    if (!buf) {
        show_toast("Out of memory");
        return;
    }
    if (duck_read_script(duck_paths[duck_idx], buf, DUCK_SCRIPT_MAX) == 0) {
        free(buf);
        show_toast("Cannot read that script");
        return;
    }
    pthread_mutex_lock(&duck_mu);
    duck_abort_req = 0;
    duck_running = 1;
    pthread_mutex_unlock(&duck_mu);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&duck_thread, &attr, duck_thread_fn, buf) != 0) {
        pthread_mutex_lock(&duck_mu);
        duck_running = 0;
        pthread_mutex_unlock(&duck_mu);
        free(buf);
        show_toast("Could not start it");
    }
    pthread_attr_destroy(&attr);
    dirty = 1;
}

/* Polled every loop from ui_tick(): keeps the "Running…" screen live and
 * fires the done/error/stopped toast exactly once, right after the thread
 * finishes (edge-triggered on duck_was_running). */
static void duck_poll(long now_ms)
{
    pthread_mutex_lock(&duck_mu);
    int running_now = duck_running;
    int rc = duck_run_ok;
    ducky_status_t st = duck_run_status;
    pthread_mutex_unlock(&duck_mu);

    int on_screen = screen_on && mode == MODE_DUCKY;
    (void)now_ms;
    /* No periodic redraw while running: the "Running…" screen is static, so
     * re-flipping it on a timer bought nothing but a visible stutter on this
     * display. Redraw once on the running->done/error/stopped edge instead. */
    if (!running_now && duck_was_running) {
        if (on_screen) {
            if (rc == 0)
                show_toast("Script done");
            else if (rc < 0)
                show_toast(st.msg[0] ? st.msg : "The script failed");
            else
                show_toast("Stopped");
            dirty = 1;
        }
    }
    duck_was_running = running_now;
}

static void ducky_ui_action(action_t a)
{
    int running_now;
    pthread_mutex_lock(&duck_mu);
    running_now = duck_running;
    pthread_mutex_unlock(&duck_mu);
    switch (a) {
    case ACT_PLAYPAUSE:
        if (running_now) {
            pthread_mutex_lock(&duck_mu);
            duck_abort_req = 1;
            pthread_mutex_unlock(&duck_mu);
            show_toast("Stopping…");
            dirty = 1;
        } else {
            duck_run_current();
        }
        break;
    case ACT_BACK:
        if (running_now) {
            pthread_mutex_lock(&duck_mu);
            duck_abort_req = 1;
            pthread_mutex_unlock(&duck_mu);
            show_toast("Stopping…");
            dirty = 1;
        } else {
            uk_want(0);
            mode = MODE_SCRIPTS;
            dirty = 1;
        }
        break;
    default:
        break;
    }
}

static void shuffle_play(void);
static void grp_show(const hgroup_t *g);

static void set_goto(page_t p, int cursor);

/* Open one of the screens in the groups on Home. */
static mode_t_ tag_back;             /* where Back leaves Tag Watch to */
static int tag_alert;                /* it has something to show */

static void prof_jack(int mine)
{
    if (mine)
        jack_take();
    else
        jack_give();
}

/* Everything the radios hear around the V1 (prof_ui.c). Music from the jack plays
 * on, and stops only while the Profiler makes sounds itself. Bluetooth headphones
 * go: the radio does one thing at a time. */
static void open_profiler(void)
{
    if (dac_has_jack())
        return;
    if (bt_inited && bt_dac.state != BTD_OFF && bt_dac.state != BTD_FAILED) {
        show_toast("Stop Bluetooth DAC first");
        return;
    }
    siggen_stop();
    save_position();
    if (hp.state != HP_OFF) {
        if (hp_music)
            hp_to_jack("Headphones off");
        bthp_quit(&hp);
        jack_take();                         /* out loud all of a sudden: no; waits for the engine */
    }
    tagui_pause();
    jack_lent = 0;
    profui_set_jack(prof_jack);
    if (profui_open(now_cache) != 0) {
        show_toast(blehw_error());
        return;
    }
    mode = MODE_PROF;
    dirty = 1;
}

static long mono_ms(void);

/* May another program, or the radio, have the jack? */
static int jack_free(void)
{
    if (usbdac_active() || usb_state != USB_OFF)
        show_toast(usbdac_active() ? "Stop USB DAC first" : "Stop USB storage first");
    else if (bt_inited && bt_dac.state != BTD_OFF && bt_dac.state != BTD_FAILED)
        show_toast("Stop Bluetooth DAC first");
    else
        return 1;
    return 0;
}

/* Keys pressed in a program that left them to us: only a held Back counts, it ends it. */
static const volatile sig_atomic_t *stop_flag;
void ui_set_stop(const volatile sig_atomic_t *flag) { stop_flag = flag; }

static int guest_tick(void)
{
    action_t a;
    int end = stop_flag && *stop_flag;
    while (input_read(&a))
        end |= a == ACT_HOME;
    return end;
}

/* Gives screen, keys and jack away until the program ends, then takes all back: the song
 * goes on where it was. Never louder than the player is. */
static int guest_show(char *const argv[], const char *log, const char *watch, int *sound)
{
    siggen_stop();
    jack_take();
    int quiet = !audio_set_volume(engine_volume(), VOL_MAX, 0, engine_balance());
    if (sound)
        *sound = !quiet;
    long began = mono_ms();
    int rc = guest_run(argv, log, watch, guest_tick);
    audio_volume_unknown();
    (void)guest_tick();
    jack_give();
    gfx_invalidate();
    backlight_level(bright_values[opt_bright]);
    backlight_set(1);
    screen_on = 1;
    now_cache += mono_ms() - began;                      /* it may have been hours */
    last_key_ms = active_ms = now_cache;
    dirty = 1;
    return rc;
}

#define DOOM_BIN "/usr/data/player/bin/doom"
static void open_doom(void)
{
    char wad[LIB_PATH + 20], save[320], why[80];
    const char *bin = getenv("PLAYER_DOOM") ? getenv("PLAYER_DOOM") : DOOM_BIN;
    if (!jack_free())
        return;
    snprintf(wad, sizeof wad, "%s/doom/doom1.wad", root);
    if (doom_check(bin, wad, why, sizeof why) != 0) {
        show_toast(why);
        return;
    }
    settings_path(save, sizeof save, "doom");
    /* The samples would be at full level without the DAC's own volume: then no sound. */
    int hw = audio_set_volume(engine_volume(), VOL_MAX, 0, engine_balance());
    char *argv[] = {(char *)bin, wad, save, "-rot", "90", hw ? NULL : "-nosound", NULL};
    int rc = guest_show(argv, "/tmp/doom.log", NULL, NULL);
    if (rc != 0) {
        snprintf(why, sizeof why, "Doom: %s", guest_why(rc));
        show_toast(why);
    }
}

static void open_lab(void)
{
    if (!jack_free())
        return;
    labui_open();
    mode = MODE_LAB;
    dirty = 1;
}

static void lab_run(void)
{
    char *argv[] = {LAB_RUN, NULL};
    if (jack_free())
        labui_ran(guest_show(argv, LAB_LOG, LAB_RUN, NULL));
}

static void open_air(void)
{
    if (!jack_free())
        return;
    siggen_stop();
    jack_take();
    (void)audio_set_volume(engine_volume(), VOL_MAX, 0, engine_balance());
    airui_open(now_cache);
    mode = MODE_AIR;
    dirty = 1;
}

static int pin_allowed(int r)
{
    return r == R_CHAIN || r == R_RESUME || r == R_FADE || r == R_CROSSFADE ||
           r == R_READABLE || r == R_COMPACT || r == R_SLEEPEND || r == R_PLAYIDLE ||
           r == R_MAXVOL || r == R_BOOTVOL || r == R_BALANCE || r == R_RG ||
           r == R_XFEED || r == R_DYNEQ || r == R_LOUDNESS || r == R_TIMEOUT || r == R_BRIGHT || r == R_LOCK ||
           r == R_ACCENT || r == R_AALIST || r == R_AUTOOFF || r == R_WIFISAVE;
}

static void pins_build(void)
{
    hgroup_t *g = &hgroups[GRP_PINS];
    g->n = 0;
    for (int r = 0; r <= R_LOUDNESS; r++)
        if (pin_allowed(r) && (pin_mask & (1u << r)))
            g->items[g->n++] = SET(r);
}

static void grp_open(int g)
{
    if (g == GRP_PINS)
        pins_build();
    home_group = g;
    grp_cursor = grp_was[g];
    if (grp_cursor >= hgroups[g].n)
        grp_cursor = hgroups[g].n ? hgroups[g].n - 1 : 0;
    grp_top = 0;
    grp_show(&hgroups[g]);
    row_edit = 0;
    slide_from = 0;
    mode = MODE_GROUP;
    dirty = 1;
}

static void open_tile(int t)
{
    for (int g = 0; g < N_GRP; g++)
        if (grp_from[g].item == t) {
            grp_open(g);
            return;
        }
    switch (t) {
    case 1: mode = MODE_BROWSE; break;
    case 2: mode = MODE_ARTISTS; break;
    case 3: open_albums("", MODE_HOME); break;
    case 4: mode = MODE_SEARCH; s_focus = 0; search_run(1); break;
    case 14: mode = MODE_GENRES; break;
    case 15: open_playlists(); break;
    case 5: mode = MODE_RECENT; rec_cursor = rec_top = 0; break;
    case 6: mode = MODE_TOP; top_cursor = top_top = 0; break;
    case 8: mode = MODE_FAVS; break;
    case 11: open_dac(); return;
    case 16: open_modem(); return;
    case 17: open_ir(); return;
    case 18: open_siggen(); return;
    case 19: open_vault(); return;
    case 21: open_netdiag(); return;
    case 22: open_iso(); return;
    case 12: usb_begin(); return;
    case 24: open_serial(); return;
    case 25: ui_smart_open(SMART_RECENT_ADDED); return;
    case 26: ui_smart_open(SMART_UNPLAYED); return;
    case 28:
        menu_mode = MODE_HOME;   /* the whole card, not the current folder */
        shuffle_play();
        return;
    case 30: open_btdac(); return;
    case 32: open_sysinfo(); return;
    case 34: open_bthp(); return;
    case 41: open_profiler(); return;
    case 36:
        mode = MODE_SETTINGS;
        eq_edit = 0;
        set_goto(PAGE_EQ, EQ_ROW_ON);
        break;
    case 37:
        tag_back = MODE_HOME;
        tagui_open(now_cache);
        mode = MODE_TAGS;
        break;
    case 43:
        if (usbdac_active()) {
            show_toast("Stop USB DAC first");
            return;
        }
        throwui_open(now_cache);
        mode = MODE_THROW;
        break;
    case 47: open_passkey(); return;
    case 48: open_doom(); return;
    case 49: open_lab(); return;
    case 50: open_air(); return;
    case 45: open_scripts(); return;
    case 56:
        if (usb_state != USB_OFF) {
            show_toast("Stop USB storage first");
            return;
        }
        snoopui_open();
        mode = MODE_SNOOP;
        break;
    case 57: ui_smart_open(SMART_RATED); return;
    case 46:
        recui_open();
        mode = MODE_RECOVER;
        break;
    case 44:
        wakeui_open(now_cache);
        mode = MODE_WAKE;
        break;
    case 38:
        wifi_back = MODE_GROUP;
        wifi_open();
        mode = MODE_WIFI;
        break;
    case 39:
        mode = MODE_BATTERY;
        break;
    case 40:
        mode = MODE_SETTINGS;
        set_goto(PAGE_BUTTONS, 0);
        break;
    default: return;
    }
    dirty = 1;
}

/* The pages behind Home: one column, as Prev and Next go. What the marked row
 * is for stands under the title, where every list says what it holds. */
#define GRP_H ROW1_H                   /* as every one-line row */
#define GRP_ROOM (HELP_Y - LIST_Y)

/* The Deck and the groups behind another one are short: a second line has room. */
static int grp_two(const hgroup_t *g) { return g == &hgroups[GRP_TOOLS] || grp_from[g - hgroups].item; }

static int grp_h(const hgroup_t *g, int i) { return g->items[i] < 0 ? HEAD_H : grp_two(g) ? ROW_H : GRP_H; }

/* The first item that does not fit whole, with item `top` as the first on the page. */
static int grp_end(const hgroup_t *g, int top)
{
    int y = 0;
    while (top < g->n && y + grp_h(g, top) <= GRP_ROOM)
        y += grp_h(g, top++);
    return top;
}

/* The row of item i (headings are not rows); of g->n, how many. */
static int grp_row(const hgroup_t *g, int i)
{
    int r = 0;
    for (int k = 0; k < i; k++)
        r += g->items[k] > 0;
    return r;
}

/* Keeps what is next to the marked row in sight, its heading too. */
static void grp_show(const hgroup_t *g)
{
    if (g->n <= 0) {
        grp_cursor = grp_top = 0;
        return;
    }
    int lo = grp_cursor > 0 ? grp_cursor - 1 : 0, hi = grp_cursor + 1;
    if (lo > 0 && g->items[lo - 1] < 0)
        lo--;                          /* a heading goes with its first row */
    if (hi < g->n && g->items[hi] < 0)
        hi++;
    if (hi >= g->n)
        hi = g->n - 1;
    if (g->items[grp_cursor] < 0)      /* a new page: on its first row */
        grp_cursor++;
    if (grp_top > lo)
        grp_top = lo;
    while (grp_end(g, grp_top) <= hi)
        grp_top++;
    while (grp_top > 0 && grp_end(g, grp_top - 1) == g->n)
        grp_top--;                     /* no empty room at the end */
}

static void grp_move(const hgroup_t *g, int d)
{
    if (g->n <= 0)
        return;
    int was = grp_top;
    do
        grp_cursor = (grp_cursor + d + g->n) % g->n;
    while (g->items[grp_cursor] < 0);
    grp_show(g);
    int px = 0;
    for (int i = was < grp_top ? was : grp_top; i < (was < grp_top ? grp_top : was); i++)
        px += grp_h(g, i);
    slide_from = key_repeats == 0 && px <= GRP_H + HEAD_H ? (grp_top > was ? px : -px) : 0;
    slide_at = last_key_ms;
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
        } else {
            grp_open(home_cursor - 1);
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

static void row_play(int r);
static void row_step(int r, int d);

/* Keys while a setting is changed in place. Next on Balance moves the sound
 * right (the left goes down), Prev left. */
static void row_edit_action(action_t a)
{
    if (a == ACT_NEXT || a == ACT_PREV) {
        row_step(row_edit - 1, a == ACT_NEXT ? 1 : -1);
    } else if (a == ACT_PLAYPAUSE || a == ACT_BACK) {
        if (row_edit - 1 == R_BALANCE)
            settings_save_int("balance", engine_balance());
        row_edit = 0;
    }
    dirty = 1;
}

static void group_action(action_t a)
{
    const hgroup_t *g = &hgroups[home_group];
    if (g->n <= 0) {
        if (a == ACT_BACK && grp_from[home_group].item)
            grp_open(grp_from[home_group].in);
        return;
    }
    int it = g->items[grp_cursor];
    if (row_edit) {
        row_edit_action(a);
        return;
    }
    if (a == ACT_PLAY_HOLD && it >= SET_BASE && pin_allowed(it - SET_BASE)) {
        unsigned bit = 1u << (it - SET_BASE);
        pin_mask ^= bit;
        settings_save_int("pins", pin_mask);
        pins_build();
        if (grp_cursor >= g->n)
            grp_cursor = g->n - 1;
        grp_show(g);
        show_toast((pin_mask & bit) ? "Setting pinned" : "Setting unpinned");
        dirty = 1;
        return;
    }
    switch (a) {
    case ACT_NEXT:
        grp_move(g, 1);
        dirty = 1;
        break;
    case ACT_PREV:
        grp_move(g, -1);
        dirty = 1;
        break;
    case ACT_PLAYPAUSE:
        grp_was[home_group] = grp_cursor;
        if (it >= SET_BASE)
            row_play(it - SET_BASE);
        else
            open_tile(it);
        dirty = 1;
        break;
    case ACT_BACK:
        grp_was[home_group] = grp_cursor;
        if (grp_from[home_group].item) {
            grp_open(grp_from[home_group].in);
            break;
        }
        home_group = -1;
        mode = MODE_HOME;
        dirty = 1;
        break;
    default:
        break;
    }
}

static void queue_open(mode_t_ back)
{
    q_edit = 0;
    q_back = back;
    q_cursor = q_top = 0;
    mode = MODE_QUEUE;
}

/* Row i now; the rows before it in the list are passed over. */
static void up_play(int i)
{
    char path[LIB_PATH];
    if (up_path(i, path, sizeof path) != 0)
        return;
    if (i < nq) {
        play_queued(i, 1);
        return;
    }
    pidx = up_pos(i);
    off_list(0);
    start_track(path, 1);
}

static void queue_action(action_t a)
{
    if (q_edit) {
        if (q_cursor >= nq || a == ACT_PLAYPAUSE || a == ACT_BACK || a == ACT_PLAY_HOLD) {
            q_edit = 0;
        } else if (a == ACT_NEXT || a == ACT_PREV) {
            int to = q_cursor + (a == ACT_NEXT ? 1 : -1);
            if (to >= 0 && to < nq) {
                char tmp[LIB_PATH];
                memcpy(tmp, uq[q_cursor], sizeof tmp);
                memcpy(uq[q_cursor], uq[to], sizeof tmp);
                memcpy(uq[to], tmp, sizeof tmp);
                show_row(&q_cursor, &q_top, nq, to);
                q_dirty = 1;
                queue_next();
            }
        }
        dirty = 1;
        return;
    }
    switch (a) {
    case ACT_NEXT:
    case ACT_PREV:
        list_move(&q_cursor, &q_top, up_n(), rows(), a);
        break;
    case ACT_PLAYPAUSE:
        up_play(q_cursor);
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
    menu_aa_on = 0;
    menu_genre[0] = '\0';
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
            const idx_track_t *r = ix(alb[alb_cursor].rep);
            snprintf(menu_album, sizeof menu_album, "%s", r->album);
            snprintf(menu_aa, sizeof menu_aa, "%s", r->albumartist);
            menu_aa_on = 1;
            snprintf(menu_path, sizeof menu_path, "%s", menu_album);
        }
        menu_group = 1;
        menu_add(M_SHUFFLE);
        menu_add(M_ADD_ALL);
        menu_add(M_SHOW_QUEUE);
        break;
    case MODE_GENRES:
        if (!ngen)
            return 0;
        menu_artist[0] = menu_album[0] = '\0';
        snprintf(menu_genre, sizeof menu_genre, "%s", genre_of(ix(gen[gen_cursor].rep)));
        snprintf(menu_path, sizeof menu_path, "%s", menu_genre);
        menu_group = 1;
        menu_add(M_SHUFFLE);
        menu_add(M_ADD_ALL);
        menu_add(M_SHOW_QUEUE);
        break;
    case MODE_PLTRACKS:
        if (!plm.n)
            return 0;
        snprintf(menu_path, sizeof menu_path, "%s", plm_path(plm_cursor));
        menu_add(M_PLAY_NEXT);
        menu_add(M_ADD_QUEUE);
        menu_add(M_FAV);
        menu_add(M_RATE);
        menu_add(M_SHUFFLE);
        menu_add(M_SHOW_QUEUE);
        break;
    case MODE_TRACKS:
        if (!ntrk)
            return 0;
        snprintf(menu_path, sizeof menu_path, "%s", ix(trk[trk_cursor])->path);
        menu_add(M_PLAY_NEXT);
        menu_add(M_ADD_QUEUE);
        menu_add(M_FAV);
        menu_add(M_RATE);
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
            menu_add(M_RATE);
            menu_add(M_SHUFFLE);
            menu_add(M_SHOW_QUEUE);
            menu_add(M_DELETE);
        }
        break;
    case MODE_SEARCH:
    case MODE_RECENT:
    case MODE_TOP:
        if (mode == MODE_SEARCH && (!s_focus || !s_rows()))
            return 0;
        if (mode == MODE_SEARCH && s_cursor < n_sgrp) {
            const char *name = grp_name(s_cursor);
            int album = s_grp[s_cursor].album;
            snprintf(menu_artist, sizeof menu_artist, "%s", album ? "" : name);
            snprintf(menu_album, sizeof menu_album, "%s", album ? name : "");
            if (album) {
                snprintf(menu_aa, sizeof menu_aa, "%s", ix(all_alb[s_grp[s_cursor].rep].rep)->albumartist);
                menu_aa_on = 1;
            }
            snprintf(menu_path, sizeof menu_path, "%s", name);
            menu_group = 1;
            menu_add(M_SHUFFLE);
            menu_add(M_ADD_ALL);
            menu_add(M_SHOW_QUEUE);
            break;
        }
        if ((mode == MODE_RECENT && !nrecent) || (mode == MODE_TOP && !ntop))
            return 0;
        snprintf(menu_path, sizeof menu_path, "%s",
                 mode == MODE_SEARCH ? sres_path(s_cursor - n_sgrp)
                 : mode == MODE_RECENT ? recent[rec_cursor] : top_path(top_cursor));
        menu_add(M_PLAY_NEXT);
        menu_add(M_ADD_QUEUE);
        menu_add(M_FAV);
        menu_add(M_RATE);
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
        menu_add(M_RATE);
        menu_add(M_SHUFFLE);
        menu_add(M_SHOW_QUEUE);
        menu_add(M_DELETE);
        break;
    case MODE_QUEUE:
        if (up_path(q_cursor, menu_path, sizeof menu_path) != 0)
            return 0;
        menu_index = q_cursor;
        menu_add(M_PLAY_NOW);
        if (q_cursor < nq && nq > 1)
            menu_add(M_REORDER);
        menu_add(M_MOVE_TOP);
        menu_add(M_FAV);
        menu_add(M_RATE);
        menu_add(M_REMOVE);
        if (nq)
            menu_add(M_CLEAR);
        break;
    case MODE_SMART:
        if (!smart_n)
            return 0;
        snprintf(menu_path, sizeof menu_path, "%s", smart_get_path(smart_cursor));
        menu_add(M_PLAY_NEXT);
        menu_add(M_ADD_QUEUE);
        menu_add(M_FAV);
        menu_add(M_RATE);
        menu_add(M_SHOW_QUEUE);
        break;
    case MODE_NETDIAG:                    /* the tools: what does not fit on Play */
        menu_group = 1;
        snprintf(menu_path, sizeof menu_path, "Net Diag");
        if (net_view == 2) {
            menu_add(M_NET_WHERE);
            menu_add(M_NET_PORT);
        }
        menu_add(M_NET_SAVE);
        break;
    case MODE_VAULT:
        if (vault_n <= 0)
            return 0;
        menu_group = 1;
        snprintf(menu_path, sizeof menu_path, "%s", vault_entries[vault_idx].label);
        if (vault_entries[vault_idx].qr_payload[0])
            menu_add(M_V_QR);
        if (safe_count() && vault_card_has()) {
            menu_add(M_V_ADD);
            menu_add(M_V_ERASE);
        } else if (!safe_count() && vault_from_card) {
            menu_add(M_V_SAFE);
        }
        if (!menu_n)
            return 0;
        break;
    case MODE_PASSKEY:
        if (!passkey_count() || passkey_asked())
            return 0;
        menu_group = 1;
        snprintf(menu_path, sizeof menu_path, "%s", passkey_cursor_name());
        menu_add(M_PK_DEL);
        break;
    case MODE_ISO:
        menu_group = 1;
        snprintf(menu_path, sizeof menu_path, "Rescue ISO");
        menu_add(M_ISO_LOOK);
        break;
    case MODE_SERIAL:
        menu_group = 1;
        snprintf(menu_path, sizeof menu_path, "USB Serial");
        menu_add(M_SER_SPEED);
        menu_add(M_SER_HOLD);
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
    static char v[80];
    switch (m) {
    case M_NET_WHERE: snprintf(v, sizeof v, "Where: %s", net_active_target()); return v;
    case M_NET_PORT: snprintf(v, sizeof v, "Port: %u", (unsigned)net_preset_ports[net_port_idx]); return v;
    case M_NET_SAVE: return "Save to netdiag.txt";
    case M_ISO_LOOK: return "Look for images again";
    case M_V_QR: return "Show it as a QR";
    case M_V_SAFE: return "Keep them on the V1";
    case M_V_ADD: return "Add the card's logins";
    case M_V_ERASE: return "Erase the card's files…";
    case M_V_ERASE_YES: return "Erase both files";
    case M_PK_DEL: return "Remove this passkey…";
    case M_PK_DEL_YES: return "Remove it for good";
    case M_SER_SPEED: snprintf(v, sizeof v, "Speed: %d baud", ser_con.baud); return v;
    case M_SER_HOLD: return ser_con.frozen ? "Go on" : "Hold the text";
    case M_PLAY_NEXT: return "Play next";
    case M_ADD_QUEUE: return "Add to queue";
    case M_FAV: return fav_index(menu_path) >= 0 ? "Remove from favourites" : "Add to favourites";
    case M_RATE: return "Rate song";
    case M_RATE_0: return "Clear rating";
    case M_RATE_1: case M_RATE_2: case M_RATE_3: case M_RATE_4: case M_RATE_5: {
        int value = m - M_RATE_0;
        snprintf(v, sizeof v, "%d star%s%s", value, value == 1 ? "" : "s",
                 rating_get(menu_path) == value ? " · current" : "");
        return v;
    }
    case M_ADD_FOLDER: return "Add folder to queue";
    case M_SHOW_QUEUE: return "Show queue";
    case M_ADD_ALL: return "Add all to queue";
    case M_PLAY_NOW: return "Play now";
    case M_MOVE_TOP: return "Play next";
    case M_REORDER: return "Reorder added songs";
    case M_CLEAR: return "Clear added songs…";
    case M_CLEAR_YES: return "Clear added songs";
    case M_REMOVE: return "Remove from queue";
    case M_SHUFFLE:
        if (menu_mode == MODE_HOME)
            return "Shuffle all songs";
        if (menu_mode == MODE_BROWSE && menu_group == 0 && nents && ents[cursor].is_dir)
            return "Shuffle folder";
        if (menu_mode == MODE_ARTISTS)
            return "Shuffle artist";
        if (menu_mode == MODE_ALBUMS)
            return menu_album[0] ? "Shuffle album" : "Shuffle all songs";
        if (menu_mode == MODE_GENRES)
            return "Shuffle genre";
        if (menu_mode == MODE_PLTRACKS)
            return "Shuffle playlist";
        if (menu_mode == MODE_FAVS)
            return "Shuffle favourites";
        if (menu_mode == MODE_SEARCH)
            return !menu_group ? "Shuffle results" : menu_album[0] ? "Shuffle album" : "Shuffle artist";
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
    case MODE_ALBUMS:
    case MODE_GENRES: {
        int n = select_menu(v_ids);
        for (int i = 0; i < n; i++)
            sh_add(ix(v_ids[i])->path);
        break;
    }
    case MODE_PLTRACKS:
        for (int i = 0; i < plm.n; i++)
            sh_add(plm_path(i));
        break;
    case MODE_TRACKS:
        for (int i = 0; i < ntrk; i++)
            sh_add(ix(trk[i])->path);
        break;
    case MODE_FAVS:
        for (int i = 0; i < nfav; i++)
            sh_add(favs[i]);
        break;
    case MODE_SEARCH: {
        int n = menu_group ? select_menu(v_ids) : nsres;
        for (int i = 0; i < n; i++)
            sh_add(menu_group ? ix(v_ids[i])->path : sres_path(i));
        break;
    }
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
    snprintf(msg, sizeof msg, "Shuffling %d song%s", sh_n, sh_n == 1 ? "" : "s");
    show_toast(msg);
}

/* ---- delete: the file moves to <root>/.trash, keeping its folders ---- */

/* Drops `path` from the play list, keeping the order of the rest. */
static void pl_drop(int li)
{
    pl_dirty = 1;
    pl_save_at = 0;
    pl_wait = 0;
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
        pidx--;       /* the current one gone: pidx + 1 is the one after it */
}

static void pl_remove(const char *path)
{
    for (int li = 0; li < nplist; li++) {
        char p[LIB_PATH];
        if (psrc == SRC_PATHS)
            snprintf(p, sizeof p, "%s", ppaths[li]);
        else if (lib_join(p, sizeof p, pdir, plist[li].name) != 0)
            continue;
        if (strcmp(p, path) == 0) {
            pl_drop(li);
            return;
        }
    }
}

/* The row the open menu of the queue is about. A song may have ended since it
 * was opened, and then the rows have moved up. -1: it is no longer there. */
static int up_menu_row(void)
{
    char p[LIB_PATH];
    for (int i = menu_index; i >= 0 && i > menu_index - 3; i--)
        if (up_path(i, p, sizeof p) == 0 && strcmp(p, menu_path) == 0)
            return i;
    return -1;
}

static void up_drop(int i)
{
    if (i < nq)
        q_remove(i);
    else
        pl_drop(order[up_pos(i)]);            /* from what plays now, not from the card */
}

static int trash_move(const char *path)
{
    size_t rl = strlen(root);
    errno = 0;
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
    chain_from[0] = '\0';                    /* the next folder may have gone */
    int gone = 0;
    for (int i = ndeleted - 1; i >= 0; i--) {
        if (access(deleted[i], F_OK) == 0) {     /* copied back since: a song like any other */
            ndeleted--;
            memmove(deleted[i], deleted[i + 1], (size_t)(ndeleted - i) * LIB_PATH);
            continue;
        }
        gone += index_forget(deleted[i]);
    }
    if (gone)
        index_refresh();
}

static void delete_track(const char *path_in)
{
    char path[LIB_PATH];
    snprintf(path, sizeof path, "%s", path_in);   /* path_in may be in a list below */
    if (trash_move(path) != 0) {
        fail_toast("Could not delete", errno, "not on the card");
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
    ratings_forget(path);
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
    case M_RATE:
        menu_n = menu_cursor = 0;
        for (int v = 0; v <= 5; v++)
            menu_add((mitem_t)(M_RATE_0 + v));
        menu_cursor = rating_get(menu_path);
        menu_on = 1;
        break;
    case M_RATE_0: case M_RATE_1: case M_RATE_2: case M_RATE_3: case M_RATE_4: case M_RATE_5:
        if (rating_set(menu_path, m - M_RATE_0) != 0)
            show_toast("Could not save rating");
        else {
            show_toast(m == M_RATE_0 ? "Rating cleared" : "Rating saved");
            if (mode == MODE_SMART && smart_kind == SMART_RATED)
                smart_rebuild(SMART_RATED);
        }
        break;
    case M_NET_WHERE: net_target_idx = (net_target_idx + 1) % 4; break;
    case M_NET_PORT: net_port_idx = (net_port_idx + 1) % 6; break;
    case M_NET_SAVE: (void)ui_netdiag_export(); break;
    case M_V_QR: vault_qr = 1; break;
    case M_V_SAFE:
    case M_V_ADD: {
        static ks_entry_t e[KS_MAX];
        int n = vault_card(e);
        show_toast(safe_add(e, n) == 0 ? "Kept on the V1" : "They could not all be kept");
        ks_wipe(e, sizeof e);
        vault_load_entries();
        break;
    }
    case M_V_ERASE:                      /* asks first, on Cancel */
        menu_n = 0;
        snprintf(menu_path, sizeof menu_path, "Only the V1 has them then");
        menu_add(M_V_ERASE_YES);
        menu_add(M_DEL_NO);
        menu_cursor = 1;
        menu_on = 1;
        break;
    case M_V_ERASE_YES: show_toast(vault_card_erase() == 0 ? "Erased from the card" : "The card is read-only"); break;
    case M_PK_DEL:                       /* asks first, on Cancel */
        menu_n = 0;
        snprintf(menu_path, sizeof menu_path, "No more login to %.60s", passkey_cursor_name());
        menu_add(M_PK_DEL_YES);
        menu_add(M_DEL_NO);
        menu_cursor = 1;
        menu_on = 1;
        break;
    case M_PK_DEL_YES: passkey_remove(); break;
    case M_ISO_LOOK:
        iso_scan();
        show_toast("Looked again");
        break;
    case M_SER_SPEED: (void)v1_serial_cycle_baud(&ser_con); break;
    case M_SER_HOLD: v1_serial_toggle_freeze(&ser_con); break;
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
        snprintf(msg, sizeof msg, "Added %d song%s to queue", added, added == 1 ? "" : "s");
        show_toast(msg);
        queue_changed();
        break;
    }
    case M_ADD_ALL: {
        int n = select_menu(v_ids), added = 0;
        for (int i = 0; i < n && nq < Q_MAX; i++, added++)
            q_insert(nq, ix(v_ids[i])->path);
        snprintf(msg, sizeof msg, "Added %d song%s to queue", added, added == 1 ? "" : "s");
        show_toast(msg);
        queue_changed();
        break;
    }
    case M_SHOW_QUEUE:
        queue_open(mode);
        break;
    case M_PLAY_NOW:
        up_play(up_menu_row());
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
    case M_MOVE_TOP: {
        int i = up_menu_row();
        if (i >= nq && nq >= Q_MAX) {
            show_toast("Queue is full");
            break;
        }
        if (i >= 0)
            up_drop(i);
        q_insert(0, menu_path);
        q_cursor = q_top = 0;
        show_toast("Plays next");
        queue_next();
        break;
    }
    case M_REORDER:
        if (mode == MODE_QUEUE && q_cursor < nq && nq > 1)
            q_edit = 1;
        break;
    case M_CLEAR:
        snprintf(menu_path, sizeof menu_path, "Clear added songs?");
        menu_n = menu_cursor = 0;
        menu_add(M_CLEAR_YES);
        menu_add(M_DEL_NO);
        menu_cursor = 1;
        menu_group = 1;
        menu_confirm = 2;
        menu_on = 1;
        break;
    case M_REMOVE: {
        int i = up_menu_row();
        if (i >= 0)
            up_drop(i);
        up_clamp();
        queue_next();
        break;
    }
    case M_CLEAR_YES:
        nq = 0;
        q_cursor = q_top = 0;
        q_dirty = 1;
        show_toast("Added songs cleared");
        queue_next();
        break;
    default: break;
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
    case ACT_PLAYPAUSE: {
        mitem_t m = menu_items[menu_cursor];
        menu_on = m == M_NET_WHERE || m == M_NET_PORT || m == M_SER_SPEED;   /* a value: stays, to go on turning */
        menu_run(m);
        break;
    }
    case ACT_BACK:
    case ACT_PLAY_HOLD:
        menu_on = 0;
        break;
    default:
        break;
    }
    dirty = 1;
}

/* The Buttons page. */
static const signed char button_rows[] = {R_LOCK, R_KEY, R_KEY + 1, R_KEY + 2, R_KEY + 3, R_KEY + 4, R_KEYRESET};
#define N_BUTTON_ROWS ((int)sizeof button_rows)

static int set_count(void)
{
    return page == PAGE_EQ       ? N_EQ_ROWS
           : page == PAGE_AUTOEQ ? (aeq_n ? aeq_n : 1)
                                 : N_BUTTON_ROWS;
}

/* Back to page p, the cursor on the row that led here. */
static void set_goto(page_t p, int cursor)
{
    page = p;
    set_cursor = cursor;
    set_top = 0;
    dirty = 1;
}

/* ---- Equalizer ---- */

static int eq_load_file(const char *name, eq_params_t *p)
{
    char path[1024], text[512];
    settings_path(path, sizeof path, name);
    FILE *f = fopen(path, "r");
    if (!f)
        return -1;
    size_t n = fread(text, 1, sizeof text - 1, f);
    fclose(f);
    text[n] = '\0';
    return eq_parse(text, p);
}

static void eq_save(void)
{
    char t[256];
    if (eq_format(&eq_cfg, t, sizeof t) == 0)
        settings_write("eq", t);
    if (eq_has_custom && eq_format(&eq_custom, t, sizeof t) == 0)
        settings_write("eq_custom", t);
}

/* After any change: to the engine, the clip warning, the Custom slot. */
static void eq_changed(int save)
{
    eq_clamp(&eq_cfg);
    engine_set_eq(&eq_cfg);
    eq_warn = eq_boosts(&eq_cfg, 44100) || eq_boosts(&eq_cfg, 96000);
    if (eq_preset_of(&eq_cfg) < 0) {
        eq_custom = eq_cfg;
        eq_has_custom = 1;
    }
    if (save)
        eq_save();
    dirty = 1;
}

/* "Off", the preset's name, or "Custom". */
static const char *eq_name(void)
{
    if (!eq_cfg.on)
        return "Off";
    int i = eq_preset_of(&eq_cfg);
    return i < 0 ? "Custom" : eq_presets[i].name;
}

/* The Preset row: through the presets, then the owner's Custom bands (when
 * there are any). Picking one turns the EQ on. */
static void eq_preset_step(int d)
{
    int p = eq_preset_of(&eq_cfg), n = EQ_N_PRESETS + eq_has_custom;
    int i = p >= 0 ? p + d : d > 0 ? 0 : EQ_N_PRESETS - 1;      /* p < 0: on Custom */
    i = (i + n) % n;
    if (i < EQ_N_PRESETS)
        eq_apply_preset(&eq_cfg, i);
    else
        eq_cfg = eq_custom;
    eq_cfg.on = 1;
    eq_changed(1);
}

/* The bands are still the loaded profile's (the switch aside). */
static int aeq_in_use(void)
{
    if (!aeq_has_cur || !eq_cfg.on || eq_cfg.preamp_hd != aeq_cur.preamp_hd)
        return 0;
    return memcmp(eq_cfg.band, aeq_cur.band, sizeof eq_cfg.band) == 0;
}

static int aeq_on_cursor(void)
{
    char nm[LIB_NAME];
    if (set_cursor >= aeq_n)
        return 0;
    aeq_name(aeq_files[set_cursor], nm, sizeof nm);
    return strcmp(nm, aeq_cur_name) == 0;
}

static void aeq_save_cur(void)
{
    char t[256 + LIB_NAME];
    int n = snprintf(t, sizeof t, "%s\n", aeq_cur_name);
    if (n > 0 && (unsigned)n < sizeof t && eq_format(&aeq_cur, t + n, sizeof t - (unsigned)n) == 0)
        settings_write("autoeq", t);
}

static void aeq_load_cur(void)
{
    char path[1024], text[256 + LIB_NAME];
    aeq_has_cur = 0;
    settings_path(path, sizeof path, "autoeq");
    FILE *f = fopen(path, "r");
    if (!f)
        return;
    size_t n = fread(text, 1, sizeof text - 1, f);
    fclose(f);
    text[n] = '\0';
    char *nl = strchr(text, '\n');
    if (!nl || nl == text)
        return;
    *nl = '\0';
    if (eq_parse(nl + 1, &aeq_cur) != 0)
        return;
    size_t len = (size_t)(nl - text);
    if (len >= sizeof aeq_cur_name)
        len = sizeof aeq_cur_name - 1;
    memcpy(aeq_cur_name, text, len);
    aeq_cur_name[len] = '\0';
    aeq_has_cur = 1;
}

/* Play on the AutoEQ row: the list of profiles on the card. */
static void aeq_open(void)
{
    char folder[LIB_PATH];
    aeq_n = aeq_find(root, aeq_files, AEQ_FILES, folder, sizeof folder);
    page = PAGE_AUTOEQ;
    set_cursor = set_top = 0;
    if (aeq_has_cur) {
        for (int i = 0; i < aeq_n; i++) {
            char nm[LIB_NAME];
            aeq_name(aeq_files[i], nm, sizeof nm);
            if (strcmp(nm, aeq_cur_name) == 0) {
                set_cursor = i;
                break;
            }
        }
    }
}

/* A profile: read, fitted onto the bands, played and saved. 0, or -1 with the
 * EQ left alone; *say: what is worth telling, "" when there is nothing. */
static int aeq_use(int i, char say[64])
{
    static aeq_profile_t prof;   /* 1.5 KB; static, not on the stack */
    eq_params_t p;
    aeq_report_t r;
    char none[64];
    if (!say)
        say = none;
    say[0] = '\0';
    if (i < 0 || i >= aeq_n)
        return -1;
    int rc = aeq_load(aeq_files[i], &prof);
    if (rc != 0 || aeq_fit(&prof, &p, &r) != 0) {
        snprintf(say, 64, "%s", rc == -2 ? "Profile too big (16 KB max)" : "No EQ filters in that file");
        return -1;
    }
    eq_cfg = p;
    eq_cfg.on = 1;
    aeq_cur = eq_cfg;
    eq_clamp(&aeq_cur);
    aeq_name(aeq_files[i], aeq_cur_name, sizeof aeq_cur_name);
    aeq_has_cur = 1;
    eq_changed(1);
    aeq_save_cur();
    int skipped = prof.unsupported + prof.bad + prof.dropped, n = 0;
    if (r.folded)
        n = snprintf(say, 64, "%d filters in 5 bands, %.1f dB off", prof.n, r.rms_db);
    else if (r.clamped)
        n = snprintf(say, 64, "Some of it was out of range");
    if (skipped)
        snprintf(say + n, 64 - (unsigned)n, "%s%d not understood", n ? ", " : "", skipped);
    return 0;
}

/* Play in the list of profiles: use it, and again: off. The list stays, to
 * compare one with the other. */
static void aeq_pick(int i)
{
    char nm[LIB_NAME], say[64];
    if (i < 0 || i >= aeq_n)
        return;
    aeq_name(aeq_files[i], nm, sizeof nm);
    if (aeq_in_use() && strcmp(nm, aeq_cur_name) == 0) {
        eq_cfg.on = 0;
        eq_changed(1);
        return;
    }
    (void)aeq_use(i, say);
    if (say[0])
        show_toast(say);
}

static void eq_freq_text(char *out, unsigned size, int f)
{
    if (f < 1000)
        snprintf(out, size, "%d", f);
    else
        snprintf(out, size, "%gk", f / 1000.0);
}

static void eq_gain_text(char *out, unsigned size, int hd)
{
    int a = hd < 0 ? -hd : hd;
    snprintf(out, size, "%s%d.%d", hd > 0 ? "+" : hd < 0 ? "-" : "", a / 2, a % 2 ? 5 : 0);
}

/* The index of the table value nearest v. */
static int nearest(const int *tab, int n, int v)
{
    int best = 0;
    for (int i = 1; i < n; i++)
        if (abs(tab[i] - v) < abs(tab[best] - v))
            best = i;
    return best;
}

/* Next (+1) or Prev (-1) while a row is being edited. */
static void eq_step(int d)
{
    if (eq_edit == EQ_ROW_PRESET) {
        eq_preset_step(d);
        return;
    }
    if (eq_edit == EQ_ROW_PREAMP) {
        eq_cfg.preamp_hd += d;
    } else {
        eq_band_t *b = &eq_cfg.band[eq_edit - EQ_ROW_BAND];
        switch (eq_field) {
        case EQF_GAIN: b->gain_hd += d; break;
        case EQF_FREQ: {
            int i = nearest(eq_freqs, EQ_N_FREQS, b->freq) + d;
            b->freq = eq_freqs[i < 0 ? 0 : i >= EQ_N_FREQS ? EQ_N_FREQS - 1 : i];
            break;
        }
        case EQF_Q: {
            int i = nearest(eq_qs, EQ_N_QS, b->q100) + d;
            b->q100 = eq_qs[i < 0 ? 0 : i >= EQ_N_QS ? EQ_N_QS - 1 : i];
            break;
        }
        default: b->type = (b->type + d + EQ_N_TYPES) % EQ_N_TYPES; break;
        }
    }
    eq_cfg.on = 1;            /* an edit with the EQ off would not be heard */
    eq_changed(0);
}

/* Keys while an EQ row is edited: Next/Prev change the value; Play moves to
 * the band's next field and keeps it after the last; Back keeps it. */
static void eq_edit_action(action_t a)
{
    if (a == ACT_NEXT || a == ACT_PREV) {
        eq_step(a == ACT_NEXT ? 1 : -1);
        return;
    }
    if (a == ACT_PLAYPAUSE && eq_edit >= EQ_ROW_BAND && eq_field + 1 < N_EQF) {
        eq_field++;
        dirty = 1;
        return;
    }
    if (a == ACT_PLAYPAUSE || a == ACT_BACK) {
        eq_edit = 0;
        eq_changed(1);
    }
}

/* Shuffle and repeat, saved; what plays next follows them. */
static void order_apply(int shuffle, int repeat)
{
    int reorder = shuffle != opt_shuffle;
    opt_shuffle = shuffle;
    opt_repeat = repeat;
    settings_save_int("shuffle", opt_shuffle);
    settings_save_int("repeat", opt_repeat);
    if (reorder && pidx >= 0 && nplist > 0) {
        int pos, cur = order[pidx];
        build_order(cur, &pos);
        pidx = pos;
    }
    queue_next();
}

/* How many values a setting has; 1 is a thing to do. */
static int row_values(int r)
{
    switch (r) {
    case R_FADE: return N_FADE;
    case R_CROSSFADE: return N_CROSSFADE;
    case R_READABLE: return N_READABLE;
    case R_COMPACT: return 2;
    case R_PLAYIDLE: return N_PLAYIDLE;
    case R_MAXVOL: return N_MAXVOL;
    case R_BOOTVOL: return N_BOOTVOL;
    case R_BALANCE: return 2 * BAL_MAX_HD + 1;
    case R_RG: return 3;
    case R_XFEED: return XF_LEVELS;
    case R_DYNEQ: return DYNEQ_MODES;
    case R_LOUDNESS: return LOUDNESS_MODES;
    case R_TIMEOUT: return N_TIMEOUT;
    case R_BRIGHT: return N_BRIGHT;
    case R_DEVNAME: return N_PRESET_NAMES;
    case R_ACCENT: return UI_ACCENT_COUNT;
    case R_AUTOOFF: return N_AUTOOFF;
    case R_KEYRESET: return 1;
    default: return r >= R_KEY && r < R_KEY + N_KEYS ? N_KEYS : 2;
    }
}

/* Which of them it is at; -1 when it is not one of a short list. */
static int row_value(int r)
{
    switch (r) {
    case R_FADE: return opt_fade;
    case R_CROSSFADE: return opt_crossfade;
    case R_READABLE: return opt_readable;
    case R_COMPACT: return opt_compact;
    case R_PLAYIDLE: return opt_playidle;
    case R_MAXVOL: return opt_maxvol;
    case R_BOOTVOL: return opt_bootvol;
    case R_RG: return opt_rg;
    case R_XFEED: return opt_xfeed;
    case R_DYNEQ: return opt_dyneq;
    case R_LOUDNESS: return opt_loudness;
    case R_TIMEOUT: return opt_timeout;
    case R_ACCENT: return ui_theme_accent;
    case R_AUTOOFF: return opt_autooff;
    default: return -1;
    }
}

static void row_turn(int *v, int d, int r, const char *key)
{
    int n = row_values(r);
    flip_at = now_cache;
    *v = (*v + d + n) % n;
    settings_save_int(key, *v);
}

/* The next value of a setting (d 1) or the one before (-1), in use and saved
 * at once; Balance alone is saved when the change ends. */
static void row_step(int r, int d)
{
    switch (r) {
    case R_CHAIN:
        row_turn(&opt_chain, d, r, "chain");
        queue_next();
        break;
    case R_RESUME: row_turn(&opt_resume, d, r, "resume"); break;
    case R_FADE:
        row_turn(&opt_fade, d, r, "fade");
        engine_set_fade(fade_ms_of[opt_fade]);
        break;
    case R_CROSSFADE:
        row_turn(&opt_crossfade, d, r, "crossfade");
        feed_set_crossfade(opt_crossfade * 1000);
        break;
    case R_READABLE:
        row_turn(&opt_readable, d, r, "readability");
        ui_high_contrast = (opt_readable & 2) != 0;
        break;
    case R_COMPACT: row_turn(&opt_compact, d, r, "compact"); break;
    case R_SLEEPEND: row_turn(&opt_sleepoff, d, r, "sleepoff"); break;
    case R_PLAYIDLE: row_turn(&opt_playidle, d, r, "playidle"); break;
    case R_AUTOOFF: row_turn(&opt_autooff, d, r, "autooff"); break;
    case R_WIFISAVE:
        row_turn(&opt_wifisave, d, r, "wifisave");
        power_next = 0;
        break;
    case R_MAXVOL:
        row_turn(&opt_maxvol, d, r, "maxvol");
        if (engine_volume() > vol_cap()) {
            engine_set_volume(vol_cap());
            settings_save_volume(vol_cap());
        }
        break;
    case R_BOOTVOL: row_turn(&opt_bootvol, d, r, "bootvol"); break;
    case R_BALANCE: engine_set_balance(engine_balance() + d); break;
    case R_RG:
        row_turn(&opt_rg, d, r, "replaygain");
        engine_set_replaygain(opt_rg);
        break;
    case R_XFEED:
        row_turn(&opt_xfeed, d, r, "crossfeed");
        engine_set_crossfeed(opt_xfeed);
        break;
    case R_DYNEQ:
        row_turn(&opt_dyneq, d, r, "dyneq");
        engine_set_dyneq(opt_dyneq);
        break;
    case R_LOUDNESS:
        row_turn(&opt_loudness, d, r, "loudness");
        engine_set_loudness(opt_loudness);
        break;
    case R_TIMEOUT: row_turn(&opt_timeout, d, r, "timeout"); break;
    case R_BRIGHT:
        row_turn(&opt_bright, d, r, "brightness");
        backlight_level(bright_values[opt_bright]);
        break;
    case R_LOCK: row_turn(&opt_lock, d, r, "keylock"); break;
    case R_KEYRESET:
        for (int i = 0; i < N_KEYS; i++) {
            key_map[i] = i;
            settings_save_int(key_setting[i], i);
        }
        show_toast("Keys back to default");
        break;
    case R_DEVNAME: {
        int at = d > 0 ? -1 : N_PRESET_NAMES;      /* a name of the owner's own: start at an end */
        for (int k = 0; k < N_PRESET_NAMES; k++)
            if (strcmp(opt_device_name, preset_device_names[k]) == 0)
                at = k;
        (void)ui_set_device_name(preset_device_names[(at + d + N_PRESET_NAMES) % N_PRESET_NAMES]);
        break;
    }
    case R_ACCENT: (void)ui_set_accent((ui_theme_accent + d + UI_ACCENT_COUNT) % UI_ACCENT_COUNT); break;
    case R_AALIST:
        row_turn(&opt_aa_list, d, r, "aa_list");
        art_cursor = art_top = 0;
        index_refresh();
        break;
    case R_USBRO: (void)ui_usb_set_ro(!usb_ro); break;
    default: row_turn(&key_map[r - R_KEY], d, r, key_setting[r - R_KEY]); break;   /* one of the five keys */
    }
}

/* Play on a setting: two values swap at once, more open the change in place. */
static void row_play(int r)
{
    if (row_values(r) > 2)
        row_edit = r + 1;
    else
        row_step(r, 1);
}

/* Play on a settings row. */
static void set_change(void)
{
    if (page == PAGE_EQ) {
        if (set_cursor == EQ_ROW_ON) {
            eq_cfg.on = !eq_cfg.on;
            eq_changed(1);
        } else if (set_cursor == EQ_ROW_AUTOEQ) {
            aeq_open();
        } else {
            eq_edit = set_cursor;
            eq_field = EQF_GAIN;
        }
    } else if (page == PAGE_AUTOEQ) {
        aeq_pick(set_cursor);
    } else {
        row_play(button_rows[set_cursor]);
    }
    dirty = 1;
}

static void settings_action(action_t a)
{
    int n = set_count();
    if (row_edit) {
        row_edit_action(a);
        return;
    }
    if (page == PAGE_EQ && eq_edit) {
        eq_edit_action(a);
        return;
    }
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
        if (page == PAGE_AUTOEQ)
            set_goto(PAGE_EQ, EQ_ROW_AUTOEQ);
        else
            mode = MODE_HOME;                 /* ui_action: the group it came from */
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
#define TOOLS_LOG "/tmp/player-tools.log"

/* Size of the tools log now, so a failure can quote only what came after. */
static long tools_log_size(void)
{
    struct stat st;
    return stat(TOOLS_LOG, &st) == 0 ? (long)st.st_size : 0;
}

/* The last non-empty line a tool wrote to the log since `from`, or "". */
static void tools_log_reason(long from, char *out, size_t cap)
{
    out[0] = '\0';
    FILE *f = fopen(TOOLS_LOG, "r");
    if (!f)
        return;
    long size = tools_log_size();
    if (size - from > 1024)
        from = size - 1024;
    if (from < 0 || fseek(f, from, SEEK_SET) != 0) {
        fclose(f);
        return;
    }
    char line[256];
    while (fgets(line, sizeof line, f)) {
        size_t n = strcspn(line, "\r\n");
        line[n] = '\0';
        if (n)
            snprintf(out, cap, "%s", line);
    }
    fclose(f);
}

static int run_tool(const char *prog, const char *arg)
{
    char cmd[LIB_PATH + 96];
    snprintf(cmd, sizeof cmd, "'%s' %s >>" TOOLS_LOG " 2>&1 </dev/null", prog, arg);
    int rc = proc_system(cmd);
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

static void usb_apply_ro_sysfs(int ro)
{
    const char *path = env_or(
        "PLAYER_USB_RO",
        "/sys/kernel/config/usb_gadget/adb_demo/functions/mass_storage.0/lun.0/ro");
    FILE *f = fopen(path, "w");
    if (!f)
        return;
    fprintf(f, "%d\n", ro ? 1 : 0);
    fclose(f);
}

/* Runs `prog` directly with explicit argv[] (zero shell interpretation). */
static int run_tool_argv(const char *prog, char *const argv[])
{
    pid_t pid = fork();
    if (pid < 0)
        return -1;
    if (pid == 0) {
        int devnull = open("/dev/null", O_RDONLY);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            close(devnull);
        }
        int logfd = open(TOOLS_LOG, O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (logfd >= 0) {
            dup2(logfd, STDOUT_FILENO);
            dup2(logfd, STDERR_FILENO);
            close(logfd);
        }
        proc_close_from3();
        execv(prog, argv);
        _exit(127);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0)
        return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static void usb_begin_common(int is_iso, const v1_iso_entry_t *entry)
{
    if (usb_state != USB_OFF)
        return;
    if (access(usbdisk_tool(), X_OK) != 0) {
        show_toast("USB storage is not installed");
        return;
    }
    if (dac_has_jack())                  /* one USB port, one use; giving it back takes seconds */
        return;
    uk_drop();
    siggen_stop();
    usb_iso_active = is_iso ? 1 : 0;
    if (is_iso && entry) {
        usb_iso_cdrom = entry->is_iso ? 1 : 0;
        snprintf(usb_iso_name, sizeof usb_iso_name, "%s", entry->name);
        snprintf(usb_iso_path, sizeof usb_iso_path, "%s", entry->path);
        usb_apply_ro_sysfs(1); /* Rescue ISO/IMG mounts are strictly read-only */
    } else {
        usb_iso_cdrom = 0;
        usb_iso_name[0] = '\0';
        usb_iso_path[0] = '\0';
        usb_apply_ro_sysfs(usb_ro);
    }
    /* Let go of the card: stop playback, keep where it was for RESUME, and
     * wait for the tag reader. */
    save_position();
    lists_save();
    if (cur_path[0]) {
        snprintf(resume_path, sizeof resume_path, "%s", cur_path);
        resume_ms = engine_state() != ENG_STOPPED ? engine_elapsed_ms() : 0;
    }
    engine_halt();
    cur_path[0] = '\0';
    pidx = -1;
    usb_from_group = mode == MODE_GROUP;
    if (!is_iso)
        mode = MODE_USB;
    else
        mode = MODE_ISO;
    usb_state = USB_STARTING;
    usb_poll_at = now_cache + 150;   /* draw "Connecting" first */
    snprintf(usb_msg, sizeof usb_msg, is_iso ? "Connecting the image…" : "Connecting…");
    dirty = 1;
}

static void usb_begin(void)
{
    usb_begin_common(0, NULL);
}

static void usb_begin_iso(const v1_iso_entry_t *entry)
{
    if (!entry || !v1_iso_validate_name(entry->name)) {
        show_toast("That file name does not work");
        return;
    }
    usb_begin_common(1, entry);
}

static void usb_end(void)
{
    usb_state = USB_ENDING;
    usb_poll_at = now_cache + 150;
    snprintf(usb_msg, sizeof usb_msg, "Taking the card back…");
    dirty = 1;
}

void ui_usb_open(void)
{
    usb_begin();
}

void ui_usb_eject(void)
{
    if (usb_state == USB_ON || usb_state == USB_STARTING)
        usb_end();
}

int ui_usb_state(void)
{
    return usb_state;
}

int ui_usb_get_ro(void)
{
    return usb_ro;
}

int ui_usb_set_ro(int ro)
{
    int want = ro ? 1 : 0;
    if (usb_state != USB_OFF) {
        if (want == usb_ro)
            return 0;
        show_toast("Eject the USB drive first");
        return -1;
    }
    usb_ro = want;
    settings_save_int("usb_ro", usb_ro);
    usb_apply_ro_sysfs(usb_ro);
    dirty = 1;
    return 0;
}

static void usb_back(void)
{
    if (usb_state != USB_ON)
        return;
    /* A computer that set up the link may still be writing: taking the card
     * then can corrupt it. Only a cable with no host on it can be forced. */
    int host_on = io_s.host == UP_HOST_CONFIGURED || io_s.host == UP_HOST_SUSPENDED;
    if (usb_exported() && (host_on || now_cache >= usb_force_until)) {
        usb_force_until = now_cache + 3000;
        snprintf(usb_msg, sizeof usb_msg,
                 host_on ? "Eject on the computer, or unplug" : "Eject on the computer first");
        dirty = 1;
        return;
    }
    usb_end();
}

/* The files on the card changed (USB storage, the music sync): reads the
 * open folder now and the tags in the background. What plays is left alone. */
static void card_reread(void)
{
    /* Stay in the folder the Library was in, or the nearest one left of it
     * (it may have been moved or deleted). */
    char keep[256] = "";
    int row = cursor - top;
    if (nents > 0)
        snprintf(keep, sizeof keep, "%s", ents[cursor].name);
    struct stat st;
    while (strcmp(dir, root) != 0 && (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode))) {
        char *slash = strrchr(dir, '/');
        if (!slash || (size_t)(slash - dir) < strlen(root))
            snprintf(dir, sizeof dir, "%s", root);
        else
            *slash = '\0';
        keep[0] = '\0';
    }
    reload(keep[0] ? keep : NULL);
    if (cursor > row)
        top = cursor - row;    /* the line stays where it was on the screen */
    /* The next folder may be another one now. The engine may have been told
     * the old one already, so it is told again. */
    chain_from[0] = '\0';
    aeq_looked = 0;
    if (cur_path[0] && engine_state() != ENG_STOPPED &&
        (next_kind == NX_FOLDER || next_kind == NX_NONE))
        queue_next();
    index_start(root);         /* reads only what changed */
}

static const char *sys_root(void);

static void usb_tick(long now_ms)
{
    if (usb_state == USB_OFF || now_ms < usb_poll_at)
        return;
    const char *tool = usbdisk_tool();
    switch (usb_state) {
    case USB_STARTING:
        /* An open file of the music sync would block the unmount. If it does
         * not end, v1-usbdisk says that the card is busy. */
        (void)musicsync_stop(sys_root(), SYNC_STOP_MS, &sync_lock);
        index_wait();
        {
            int rc;
            long log_from = tools_log_size();
            if (usb_iso_active && usb_iso_path[0]) {
                char *argv[] = { (char *)tool, "on", "--detached", "--ro", "--iso", usb_iso_path, NULL };
                rc = run_tool_argv(tool, argv);
            } else {
                rc = run_tool(tool, usb_ro ? "on --detached --ro" : "on --detached --rw");
            }
            if (rc == 0 && usb_exported()) {
                usb_state = USB_ON;
                snprintf(usb_msg, sizeof usb_msg,
                         usb_iso_active ? "Eject it there when done" : "Eject it there when done");
                usb_poll_at = now_ms + 1000;
                io_reset(now_ms);
            } else {
                /* The tool gives the card back itself when it fails. */
                usb_state = USB_ENDING;
                usb_poll_at = now_ms;
                char why[96], msg[128];
                tools_log_reason(log_from, why, sizeof why);
                if (why[0]) {
                    snprintf(msg, sizeof msg, "%s: %s", usb_iso_active ? "ISO" : "USB", why);
                    show_toast(msg);
                } else {
                    show_toast(usb_iso_active ? "The image did not connect" : "The card did not connect");
                }
            }
        }
        break;
    case USB_ON:
        usb_poll_at = now_ms + 1000;
        if (io_update(now_ms))
            dirty = 1;
        if (!usb_exported())   /* ejected on the computer */
            usb_end();
        break;
    default: /* USB_ENDING */
        {
            int was_iso = usb_iso_active;
            /* No host on the cable: nothing can be writing, so a busy LUN may go. */
            int host_on = io_s.host == UP_HOST_CONFIGURED || io_s.host == UP_HOST_SUSPENDED;
            if (run_tool(tool, host_on ? "off --detached" : "off --force --detached") == 3) {
                usb_state = USB_ON;            /* v1-usbdisk: the computer still holds it */
                usb_poll_at = now_ms + 1000;
                snprintf(usb_msg, sizeof usb_msg, "Eject on the computer first");
                break;
            }
            usb_state = USB_OFF;
            musicsync_release(&sync_lock);
            usb_iso_active = 0;
            usb_iso_cdrom = 0;
            usb_iso_name[0] = '\0';
            usb_iso_path[0] = '\0';
            if (was_iso && mode == MODE_ISO) {
                iso_scan();
                dirty = 1;
                break;
            }
            if (usb_from_group && home_group >= 0) {
                mode = MODE_GROUP;
            } else {
                mode = MODE_HOME;
                home_group = -1;
                home_cursor = resume_path[0] ? 0 : 1;
            }
        }
        card_reread();
        dirty = 1;
        break;
    }
    dirty = 1;
}

/* ---- Card I/O figures and the plug screen ---- */

/* Where sysfs, configfs and /proc are: "" on the V1, a fake tree in tests. */
static const char *sys_root(void)
{
    return env_or("PLAYER_SYSROOT", "");
}

static void io_reset(long now_ms)
{
    usbplug_sample(sys_root(), &io_s);
    io_base_wr = io_prev_wr = io_s.sect_written;
    io_prev_ms = now_ms;
    io_last_write_ms = 0;
    io_kbs = 0;
}

/* Takes one sample. 1 when a figure the screens show changed. */
static int io_update(long now_ms)
{
    usbplug_sample_t was = io_s;
    unsigned kbs_was = io_kbs;
    usbplug_sample(sys_root(), &io_s);
    if (io_s.blk_ok) {
        if (io_s.sect_written < io_prev_wr)   /* the counter started over */
            io_base_wr = io_prev_wr = io_s.sect_written;
        io_kbs = usbplug_rate_kbs(io_prev_wr, io_s.sect_written, now_ms - io_prev_ms);
        if (io_s.sect_written != io_prev_wr)
            io_last_write_ms = now_ms;
        io_prev_wr = io_s.sect_written;
        io_prev_ms = now_ms;
    }
    return was.host != io_s.host || was.udc_ok != io_s.udc_ok ||
           strcmp(was.udc_state, io_s.udc_state) != 0 ||
           was.gadget_bound != io_s.gadget_bound || was.adbd_pid != io_s.adbd_pid ||
           was.adb_shells != io_s.adb_shells || was.blk_ok != io_s.blk_ok ||
           was.sect_written != io_s.sect_written || kbs_was != io_kbs;
}

/* "3.2 MB/s · 120.4 MB" while writing, "IDLE · 120.4 MB" after, or "" when
 * the card's stat cannot be read. */
static void io_text(char *out, size_t cap)
{
    if (!io_s.blk_ok) {
        snprintf(out, cap, "Not known");
        return;
    }
    char rate[16], total[16];
    usbplug_fmt_size(io_s.sect_written - io_base_wr, total, sizeof total);
    if (io_kbs) {
        usbplug_fmt_rate(io_kbs, rate, sizeof rate);
        snprintf(out, cap, "%s, %s", total, rate);
    } else {
        snprintf(out, cap, "%s", total);
    }
}

static const char *const plug_labels[N_PLUG_ROWS] = {
    "Charge only", "USB DAC", "USB storage", "Cable details"
};

/* A screen that is itself about the cable: whoever plugs in there has already
 * said what for. */
static int plug_mode_busy(void)
{
    return mode == MODE_USB || mode == MODE_DAC || mode == MODE_ISO || mode == MODE_SERIAL || mode == MODE_DUCKY ||
           mode == MODE_PROF || mode == MODE_VAULT || mode == MODE_PASSKEY || mode == MODE_LAB || snoopui_on() || usb_state != USB_OFF || usbdac_active();
}

static void plug_light(long now_ms)
{
    if (!screen_on) {
        screen_on = 1;
        backlight_set(1);
    }
    last_key_ms = now_ms;   /* the screen timeout counts from the plug */
    dirty = 1;
}

static void plug_open(long now_ms)
{
    plug_wait = 0;
    plug_on = 1;
    plug_cursor = PLUG_CHARGE;
    plug_confirm = 0;
    plug_at = now_ms;
    plug_sample_ms = now_ms + PLUG_SAMPLE_MS;
    skip_pending = 0;
    plug_light(now_ms);
}

static void plug_close(void)
{
    plug_on = 0;
    plug_confirm = 0;
    dirty = 1;
}

/* Who is on the other end? Asked until it is known. */
static void plug_look(long now_ms)
{
    long age = now_ms - plug_in_ms;
    plug_sample_ms = now_ms + PLUG_LOOK_MS;
    (void)io_update(now_ms);
    int blind = io_s.host == UP_HOST_UNKNOWN || io_s.gadget_bound == 0;
    if (powering_off || plug_mode_busy() || age > PLUG_GIVEUP_MS) {
        plug_wait = 0;
    } else if (blind ? age >= PLUG_BLIND_MS : io_s.host != UP_HOST_NONE) {
        if (!menu_on && !quick_on && !row_edit)    /* not into a choice being made */
            plug_open(now_ms);
    } else if (!blind && age >= PLUG_CHARGER_MS && !plug_said) {
        char m[32];
        plug_said = 1;
        plug_light(now_ms);
        snprintf(m, sizeof m, batt_pct >= 0 ? "Charging, %d%%" : "Charging", batt_pct);
        show_toast(m);
    }
}

/* A charging reading. A rise is a cable going in, a fall (the cable out)
 * closes the panel. The first reading after start only sets the baseline, so
 * a cable already in at boot does not open it. */
static void plug_note(int chg, long now_ms)
{
    chg = chg ? 1 : 0;
    if (plug_prev >= 0 && chg != plug_prev) {
        plug_wait = chg;
        plug_said = 0;
        if (chg) {
            plug_in_ms = now_ms;
            io_reset(now_ms);
            plug_look(now_ms);
        } else if (plug_on) {
            if (usbi_on && usbi_mon.profile.is_gadget)
                usbi_on = 0;
            plug_close();
        }
    }
    plug_prev = chg;
}

static void plug_tick(long now_ms)
{
    if ((!plug_on && !plug_wait) || now_ms < plug_sample_ms)
        return;
    if (plug_wait) {
        plug_look(now_ms);
        return;
    }
    plug_sample_ms = now_ms + PLUG_SAMPLE_MS;
    if (io_update(now_ms))
        dirty = 1;
    long since = last_key_ms > plug_at ? last_key_ms : plug_at;
    if (!usbi_on && now_ms - since >= PLUG_STAY_MS)
        plug_close();
}

static void plug_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
        plug_cursor = (plug_cursor + 1) % N_PLUG_ROWS;
        plug_confirm = 0;
        break;
    case ACT_PREV:
        plug_cursor = (plug_cursor + N_PLUG_ROWS - 1) % N_PLUG_ROWS;
        plug_confirm = 0;
        break;
    case ACT_BACK:
        plug_close();
        return;
    case ACT_PLAYPAUSE:
        switch (plug_cursor) {
        case PLUG_CHARGE:
            plug_close();
            return;
        case PLUG_DAC:
            if (engine_state() == ENG_PLAYING && !plug_confirm) {
                plug_confirm = 1;
                break;
            }
            plug_close();
            open_dac();
            (void)usbdac_begin();
            dirty = 1;
            return;
        case PLUG_STORAGE:
            /* The card has to leave the V1, so the music stops: ask once. */
            if (engine_state() == ENG_PLAYING && !plug_confirm) {
                plug_confirm = 1;
                break;
            }
            plug_close();
            usb_begin();
            return;
        default:                              /* over the panel: Back is the panel */
            (void)ui_usb_inspect_poll();
            if (!usbi_has_active(&usbi_mon)) {
                show_toast("Nothing known about it yet");
                return;
            }
            usbi_on = 1;
            usbi_tab = USBI_TAB_ID;
            usbi_scroll = 0;
            dirty = 1;
            return;
        }
        break;
    default:
        break;
    }
    dirty = 1;
}

void ui_sim_plug(int charging)
{
    ui_set_battery(batt_pct >= 0 ? batt_pct : 60, charging);
    plug_note(charging, now_cache);
}

int ui_plug_shown(void)
{
    return plug_on;
}

const char *ui_plug_row(void)
{
    return plug_labels[plug_cursor];
}

/* ---- Automatic USB Inspector overlay ---- */
#define USBI_QUIET_MS 20000   /* boot, the USB link and the computer's report */

static long usbi_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static void usbi_ensure_init(void)
{
    if (!usbi_inited) {
        usbi_init(&usbi_mon, "");
        usbi_open_uevent(&usbi_mon);
        usbi_inited = 1;
        usbi_quiet_until = usbi_now_ms() + USBI_QUIET_MS;
    }
}

void ui_usb_inspect_set_root(const char *r)
{
    usbi_close(&usbi_mon);
    usbi_init(&usbi_mon, r ? r : "");
    usbi_inited = 1;
    usbi_quiet_until = 0;
    usbi_on = 0;
    usbi_tab = USBI_TAB_ID;
    usbi_scroll = 0;
    usbi_poll_ms = 0;
}

int ui_usb_inspect_poll(void)
{
    usbi_ensure_init();
    usbi_event_t ev = usbi_poll(&usbi_mon);
    if (ev == USBI_EVT_CONNECTED) {
        /* The V1's own link to a computer: the USB pop-up asks about that, one
           pop-up is enough. Its Cable details shows this. */
        if (usbi_mon.profile.is_gadget)
            return 0;
        /* It takes the keys and lights the screen, so not at start and never
           over music: a charger must not steal Play. */
        if (!usbi_on && (usbi_now_ms() < usbi_quiet_until || engine_state() == ENG_PLAYING ||
                         mode == MODE_SERIAL))
            return 0;
        plug_close();
        usbi_on = 1;
        usbi_tab = USBI_TAB_ID;
        usbi_scroll = 0;
        if (!screen_on) {
            screen_on = 1;
            backlight_set(1);
        }
        dirty = 1;
        return 1;
    }
    if (ev == USBI_EVT_DISCONNECTED) {
        usbi_on = 0;
        usbi_scroll = 0;
        dirty = 1;
        return 1;
    }
    return 0;
}

int ui_usb_inspect_shown(void)
{
    return usbi_on;
}

int ui_usb_inspect_tab(void)
{
    return usbi_tab;
}

int ui_usb_inspect_has_device(void)
{
    return usbi_has_active(&usbi_mon);
}

void ui_usb_inspect_close(void)
{
    if (usbi_on) {
        usbi_on = 0;
        dirty = 1;
    }
}

static void usbi_action(action_t a)
{
    if (a == ACT_BACK) {
        usbi_on = 0;
        dirty = 1;
    } else if (a == ACT_NEXT || a == ACT_PLAYPAUSE) {
        int diag_rows = (usbi_mon.profile.is_host_diag && usbi_mon.profile.n_diag_rows > 0);
        if (usbi_tab == USBI_TAB_IFACE && a == ACT_NEXT && diag_rows &&
            usbi_mon.profile.n_diag_rows > 4 &&
            usbi_scroll + 4 < usbi_mon.profile.n_diag_rows) {
            usbi_scroll += 4;
            if (usbi_scroll + 4 > usbi_mon.profile.n_diag_rows)
                usbi_scroll = usbi_mon.profile.n_diag_rows - 4;
        } else if (usbi_tab == USBI_TAB_IFACE && a == ACT_NEXT && !diag_rows &&
                   usbi_mon.profile.n_ifaces > 4 &&
                   usbi_scroll + 4 < usbi_mon.profile.n_ifaces) {
            usbi_scroll++;
        } else if (usbi_tab == USBI_TAB_NOTES && a == ACT_NEXT &&
                   usbi_mon.profile.n_notes > 4 &&
                   usbi_scroll + 4 < usbi_mon.profile.n_notes) {
            usbi_scroll++;
        } else {
            usbi_tab = (usbi_tab + 1) % N_USBI_TABS;
            usbi_scroll = 0;
        }
        dirty = 1;
    } else if (a == ACT_PREV) {
        if (usbi_scroll > 0) {
            int diag_rows = (usbi_mon.profile.is_host_diag && usbi_mon.profile.n_diag_rows > 0);
            if (usbi_tab == USBI_TAB_IFACE && diag_rows) {
                usbi_scroll = usbi_scroll > 4 ? usbi_scroll - 4 : 0;
            } else {
                usbi_scroll--;
            }
        } else {
            usbi_tab = (usbi_tab + N_USBI_TABS - 1) % N_USBI_TABS;
            usbi_scroll = 0;
        }
        dirty = 1;
    }
}

/* The last AUTOOFF_WARN_MS before a power off: the screen on and a
 * count-down. Returns 1 while time is left, 0 when it is time. */
static int poweroff_countdown(long now_ms, long left, const char *what)
{
    if (!screen_on) {
        screen_on = 1;
        backlight_set(1);
    }
    if (left <= 0)
        return 0;
    snprintf(toast, sizeof toast, "%s in %ld s, any key stops it", what, (left + 999) / 1000);
    toast_until = now_ms + 1100;
    dirty = 1;
    return 1;
}

static void poweroff_now(long now_ms);

static void autooff_tick(long now_ms)
{
    if (engine_state() == ENG_PLAYING || batt_charging || usb_state != USB_OFF ||
        !opt_autooff || usbdac_active() || snoopui_on() || deckui_busy()[0] || (bt_inited && bt_dac.state != BTD_OFF)) {
        active_ms = now_ms;
        return;
    }
    long since = last_key_ms > active_ms ? last_key_ms : active_ms;
    long left = since + autooff_min[opt_autooff] * 60000L - now_ms;
    if (left > AUTOOFF_WARN_MS)
        return;
    if (!poweroff_countdown(now_ms, left, "Power off"))
        poweroff_now(now_ms);
}

static void playidle_tick(long now_ms)
{
    if (engine_state() != ENG_PLAYING || batt_charging || usb_state != USB_OFF ||
        !opt_playidle || powering_off)
        return;
    long left = last_key_ms + playidle_min[opt_playidle] * 60000L - now_ms;
    if (left > AUTOOFF_WARN_MS)
        return;
    if (!poweroff_countdown(now_ms, left, "No key: off"))
        poweroff_now(now_ms);
}

static void sleepoff_tick(long now_ms)
{
    if (!sleep_ended || powering_off)
        return;
    if (last_key_ms > sleep_ended || usb_state != USB_OFF) {
        sleep_ended = 0;                      /* a key: stay on, paused */
        return;
    }
    if (!poweroff_countdown(now_ms, sleep_ended + AUTOOFF_WARN_MS - now_ms, "Sleep: off")) {
        sleep_ended = 0;
        poweroff_now(now_ms);
    }
}

static void poweroff_now(long now_ms)
{
    if (powering_off)
        return;
    powering_off = 1;
    toast[0] = '\0';
    save_position();
    lists_save();
    engine_halt();
    if (hp.state != HP_OFF)
        bthp_quit(&hp);              /* lets the headphones know */
    sync();
    dirty = 1;
    if (run_tool(env_or("PLAYER_POWEROFF", "/sbin/poweroff"), "") != 0) {
        /* Keys stay dead while powering_off is set: give them back, and let
         * auto power off count again from now. */
        powering_off = 0;
        active_ms = now_ms;
        snprintf(toast, sizeof toast, "Power off failed");
        toast_until = now_ms + TOAST_MS;
    }
}

int ui_powering_off(void)
{
    return powering_off;
}

/* Remember music list positions by page and context. The on-disk keys are
 * hashes, so paths and tag text do not need escaping. Writes are delayed
 * until navigation settles. */
#define SCROLL_SLOTS 32
typedef struct { unsigned long long key; unsigned age; int cur, top; } scroll_slot_t;
static scroll_slot_t scroll_slots[SCROLL_SLOTS];
static unsigned scroll_age;
static long scroll_save_at;
static int scroll_changed, view_saved = -1, view_changed;
static char view_dir[LIB_PATH];
static char view_ctx[6 * TAG_MAX + 128];

static unsigned long long key_part(unsigned long long h, const char *s)
{
    for (; *s; s++)
        h = (h ^ (unsigned char)*s) * 1099511628211ULL;
    return (h ^ 255u) * 1099511628211ULL;
}

static unsigned long long scroll_current(int **cur, int **tp, int *n)
{
    unsigned long long h = 1469598103934665603ULL ^ (unsigned)mode;
    switch (mode) {
    case MODE_BROWSE: *cur = &cursor; *tp = &top; *n = nents; return key_part(h, dir);
    case MODE_ARTISTS: *cur = &art_cursor; *tp = &art_top; *n = nart; break;
    case MODE_ALBUMS:
        *cur = &alb_cursor; *tp = &alb_top; *n = nalb;
        return key_part(h, f_artist);
    case MODE_TRACKS:
        *cur = &trk_cursor; *tp = &trk_top; *n = ntrk;
        h = key_part(h, f_artist); h = key_part(h, f_album);
        h = key_part(h, f_genre); h = key_part(h, f_aa); h = key_part(h, f_by);
        return h ^ (unsigned)(f_whole + 4 * f_aa_on);
    case MODE_GENRES: *cur = &gen_cursor; *tp = &gen_top; *n = ngen; break;
    case MODE_FAVS: *cur = &fav_cursor; *tp = &fav_top; *n = nfav; break;
    case MODE_QUEUE: *cur = &q_cursor; *tp = &q_top; *n = up_n(); break;
    case MODE_RECENT: *cur = &rec_cursor; *tp = &rec_top; *n = nrecent; break;
    case MODE_TOP: *cur = &top_cursor; *tp = &top_top; *n = ntop; break;
    default: return 0;
    }
    return h;
}

static scroll_slot_t *scroll_find(unsigned long long key)
{
    for (int i = 0; i < SCROLL_SLOTS; i++)
        if (scroll_slots[i].key == key)
            return &scroll_slots[i];
    return NULL;
}

static void scroll_capture(void)
{
    int *cur, *tp, n;
    unsigned long long key = scroll_current(&cur, &tp, &n);
    if (!key || n <= 0)
        return;
    scroll_slot_t *s = scroll_find(key);
    if (s && s->cur == *cur && s->top == *tp)
        return;
    if (!s) {
        s = &scroll_slots[0];
        for (int i = 0; i < SCROLL_SLOTS; i++) {
            if (!scroll_slots[i].key) { s = &scroll_slots[i]; break; }
            if (scroll_slots[i].age < s->age) s = &scroll_slots[i];
        }
    }
    *s = (scroll_slot_t){key, ++scroll_age, *cur, *tp};
    scroll_changed = 1;
    scroll_save_at = now_cache + 2000;
}

static void scroll_restore_current(void)
{
    int *cur, *tp, n;
    unsigned long long key = scroll_current(&cur, &tp, &n);
    scroll_slot_t *s = key ? scroll_find(key) : NULL;
    if (!s || n <= 0)
        return;
    *cur = s->cur < n ? s->cur : n - 1;
    *tp = s->top < *cur ? s->top : *cur;
    if (*cur >= *tp + rows())
        *tp = *cur - rows() + 1;
}

static void scroll_load(void)
{
    char path[1024];
    settings_path(path, sizeof path, "scroll");
    FILE *f = fopen(path, "r");
    if (!f) return;
    for (int i = 0; i < SCROLL_SLOTS; i++) {
        scroll_slot_t s;
        if (fscanf(f, "%llx %u %d %d", &s.key, &s.age, &s.cur, &s.top) != 4) break;
        if (!s.key || s.cur < 0 || s.top < 0 || s.top > s.cur) continue;
        scroll_slots[i] = s;
        if (s.age > scroll_age) scroll_age = s.age;
    }
    fclose(f);
}

static void view_context(char *out, size_t cap, int v)
{
    if (v == MODE_ALBUMS)
        snprintf(out, cap, "%d\n%s\n", (int)alb_back, f_artist);
    else if (v == MODE_TRACKS)
        snprintf(out, cap, "%d %d %d\n%s\n%s\n%s\n%s\n%s\n",
                 (int)trk_back, f_whole, f_aa_on, f_artist, f_album, f_genre, f_aa, f_by);
    else
        out[0] = 0;
}

static void view_record(void)
{
    int v = mode;
    switch (mode) {
    case MODE_HOME: case MODE_BROWSE: case MODE_ARTISTS: case MODE_GENRES:
    case MODE_FAVS: case MODE_QUEUE: case MODE_RECENT: case MODE_TOP: break;
    case MODE_ALBUMS: case MODE_TRACKS: break;
    case MODE_NOW: if (!cur_path[0] && !resume_path[0]) v = MODE_HOME; break;
    default: return;
    }
    const char *d = v == MODE_BROWSE ? dir : "";
    char ctx[sizeof view_ctx];
    view_context(ctx, sizeof ctx, v);
    if (view_saved == v && !strcmp(view_dir, d) && !strcmp(view_ctx, ctx)) return;
    view_saved = v;
    snprintf(view_dir, sizeof view_dir, "%s", d);
    snprintf(view_ctx, sizeof view_ctx, "%s", ctx);
    view_changed = 1;
    scroll_save_at = now_cache + 2000;
}

static void navigation_save(void)
{
    if (scroll_changed) {
        char buf[SCROLL_SLOTS * 64 + 1];
        size_t used = 0;
        for (int i = 0; i < SCROLL_SLOTS; i++) {
            scroll_slot_t *s = &scroll_slots[i];
            if (!s->key) continue;
            int len = snprintf(buf + used, sizeof buf - used, "%llx %u %d %d\n", s->key, s->age, s->cur, s->top);
            if (len < 0 || (size_t)len >= sizeof buf - used) break;
            used += (size_t)len;
        }
        buf[used] = 0;
        if (settings_write("scroll", buf) == 0) scroll_changed = 0;
    }
    if (view_changed) {
        if (settings_write("view_dir", view_dir) == 0 && settings_write("view_ctx", view_ctx) == 0 &&
            settings_save_int("last_screen", view_saved) == 0)
            view_changed = 0;
    }
}

static mode_t_ music_back(int v)
{
    return v == MODE_ARTISTS || v == MODE_ALBUMS || v == MODE_GENRES ? (mode_t_)v : MODE_HOME;
}

static void read_view_line(FILE *f, char *out, size_t cap)
{
    if (!fgets(out, cap, f)) out[0] = 0;
    out[strcspn(out, "\r\n")] = 0;
}

static void restore_view(void)
{
    int v = settings_load_int("last_screen", MODE_HOME);
    view_saved = MODE_HOME;
    if (v == MODE_NOW && resume_path[0]) {
        mode = MODE_NOW;
        resume_screen = 1;
        now_back = MODE_HOME;
    } else if (v == MODE_BROWSE) {
        char path[1024];
        settings_path(path, sizeof path, "view_dir");
        FILE *f = fopen(path, "r");
        char d[LIB_PATH] = "";
        if (f) { if (!fgets(d, sizeof d, f)) d[0] = 0; fclose(f); }
        size_t n = strlen(root);
        struct stat st;
        if (strncmp(d, root, n) == 0 && (d[n] == 0 || d[n] == '/') &&
            stat(d, &st) == 0 && S_ISDIR(st.st_mode)) {
            snprintf(dir, sizeof dir, "%s", d);
            reload(NULL);
            mode = MODE_BROWSE;
            snprintf(view_dir, sizeof view_dir, "%s", d);
        }
    } else if (v == MODE_ARTISTS || v == MODE_GENRES || v == MODE_FAVS ||
               v == MODE_QUEUE || v == MODE_RECENT || v == MODE_TOP) {
        mode = (mode_t_)v;
    } else if (v == MODE_ALBUMS || v == MODE_TRACKS) {
        char path[1024], line[64];
        settings_path(path, sizeof path, "view_ctx");
        FILE *f = fopen(path, "r");
        if (f) {
            read_view_line(f, line, sizeof line);
            int back = MODE_HOME, whole = 0, aa = 0;
            if (v == MODE_ALBUMS) {
                char artist[TAG_MAX];
                (void)sscanf(line, "%d", &back);
                read_view_line(f, artist, sizeof artist);
                open_albums(artist, music_back(back));
            } else {
                (void)sscanf(line, "%d %d %d", &back, &whole, &aa);
                read_view_line(f, f_artist, sizeof f_artist);
                read_view_line(f, f_album, sizeof f_album);
                read_view_line(f, f_genre, sizeof f_genre);
                read_view_line(f, f_aa, sizeof f_aa);
                read_view_line(f, f_by, sizeof f_by);
                f_whole = whole >= 0 && whole <= 2 ? whole : 0;
                f_aa_on = !!aa;
                trk_back = music_back(back);
                build_tracks();
                mode = MODE_TRACKS;
            }
            fclose(f);
        } else if (v == MODE_ALBUMS) {
            open_albums("", MODE_HOME);
        }
    }
    if (mode != MODE_HOME) {
        view_saved = mode;
        view_context(view_ctx, sizeof view_ctx, mode);
        if ((mode == MODE_ARTISTS || mode == MODE_ALBUMS || mode == MODE_TRACKS ||
             mode == MODE_GENRES) && !index_get()->n)
            scroll_pending = 1;
        else
            scroll_restore_current();
    }
}

void ui_init(const char *r)
{
    usbi_ensure_init();
    snprintf(root, sizeof root, "%s", r);
    (void)fo_init(root);
    roomui_set_card(root);
    deckui_set_card(root);
    snprintf(dir, sizeof dir, "%s", r);
    srand((unsigned)time(NULL));
    opt_crossfade = settings_load_int("crossfade", 0);
    if (opt_crossfade < 0 || opt_crossfade >= N_CROSSFADE)
        opt_crossfade = 0;
    feed_set_crossfade(opt_crossfade * 1000);
    opt_readable = settings_load_int("readability", 0);
    opt_compact = settings_load_int("compact", 0) != 0;
    pin_mask = settings_load_int("pins", (1u << R_CROSSFADE) | (1u << R_COMPACT) | (1u << R_READABLE));
    pins_build();
    if (opt_readable < 0 || opt_readable >= N_READABLE)
        opt_readable = 0;
    ui_high_contrast = (opt_readable & 2) != 0;
    opt_shuffle = settings_load_int("shuffle", 0) != 0;
    opt_repeat = settings_load_int("repeat", REP_OFF);
    if (opt_repeat < 0 || opt_repeat > REP_ONE)
        opt_repeat = REP_OFF;
    opt_resume = settings_load_int("resume", 1) != 0;
    opt_rg = settings_load_int("replaygain", 1);
    if (opt_rg < 0 || opt_rg > 2)
        opt_rg = 1;
    engine_set_replaygain(opt_rg);
    opt_speed = settings_load_int("speed_pct", 100);
    if (opt_speed != 75 && opt_speed != 100 && opt_speed != 125)
        opt_speed = 100;
    engine_set_speed(opt_speed);
    {
        char csvp[160];
        snprintf(csvp, sizeof csvp, "%.140s/wifi_bssids.csv", root);
        wifi_set_csv_path(csvp);
    }
    (void)v1_bm_load_settings(&bm_store, root);
    bm_dirty = 0;
    opt_lock = settings_load_int("keylock", 1) != 0;
    opt_autooff = settings_load_int("autooff", 0);
    if (opt_autooff < 0 || opt_autooff >= N_AUTOOFF)
        opt_autooff = 0;
    opt_playidle = settings_load_int("playidle", 2);
    if (opt_playidle < 0 || opt_playidle >= N_PLAYIDLE)
        opt_playidle = 2;
    opt_chain = settings_load_int("chain", 0) != 0;
    opt_sleepoff = settings_load_int("sleepoff", 1) != 0;
    opt_maxvol = settings_load_int("maxvol", 2);
    if (opt_maxvol < 0 || opt_maxvol >= N_MAXVOL)
        opt_maxvol = 0;
    opt_fade = settings_load_int("fade", 0);
    /* "lyrics" (0 or 1) was the setting before the cover view. */
    opt_view = settings_load_int("np_view", settings_load_int("lyrics", 0) ? VIEW_LYRICS : VIEW_SPECTRUM);
    if (opt_view < 0 || opt_view >= N_VIEWS)
        opt_view = VIEW_SPECTRUM;
    cover_set_decoder(cover_file_decode);
    cover_set_mem_decoder(cover_mem_decode);
    opt_aa_list = settings_load_int("aa_list", 0) != 0;
    if (opt_fade < 0 || opt_fade >= N_FADE)
        opt_fade = 0;
    engine_set_fade(fade_ms_of[opt_fade]);
    engine_set_balance(settings_load_int("balance", 0));
    eq_defaults(&eq_cfg);
    eq_load_file("eq", &eq_cfg);
    eq_has_custom = eq_load_file("eq_custom", &eq_custom) == 0;
    eq_changed(0);
    aeq_load_cur();
    opt_xfeed = settings_load_int("crossfeed", 0);
    if (opt_xfeed < 0 || opt_xfeed >= XF_LEVELS)
        opt_xfeed = 0;
    engine_set_crossfeed(opt_xfeed);
    opt_dyneq = settings_load_int("dyneq", 0);
    if (opt_dyneq < 0 || opt_dyneq >= DYNEQ_MODES)
        opt_dyneq = 0;
    engine_set_dyneq(opt_dyneq);
    opt_loudness = settings_load_int("loudness", 0);
    if (opt_loudness < 0 || opt_loudness >= LOUDNESS_MODES)
        opt_loudness = 0;
    engine_set_loudness(opt_loudness);
    opt_bootvol = settings_load_int("bootvol", 3);
    if (opt_bootvol < 0 || opt_bootvol >= N_BOOTVOL)
        opt_bootvol = 0;
    if (opt_bootvol)
        engine_set_volume(bootvol_step[opt_bootvol]);
    for (int i = 0; i < N_KEYS; i++) {
        key_map[i] = settings_load_int(key_setting[i], i);
        if (key_map[i] < 0 || key_map[i] >= N_KEYS)
            key_map[i] = i;
    }
    if (engine_volume() > vol_cap())
        engine_set_volume(vol_cap());     /* a saved volume above the cap */
    opt_timeout = settings_load_int("timeout", 1);
    if (opt_timeout < 0 || opt_timeout >= N_TIMEOUT)
        opt_timeout = 1;
    opt_bright = settings_load_int("brightness", -1);
    if (opt_bright >= 0 && opt_bright < N_BRIGHT)
        backlight_level(bright_values[opt_bright]);
    else
        opt_bright = 3;
    snprintf(opt_device_name, sizeof opt_device_name, "%s", V1_DEFAULT_DEVICE_NAME);
    {
        char dn_path[256];
        settings_path(dn_path, sizeof dn_path, "device_name");
        FILE *df = fopen(dn_path, "r");
        if (df) {
            char buf[32];
            if (fgets(buf, sizeof buf, df)) {
                size_t l = strlen(buf);
                while (l > 0 && (buf[l - 1] == '\n' || buf[l - 1] == '\r' || buf[l - 1] == ' '))
                    buf[--l] = '\0';
                if (l > 0)
                    snprintf(opt_device_name, sizeof opt_device_name, "%s", buf);
            }
            fclose(df);
        }
    }
    style_load();
    usb_ro = settings_load_int("usb_ro", 0) != 0;
    usb_apply_ro_sysfs(usb_ro);
    if (settings_load_int("tagwatch", 0))
        tagui_restore();
    vault_load_entries();
    favs_load();
    recent_load();
    counts_load();
    mode = MODE_HOME;
    home_cursor = 1;        /* Library; the card (0) when there is a track to resume */
    index_start(root);
    pidx = -1;
    cur_path[0] = '\0';
    q_load();
    from_queue = pl_dirty = pl_wait = 0;
    list_left = settings_load_int("listpos", -1);
    wifi_boot = 1;                       /* from the first tick, when the cable is known */
    wifi_asleep = 0;
    opt_wifisave = settings_load_int("wifisave", 1) != 0;
    battlog_read();
    bthp_init(&hp);
    hp_music = 0;
    hp_boot = settings_load_int("bthp_on", 0);
    if (settings_load_int("cast", 0))
        (void)cast_set_enabled(1);
    menu_on = 0;
    resume_path[0] = '\0';

    /* Validate the resume track with one stat instead of scanning its folder
     * during startup. Playback waits for Play. */
    char last[LIB_PATH];
    size_t rl = strlen(root);
    struct stat st;
    if (settings_load_last(last, sizeof last) == 0 && strncmp(last, root, rl) == 0 &&
        last[rl] == '/' && stat(last, &st) == 0 && S_ISREG(st.st_mode)) {
        snprintf(resume_path, sizeof resume_path, "%s", last);
        resume_ms = (unsigned long long)settings_load_int("lastpos", 0) * 1000;
        home_cursor = 0;
    }
    reload(NULL);
    scroll_load();
    restore_view();
}

void ui_shutdown(void)
{
    scroll_capture();
    view_record();
    navigation_save();
    jack_lent = 0;
    profui_close();
    tagui_pause();
    throwui_stop();
    safe_forget();
    usbi_close(&usbi_mon);
    siggen_stop();
    if (hp.state != HP_OFF)
        bthp_quit(&hp);
    cover_stop();
    cov_dir[0] = cov_track[0] = '\0';
    cov_wait = 0;
    save_position();
    if (batt_log.live)
        battlog_write();
    if (bm_dirty) {
        (void)v1_bm_save_settings(&bm_store);
        bm_dirty = 0;
    }
    lists_save();
}

const char *ui_dir(void)
{
    return dir;
}

static const char *item_name(int it);

const char *ui_cursor_name(void)
{
    switch (mode) {
    case MODE_GROUP:
        return home_group >= 0 && hgroups[home_group].n > 0 ? item_name(hgroups[home_group].items[grp_cursor]) : "";
    case MODE_ARTISTS:
        return nart ? cname(art[art_cursor].rep) : "";
    case MODE_ALBUMS:
        return !nalb ? "" : alb[alb_cursor].rep < 0 ? "All songs" : ix(alb[alb_cursor].rep)->album;
    case MODE_TRACKS:
        return ntrk ? ix(trk[trk_cursor])->title : "";
    case MODE_GENRES:
        return ngen ? genre_of(ix(gen[gen_cursor].rep)) : "";
    case MODE_PLAYLISTS:
        return nm3u ? base_name(m3u_files[m3u_cursor]) : "";
    case MODE_PLTRACKS:
        return plm.n ? base_name(plm_path(plm_cursor)) : "";
    case MODE_WIFI:
        return wifi_cursor_name();
    case MODE_MODEM:
        return (modem_n > 0 && modem_idx >= 0 && modem_idx < modem_n)
                   ? modem_msgs[modem_idx].label : "";
    case MODE_IR: {
        if (ir_scene_page)
            return ir_scenes[ir_scene_cursor].name;
        if (ir_cursor == ir_scene_row())
            return "AV scenes";
        if (ir_cursor == 0)
            return "Library";
        if (ir_cursor == 1)
            return "Carrier PCM";
        if (ir_cursor == 2)
            return "Power Sweep";
        int g = ir_index_in_cat_all(ir_cat, ir_cursor - 3);
        v1_ir_preset_t p;
        return ir_get_preset_any(g, &p) ? p.name : "";
    }
    case MODE_PROF:
        return profui_cursor_name();
    case MODE_TAGS:
        return tagui_cursor_name();
    case MODE_THROW:
    case MODE_WAKE:
        return roomui_cursor_name(mode == MODE_WAKE);
    case MODE_SCRIPTS:
    case MODE_RECOVER:
        return deckui_cursor_name(mode == MODE_RECOVER);
    case MODE_PASSKEY:
        return passkey_cursor_name();
    case MODE_AIR:
        return airui_cursor_name();
    case MODE_STORAGE:
        return stor_n ? stor_name(-1) : "";
    case MODE_SYSINFO:
        return sys_names[sys_view == SYS_NOW ? sys_row : sys_view];
    case MODE_SEARCH: {
        static char lab[2];
        if (!s_focus)
            return pick_label(s_pick, lab);
        return !s_rows() ? "" : s_cursor < n_sgrp ? grp_name(s_cursor) : ix(sres[s_cursor - n_sgrp])->title;
    }
    case MODE_SIGGEN: {
        static const char *const sr[5] = { "Waveform", "Frequency", "L/R Phase", "Output Level", "Emit Burst" };
        return sig_cursor >= 0 && sig_cursor < 5 ? sr[sig_cursor] : "";
    }
    case MODE_VAULT:
        return (vault_n > 0 && vault_idx < vault_n) ? vault_entries[vault_idx].label : "";
    case MODE_HEX:
        return base_name(hex_path);
    case MODE_CUE:
        return (cue_loaded && cue_cursor >= 0 && cue_cursor < active_cue.ntracks)
                   ? active_cue.tracks[cue_cursor].title : "";
    case MODE_NETDIAG: {
        static const char *const nv[3] = { "Ifaces & Routes", "ARP Neighbors", "Ping / TCP Probe" };
        return nv[net_view % 3];
    }
    case MODE_ISO:
        return (iso_n > 0 && iso_idx < iso_n) ? iso_entries[iso_idx].name : "";
    default:
        return nents > 0 ? ents[cursor].name : "";
    }
}

const char *ui_screen(void)
{
    if (mode == MODE_WIFI)
        return wifi_screen_name();
    static const char *const names[] = {"home", "browse", "now", "favs", "settings", "queue",
                                        "artists", "albums", "tracks", "search", "recent",
                                        "top", "usb", "group", "wifi", "dac", "genres",
                                        "playlists", "playlist", "modem", "ir",
                                        "siggen", "vault", "hex", "cue",
                                        "netdiag", "iso", "serial", "smart", "btdac", "ducky", "sysinfo",
                                        "storage", "bthp", "battery", "tags", "profiler", "throw", "wake", "scripts", "recover", "passkey", "lab", "air", "snoop"};
    return (int)mode < (int)(sizeof names / sizeof names[0]) ? names[mode] : "?";
}

const char *ui_now_path(void)
{
    return cur_path;
}

static void song_title(const char *path, char *out, unsigned size);

const char *ui_now_title(void)
{
    static char buf[LIB_PATH];
    if (cue_playing)
        cue_sync_live();
    if (cur_tags.title[0])
        snprintf(buf, sizeof buf, "%s", cur_tags.title);
    else if (cur_path[0])
        song_title(cur_path, buf, sizeof buf);
    else
        buf[0] = '\0';
    return buf;
}

int ui_playlist_len(void)
{
    return nplist;
}

void ui_browse(const char *folder)
{
    resume_screen = 0;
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
    return plays_of(path);
}

/* ---- the quick panel ----
 * Hold Play in Now Playing: the settings wanted while a song plays, heard as
 * they change, and what can be done with that song. The keys are those of
 * every other screen. */

/* What the Equalizer row steps through: Off, the EQ presets (Flat is Off), then
 * the owner's own bands when there are any. */
/* The profiles on the card, looked for once and again when the card is read. */
#define SOUND_FILES 8                 /* more than these are only in the list */
static int sound_files(void)
{
    if (!aeq_looked) {
        (void)ui_autoeq_count();
        aeq_looked = 1;
    }
    return aeq_n < SOUND_FILES ? aeq_n : SOUND_FILES;
}

/* The next sound: off, the profiles on the card, the presets, the own bands. */
static void sound_step(int d)
{
    char nm[LIB_NAME];
    int files = sound_files(), p = eq_preset_of(&eq_cfg), at = -1, own = eq_has_custom;
    for (int i = 0; i < files && aeq_has_cur; i++) {
        aeq_name(aeq_files[i], nm, sizeof nm);
        if (strcmp(nm, aeq_cur_name) == 0)
            at = i;
    }
    if (own && at >= 0 && eq_custom.preamp_hd == aeq_cur.preamp_hd &&
        memcmp(eq_custom.band, aeq_cur.band, sizeof eq_custom.band) == 0)
        own = 0;                      /* the own bands are that profile */
    int presets = EQ_N_PRESETS - 1, n = 1 + files + presets + own;
    int i = !eq_cfg.on || p == 0 ? 0 : aeq_in_use() && at >= 0 ? 1 + at : p > 0 ? files + p : n - 1;
    for (int k = 0; k < n; k++) {     /* a file that cannot be read is passed over */
        i = (i + d + n) % n;
        if (i < 1 || i > files || aeq_use(i - 1, NULL) == 0)
            break;
    }
    if (i >= 1 && i <= files)
        return;
    if (i > files && i <= files + presets)
        eq_apply_preset(&eq_cfg, i - files);
    else if (i > files + presets)
        eq_cfg = eq_custom;
    eq_cfg.on = i > 0;
    eq_changed(1);
}

static const char *sound_name(void)
{
    return eq_cfg.on && aeq_in_use() ? aeq_cur_name : eq_name();
}

enum { QP_SHUFFLE, QP_REPEAT, QP_QUEUE, QP_FAV, QP_RATE, QP_ALBUM, QP_EQ, QP_SPEED, QP_SLEEP, QP_VIEW, QP_AB, QP_DELETE, QP_LIST, N_QP };
#define QP_VIS 6
static int quick_cur, quick_top, quick_last;
static long quick_at;                 /* when it opened; it slides in from there */

static void quick_show(void)
{
    if (quick_top > quick_cur)
        quick_top = quick_cur;
    if (quick_top < quick_cur - QP_VIS + 1)
        quick_top = quick_cur - QP_VIS + 1;
}

static void quick_open(void)
{
    quick_on = 1;
    quick_cur = quick_last;
    quick_top = 0;
    quick_show();
    quick_at = now_cache;
    skip_pending = 0;
    dirty = 1;
}

/* A-B repeat, one press at a time: A, then B, then off. */
static void ab_step(void)
{
    long long el = (long long)engine_elapsed_ms();
    if (ab_a < 0) {
        ab_a = el;
    } else if (ab_b >= 0) {
        ab_a = ab_b = -1;
    } else if (el < ab_a + AB_MIN_MS) {
        show_toast("B must be 1 s after A");
    } else {
        ab_b = el;
        engine_seek((unsigned long long)ab_a);
    }
}

static const char *quick_text(int row, char *val, unsigned size)
{
    static const char *const l[N_QP] = {"Shuffle", "Repeat", "Queue", "Favourite", "Rating", "Same album", "Equalizer", "Speed",
                                        "Sleep timer", "View", "A-B repeat", "Delete song", "Back to list"};
    static const char *const views[N_VIEWS] = {"Spectrum", "Lyrics", "Cover", "Waves", "Focus"};
    char a[16], b[16];
    switch (row) {
    case QP_FAV: snprintf(val, size, "%s", fav_index(cur_path) >= 0 ? "Yes" : "No"); break;
    case QP_RATE:
        if (rating_get(cur_path))
            snprintf(val, size, "%d/5 ›", rating_get(cur_path));
        else
            snprintf(val, size, "Unrated ›");
        break;
    case QP_QUEUE: snprintf(val, size, up_n() ? "%d up next ›" : "Last song ›", up_n()); break;
    case QP_ALBUM: {
        int kind = cur_path[0] ? like_song() : LIKE_FOLDER;
        if (kind == LIKE_FOLDER && cur_path[0]) {
            snprintf(like.name, sizeof like.name, "%s", cur_path);
            char *sl = strrchr(like.name, '/');
            if (sl)
                *sl = '\0';
            snprintf(val, size, "%s ›", base_name(like.name));
        } else
            snprintf(val, size, "%s ›", kind == LIKE_FOLDER ? "" : like.name);
        return kind == LIKE_ALBUM ? "Same album" : kind == LIKE_ARTIST ? "Same artist" : "Same folder";
    }
    case QP_SHUFFLE: snprintf(val, size, "%s", opt_shuffle ? "On" : "Off"); break;
    case QP_REPEAT:
        snprintf(val, size, "%s", opt_repeat == REP_ONE ? "This song" : opt_repeat == REP_ALL ? "All" : "Off");
        break;
    case QP_EQ: snprintf(val, size, "%s", sound_name()); break;
    case QP_SPEED: snprintf(val, size, "%s", speed_name()); break;
    case QP_SLEEP: sleep_text(val, size); break;
    case QP_VIEW: snprintf(val, size, "%s", views[opt_view]); break;
    case QP_AB:
        if (ab_a < 0) {
            snprintf(val, size, "Off");
            break;
        }
        mmss(a, sizeof a, (unsigned long long)ab_a);
        if (ab_b >= 0)
            mmss(b, sizeof b, (unsigned long long)ab_b);
        snprintf(val, size, "%s - %s", a, ab_b >= 0 ? b : "?");
        break;
    case QP_LIST: snprintf(val, size, "%s ›", cur_path[0] ? song_list_name() : ""); break;
    default: snprintf(val, size, "›"); break;
    }
    return l[row];
}

static void quick_action(action_t a)
{
    int d = a == ACT_PREV ? -1 : 1;
    switch (a) {
    case ACT_NEXT:
    case ACT_PREV:
    case ACT_PLAYPAUSE:
        if (a != ACT_PLAYPAUSE) {
            quick_cur = (quick_cur + d + N_QP) % N_QP;
            break;
        }
        if (key_repeats > 0)
            break;                            /* one press, one value */
        switch (quick_cur) {
        case QP_FAV:
            if (cur_path[0])
                fav_toggle(cur_path);
            break;
        case QP_RATE:
            if (cur_path[0]) {
                quick_on = 0;
                menu_mode = MODE_NOW;
                menu_group = 0;
                menu_index = -1;
                snprintf(menu_path, sizeof menu_path, "%s", cur_path);
                menu_run(M_RATE);
            }
            break;
        case QP_QUEUE:
            quick_on = 0;
            queue_open(MODE_NOW);
            break;
        case QP_ALBUM:
            if (!cur_path[0])
                break;
            quick_on = 0;
            open_like_song();
            break;
        case QP_LIST:
            if (!cur_path[0])
                break;
            quick_on = 0;
            open_song_list();
            break;
        case QP_SHUFFLE: order_apply(!opt_shuffle, opt_repeat); break;
        case QP_REPEAT:
            order_apply(opt_shuffle, opt_repeat == REP_OFF ? REP_ALL : opt_repeat == REP_ALL ? REP_ONE : REP_OFF);
            break;
        case QP_EQ: sound_step(d); break;
        case QP_SPEED: speed_step(d); break;
        case QP_SLEEP: sleep_step(d); break;
        case QP_VIEW:
            opt_view = (opt_view + d + N_VIEWS) % N_VIEWS;
            settings_save_int("np_view", opt_view);
            break;
        case QP_AB: ab_step(); break;
        default:                              /* Delete: asks first */
            if (!cur_path[0])
                break;
            quick_on = 0;
            menu_mode = MODE_NOW;
            menu_group = 0;
            menu_index = -1;
            snprintf(menu_path, sizeof menu_path, "%s", cur_path);
            menu_run(M_DELETE);
            break;
        }
        break;
    case ACT_BACK:
        quick_on = 0;
        break;
    case ACT_PLAY_HOLD: quick_on = 0; break;
    default: break;
    }
    quick_show();
    quick_last = quick_cur;
    dirty = 1;
}

const char *ui_quick_row(void)
{
    static char row[128];
    char val[96];
    if (!quick_on || mode != MODE_NOW)
        return "";
    const char *l = quick_text(quick_cur, val, sizeof val);
    snprintf(row, sizeof row, "%s: %s", l, val);
    return row;
}

/* Tests: tile 0 is Home on the Now Playing card, 10 Home on the Settings
 * card; the others open the group that holds that screen, the cursor on it. */
void ui_home(int tile)
{
    resume_screen = 0;
    mode = MODE_HOME;
    home_group = -1;
    menu_on = quick_on = 0;
    row_edit = 0;
    slide_from = 0;
    memset(grp_was, 0, sizeof grp_was);
    home_cursor = tile == 10 ? 1 + GRP_SETTINGS : 0;
    for (int g = 0; tile > 0 && g < N_GRP; g++)
        for (int i = 0; i < hgroups[g].n; i++)
            if (hgroups[g].items[i] == tile) {
                mode = MODE_GROUP;
                home_group = g;
                grp_cursor = i;
                grp_top = 0;
                grp_show(&hgroups[g]);
                int up = grp_from[g].item ? grp_from[g].in : g;
                home_cursor = 1 + up;
                for (int k = 0; up != g && k < hgroups[up].n; k++)
                    if (hgroups[up].items[k] == grp_from[g].item)
                        grp_was[up] = k;
                dirty = 1;
                return;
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

const char *ui_lyric_now(void)
{
    lyr_sync();
    return lrc_text(&lyr, lyr_line(engine_elapsed_ms(), engine_length_ms()));
}

int ui_up_next(void)
{
    return up_n();
}

int ui_up_next_path(int i, char *out, unsigned size)
{
    return up_path(i, out, size);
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

int ui_cover_wait(void)
{
    cover_sync();
    cover_wait();
    cover_poll();
    cov_wait = 0;
    return cover_status();
}

static void ui_action_(action_t a);

/* A screen opened from a group goes back to that group, not to Home. */
static void act_back_to_group(action_t a)
{
    mode_t_ before = mode;
    ui_action_(a);
    if (mode == MODE_HOME && home_group >= 0 && before != MODE_HOME &&
        before != MODE_GROUP && before != MODE_NOW && before != MODE_USB)
        mode = MODE_GROUP;
}

/* Power held: Home, from any screen, however deep, and through any panel over
 * it: one hold is always enough. Each screen still ends as Back ends it (a
 * radio stops, a value is kept); folders and the search keep their place. On
 * Home it is the song, so the two are one hold apart. */
static void go_home(void)
{
    if (powering_off)
        return;
    if (!screen_on) {
        ui_action_(ACT_POWER);                /* only wakes it */
        return;
    }
    int over = usbi_on || plug_on || menu_on;
    if (mode == MODE_USB || (mode == MODE_HOME && !over)) {
        act_back_to_group(ACT_BACK);
        return;
    }
    if (plug_on)
        plug_close();
    usbi_on = menu_on = quick_on = 0;
    if (mode == MODE_DAC)
        mode = MODE_HOME;                     /* the computer plays on; Back stops it */
    if (mode == MODE_NOW) {
        mode = now_back;
        list_follow();                        /* the list will be on this song */
        mode = MODE_HOME;
    }
    for (int i = 0; i < 80 && mode != MODE_HOME && mode != MODE_NOW && mode != MODE_BROWSE &&
                    mode != MODE_SEARCH && mode != MODE_GROUP; i++) {
        act_back_to_group(ACT_BACK);
        if (mode == MODE_USB)
            return;
    }
    if (mode == MODE_GROUP) {
        if (row_edit)
            row_edit_action(ACT_BACK);
        if (home_group >= 0)
            grp_was[home_group] = grp_cursor;
    }
    mode = MODE_HOME;
    home_group = -1;
    home_cursor = 0;
    slide_from = 0;
    dirty = 1;
}

void ui_action(action_t a)
{
    int *c, *t, n;
    unsigned long long before = scroll_current(&c, &t, &n);
    mode_t_ old_mode = mode;
    scroll_capture();
    if (a != ACT_NONE)
        scroll_pending = 0;
    if (a == ACT_HOME)
        go_home();
    else
        act_back_to_group(a);
    if (mode != MODE_NOW)
        resume_screen = 0;
    if (mode != MODE_QUEUE)
        q_edit = 0;
    unsigned long long after = scroll_current(&c, &t, &n);
    if (after && after != before && old_mode != MODE_NOW)
        scroll_restore_current();
    scroll_capture();
    view_record();
}

static void ui_action_(action_t a)
{
    if (powering_off)
        return;
    if (a >= ACT_BT_PLAY) {
        bt_key(a);
        return;
    }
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
    } else if (a == ACT_POWER && mode == MODE_NOW && !plug_on && !usbi_on && !quick_on && !menu_on) {
        screen_on = 0;
        backlight_set(0);
        return;
    }
    if (a == ACT_POWER)
        a = ACT_BACK;
    /* Automatic USB Inspector overlay takes keys (volume still works). */
    if (usbi_on && a != ACT_VOL_UP && a != ACT_VOL_DOWN) {
        usbi_action(a);
        return;
    }
    /* The plug screen takes the keys (not the key map of Now Playing under
     * it); volume still works. */
    if (plug_on && a != ACT_VOL_UP && a != ACT_VOL_DOWN) {
        plug_action(a);
        return;
    }
    if (quick_on && mode != MODE_NOW)
        quick_on = 0;
    if (quick_on && !plug_on && !usbi_on && a != ACT_VOL_UP && a != ACT_VOL_DOWN) {
        quick_action(a);
        return;
    }
    if (mode == MODE_NOW && !menu_on && !quick_on && !plug_on && !usbi_on) {
        a = remap_key(a);
        if (a == ACT_NONE)
            return;
    }
    /* Volume works on every screen. */
    if ((a == ACT_VOL_UP || a == ACT_VOL_DOWN) && !(mode == MODE_PROF && !menu_on && profui_takes_volume())) {
        if (mode != MODE_THROW || menu_on || !throwui_volume(a == ACT_VOL_UP ? 1 : -1))
            set_volume(a == ACT_VOL_UP ? 1 : -1);
        dirty = 1;
        return;
    }
    if (menu_on) {
        menu_action(a);
        return;
    }
    if (mode == MODE_QUEUE && q_edit && a == ACT_PLAY_HOLD) {
        queue_action(a);
        return;
    }
    if (a == ACT_PLAY_HOLD && mode == MODE_NOW && resume_screen)
        return;
    if (a == ACT_PLAY_HOLD && mode == MODE_NOW) {
        quick_open();
        return;
    }
    if (a == ACT_PLAY_HOLD && mode == MODE_GROUP && !row_edit &&
        hgroups[home_group].items[grp_cursor] >= SET_BASE &&
        pin_allowed(hgroups[home_group].items[grp_cursor] - SET_BASE)) {
        group_action(a);
        return;
    }
    if (a == ACT_PLAY_HOLD && mode != MODE_BTHP && mode != MODE_STORAGE && mode != MODE_WAKE &&
        mode != MODE_THROW && mode != MODE_SCRIPTS && mode != MODE_RECOVER && mode != MODE_LAB && mode != MODE_AIR && mode != MODE_SNOOP && !(mode == MODE_SEARCH && !s_focus)) {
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
    case MODE_WIFI:
        if (wifi_action(a))
            mode = wifi_back;
        dirty = 1;
        break;
    case MODE_DAC: dac_action(a); break;
    case MODE_GENRES: genres_action(a); break;
    case MODE_PLAYLISTS: playlists_action(a); break;
    case MODE_PLTRACKS: pltracks_action(a); break;
    case MODE_MODEM: modem_action(a); break;
    case MODE_IR: ir_action(a); break;
    case MODE_SIGGEN: siggen_action(a); break;
    case MODE_VAULT: vault_action(a); break;
    case MODE_PASSKEY: passkey_key(a); break;
    case MODE_LAB: {
        int r = labui_action(a);
        if (r == 2)
            lab_run();
        else if (r)
            mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        dirty = 1;
        break;
    }
    case MODE_AIR:
        if (airui_action(a))
            mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        dirty = 1;
        break;
    case MODE_HEX: hex_action(a); break;
    case MODE_CUE: cue_action(a); break;
    case MODE_NETDIAG: netdiag_action(a); break;
    case MODE_ISO: iso_action(a); break;
    case MODE_SERIAL: serial_action(a); break;
    case MODE_BTDAC: btdac_action(a); break;
    case MODE_BTHP: bthp_action(a); break;
    case MODE_BATTERY: battery_action(a); break;
    case MODE_DUCKY: ducky_ui_action(a); break;
    case MODE_SYSINFO: sysinfo_action(a); break;
    case MODE_STORAGE: storage_action(a); break;
    case MODE_PROF:
        if (profui_action(a, now_cache))
            mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        dirty = 1;
        break;
    case MODE_SCRIPTS: {
        int r = scriptui_action(a);
        if (r > 1)
            open_ducky(r - 2);
        else if (r)
            mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        dirty = 1;
        break;
    }
    case MODE_SNOOP:
        if (snoopui_action(a, now_cache))
            mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        dirty = 1;
        break;
    case MODE_RECOVER:
        if (recui_action(a))
            mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        dirty = 1;
        break;
    case MODE_THROW:
    case MODE_WAKE:
        if (mode == MODE_THROW ? throwui_action(a, now_cache) : wakeui_action(a, now_cache))
            mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        dirty = 1;
        break;
    case MODE_TAGS: {
        int save = 0;
        if (tagui_action(a, now_cache, &save))
            mode = tag_back == MODE_HOME && home_group >= 0 ? MODE_GROUP : tag_back;
        if (save)
            settings_save_int("tagwatch", tagui_on());
        dirty = 1;
        break;
    }
    case MODE_SMART: smart_action(a); break;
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
        off_list(1);
        up_shift();
        break;
    case NX_LIST:
        pidx = queued;
        off_list(0);
        up_shift();
        break;
    case NX_FOLDER:
        enter_folder(chain_dir, chain_first);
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
    if (sleep_mode_val == -1) {
        sleep_cancel_fade_restore();
        sleep_mode_val = 0;
        save_position();
        screen_on = 0;
        backlight_set(0);
        fail_streak = 0;
        dirty = 1;
        return;
    }
    if (engine_read_error()) {   /* the card failed under the song: say so, do not run down the list */
        fail_streak = 0;
        show_toast("Card read error: stopped");
        dirty = 1;
        return;
    }
    if (cue_playing && cue_loaded && active_cue.ntracks > 0) {
        int nx = cue_track_idx + 1;
        if (opt_repeat != REP_ONE && cue_track_idx >= 0 && nx < active_cue.ntracks &&
            strcmp(active_cue.tracks[nx].file, cue_file) != 0) {
            (void)cue_jump_track(nx, 0);     /* one file per track: the next file */
            return;
        }
        if (opt_repeat == REP_ONE && cue_track_idx >= 0) {
            (void)cue_jump_track(cue_track_idx, 0);
        } else if (opt_repeat == REP_ALL) {
            (void)cue_jump_track(0, 0);
        } else {
            fail_streak = 0;
            dirty = 1;
        }
        return;
    }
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

void ui_set_battery(int pct, int charging)
{
    if (pct < 0) {
        batt_override = 0;
        batt_pct = -1;
        batt_charging = 0;
    } else {
        if (pct > 100) pct = 100;
        batt_override = 1;
        batt_pct = pct;
        batt_charging = charging ? 1 : 0;
    }
    dirty = 1;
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

static int spec_active(void)
{
    return screen_on && cur_path[0] && engine_state() == ENG_PLAYING && !quick_on &&
           ((mode == MODE_NOW && (opt_view == VIEW_SPECTRUM || opt_view == VIEW_WAVE)) ||
            mode == MODE_HOME);
}

/* Ease the visualizer back on battery after the keys have been idle.
 * Navigation and other redraws still happen immediately. */
static int spec_period(void)
{
    if (batt_pct >= 0 && !batt_charging && now_cache - last_key_ms > 5000)
        return mode == MODE_HOME ? 150 : 100;
    return SPEC_FRAME_MS;
}

/* The panel's way still to go up, in pixels. */
static int motion;
static long menu_at, toast_at;         /* when the menu, the message came up */

static int come_in(long at, int px)
{
    long t = now_cache - at;
    if (!motion || !at || t < 0 || t >= SLIDE_MS)
        return 0;
    float k = 1.0f - (float)t / SLIDE_MS;
    return (int)((float)px * k * k);
}

static int panel_offset(long at, int h)
{
    if (!motion)
        return 0;
    long t = now_cache - at;
    if (t < 0 || t >= SLIDE_MS)
        return 0;
    float k = 1.0f - (float)t / SLIDE_MS;
    return (int)(h * k * k);
}

static int trans_dir, glide_on;
static int frame_ms = 20;              /* while something moves; 33 when the V1 cannot */
static int animating(void)
{
    return screen_on && (come_in(menu_at, 100) || come_in(toast_at, 100) || (flip_at && now_cache - flip_at < SLIDE_MS && now_cache >= flip_at) || marq_moving || slide_from || trans_dir || glide_on || (quick_on && mode == MODE_NOW && panel_offset(quick_at, QUICK_H)) ||
                         (plug_on && !usbi_on && panel_offset(plug_at, PLUG_H)));
}

int ui_wait_ms(long now_ms)
{
    int w = 200;
    if (skip_pending) {
        long d = skip_at - now_ms;
        w = d < 5 ? 5 : (int)d;
    }
    if (animating() && w > frame_ms)
        w = frame_ms;
    if (spec_active() && w > spec_period())
        w = spec_period();
    if (screen_on && marq_wake) {
        long d = marq_wake - now_ms;
        if (d < w)
            w = d < 5 ? 5 : (int)d;
    }
    if ((screen_on && mode == MODE_WIFI) || wifi_bg_active()) {
        int tw = wifi_wait_ms();
        if (tw < w)
            w = tw;
    }
    if ((screen_on || profui_singing()) && profui_on() && w > profui_wait_ms())
        w = profui_wait_ms();
    if (profui_on() && w > 250)
        w = 250;                             /* the radio, with the screen off */
    if (screen_on && mode == MODE_SYSINFO && w > 1000)
        w = 1000;
    if (hex_f && w > 2)
        w = 2;
    if (airui_on() && w > AIRUI_WAIT_MS)
        w = AIRUI_WAIT_MS;
    if (stor_view == SV_JOB && w > 5)
        w = 5;
    if (tagui_on() && w > tagui_wait_ms())
        w = tagui_wait_ms();
    if (screen_on && mode == MODE_SIGGEN && ui_siggen_running()) {
        if (w > 250)
            w = 250;
    }
    if (ab_b >= 0 && engine_state() == ENG_PLAYING) {
        long long d = ab_b - (long long)engine_elapsed_ms();
        if (d < w)
            w = d < 5 ? 5 : (int)d;
    }
    return w;
}

/* Tag Watch, behind the music and with the screen off. An alert lights the
 * screen and comes up over Home, a list of tools or Now Playing; anywhere else
 * it waits until you are done there. */
static void tags_tick(long now_ms)
{
    int bt = profui_on() || hp.state != HP_OFF || mode == MODE_BTHP ||
             (bt_inited && bt_dac.state != BTD_OFF && bt_dac.state != BTD_FAILED);
    int r = tagui_tick(now_ms, !bt && !powering_off);
    if ((r & TAGUI_CHANGED) && screen_on && (mode == MODE_TAGS || mode == MODE_GROUP))
        dirty = 1;
    if (r & TAGUI_ALERT)
        tag_alert = 1;
    if (!tagui_on())
        tag_alert = 0;
    if (!tag_alert || powering_off || menu_on || quick_on || plug_on || usbi_on)
        return;
    if (mode != MODE_HOME && mode != MODE_GROUP && mode != MODE_NOW && mode != MODE_TAGS)
        return;
    tag_alert = 0;
    if (mode != MODE_TAGS)
        tag_back = mode;
    mode = MODE_TAGS;
    if (!screen_on) {
        screen_on = 1;
        backlight_set(1);
    }
    last_key_ms = now_ms;                    /* the screen timeout counts from here */
    dirty = 1;
}

static void trail_add(const vis_meter_t *m);

void ui_tick(long now_ms)
{
    now_cache = now_ms;
    if (stor_view == SV_JOB) {
        static long stor_draw_at;
        if (mode != MODE_STORAGE) stor_work_cancel();
        else {
            stor_work_tick();
            if (screen_on && now_ms - stor_draw_at >= 200) {
                stor_draw_at = now_ms;
                dirty = 1;
            }
        }
    }
    if (mode == MODE_STORAGE && !stor_loaded) stor_reload();
    else if (mode != MODE_STORAGE && stor_loaded) {
        free(stor_ents);
        stor_ents = NULL;
        stor_capacity = stor_n = stor_loaded = 0;
    }
    static int was_playing = -1;
    int playing = engine_state() == ENG_PLAYING;
    if (playing != was_playing) {
        index_set_playing(playing);
        was_playing = playing;
    }
    view_record();
    if ((scroll_changed || view_changed) && now_ms >= scroll_save_at)
        navigation_save();
    static int undo_shown;
    if (undo_ready() != undo_shown) {         /* the hint goes in time, also when paused */
        undo_shown = !undo_shown;
        dirty = 1;
    }
    if (screen_on && mode == MODE_SIGGEN && ui_siggen_running()) {
        if (now_ms - sig_last_draw_ms >= 250) {
            sig_last_draw_ms = now_ms;
            dirty = 1;
        }
    }
    duck_poll(now_ms);
    if (profui_on()) {                       /* also with the screen off */
        if (mode != MODE_PROF)
            profui_close();
        else if (profui_tick(now_ms) && screen_on)
            dirty = 1;
    }
    if (screen_on && mode == MODE_SYSINFO)
        sysinfo_tick(now_ms);
    if (txt && mode != MODE_HEX)
        txt_close();
    if (hex_f && mode != MODE_HEX)
        hex_stop();
    if (hex_tick() && screen_on)
        dirty = 1;
    tags_tick(now_ms);
    if (((screen_on && mode == MODE_WIFI) || wifi_bg_active()) && wifi_tick(now_ms)) {
        if (screen_on && (mode == MODE_WIFI || mode == MODE_GROUP || mode == MODE_HOME))
            dirty = 1;
    }
    if (vault_tick(now_ms) && (mode == MODE_VAULT || mode == MODE_PASSKEY))
        dirty = 1;
    int asks = passkey_tick(now_ms, mode == MODE_PASSKEY);
    if (asks == 2 && !powering_off)
        passkey_up(now_ms);
    else if (asks && mode == MODE_PASSKEY)
        dirty = 1;
    const char *pk_news = passkey_say();
    if (pk_news)
        hp_toast(pk_news);
    if (snoopui_tick(sys_root(), now_ms, screen_on && mode == MODE_SNOOP) && screen_on)
        dirty = 1;
    if (snoopui_dark(now_ms) && screen_on && mode == MODE_SNOOP) {
        screen_on = 0;                       /* whoever comes to the computer sees a dark V1 */
        backlight_set(0);
    }
    if (deckui_tick(now_ms, mode == MODE_SCRIPTS || mode == MODE_RECOVER))
        dirty = 1;
    const char *deck_news = deckui_say();
    if (deck_news)
        hp_toast(deck_news);
    netaddr_tick(now_ms);
    if (mode == MODE_LAB && labui_tick(now_ms) == 2)
        lab_run();
    if (airui_on() && mode != MODE_AIR) {        /* the page was left, however */
        airui_close();
        jack_give();
    } else if (airui_on()) {
        static int vol_was;
        if (vol_was != engine_volume())          /* no song plays that would do it */
            (void)audio_set_volume(vol_was = engine_volume(), VOL_MAX, 0, engine_balance());
        if (airui_tick(now_ms) && screen_on)
            dirty = 1;
    }
    if (screen_on && mode == MODE_VAULT && !vault_qr) {
        int64_t sec = vault_now_sec();
        if (sec != vault_drawn_sec) {
            vault_drawn_sec = sec;
            dirty = 1;
        }
    }
    if (mode != MODE_QUEUE)
        q_edit = 0;
    if (q_dirty && !q_edit)
        q_save();
    if (pl_dirty && !pl_save_at)
        pl_save_at = now_ms + PL_SAVE_MS;
    if (pl_dirty && now_ms >= pl_save_at)
        pl_save();
    if (index_poll()) {
        index_refresh();
        forget_deleted();
    }
    if (opt_view == VIEW_COVER && mode == MODE_NOW && screen_on)
        cover_sync();
    if (cover_poll())
        dirty = 1;
    if (cov_wait && !cover_busy()) {
        cov_wait = 0;
        dirty = 1;
    }
    /* While the first index is built, the lists show how far it got. */
    if (!nart && index_busy() && now_ms - idx_drawn_at >= 1000 &&
        (mode == MODE_HOME || mode == MODE_GROUP || mode == MODE_ARTISTS || mode == MODE_ALBUMS ||
         mode == MODE_GENRES)) {
        idx_drawn_at = now_ms;
        dirty = 1;
    }
    int tmo = timeout_ms[opt_timeout];
    /* A question from a site is not to be answered in the dark; and it takes a while on the computer. */
    if (mode == MODE_PASSKEY && tmo && tmo < 120000)
        tmo = 120000;
    if (screen_on && tmo && now_ms - last_key_ms >= tmo && !(mode == MODE_PROF && profui_keeps_light()) && !passkey_asked()) {
        screen_on = 0;
        quick_on = 0;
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
    if (seek_until_ms && now_ms >= seek_until_ms) {
        seek_until_ms = 0;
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
    if (sleep_until) {
        long rem = sleep_until - now_ms;
        if (rem > 0 && rem <= SLEEP_FADE_MS && engine_state() == ENG_PLAYING) {
            if (!sleep_fade_active) {
                sleep_base_vol = engine_volume();
                sleep_fade_active = 1;
            }
            int target = (int)(((long long)sleep_base_vol * rem) / SLEEP_FADE_MS);
            if (target < 0) target = 0;
            if (target != engine_volume()) {
                engine_set_volume(target);
                dirty = 1;
            }
        } else if (now_ms >= sleep_until) {
            sleep_until = 0;
            sleep_mode_val = 0;
            opt_sleep = 0;
            if (engine_state() == ENG_PLAYING) {
                engine_toggle_pause();
                save_position();
            }
            if (usbdac_active())
                usbdac_stop();
            sleep_cancel_fade_restore();
            screen_on = 0;
            backlight_set(0);
            if (opt_sleepoff && usb_state == USB_OFF)
                sleep_ended = now_ms;
            dirty = 1;
        }
    }
    if (bt_inited && btdac_tick(&bt_dac, now_ms) && mode == MODE_BTDAC)
        dirty = 1;
    usbdac_tick_ui(now_ms);
    if (roomui_tick(now_ms, engine_state() == ENG_PLAYING) && (mode == MODE_THROW || mode == MODE_WAKE || mode == MODE_GROUP))
        dirty = 1;
    const char *news = roomui_say();
    if (news && mode != MODE_THROW)
        hp_toast(news);
    hp_tick(now_ms);
    if (mode == MODE_SERIAL) {
        serial_ensure_init();
        v1_serial_poll(&ser_con);
    }
    usb_tick(now_ms);
    autooff_tick(now_ms);
    playidle_tick(now_ms);
    sleepoff_tick(now_ms);
    if (ab_b >= 0 && engine_state() == ENG_PLAYING &&
        engine_elapsed_ms() >= (unsigned long long)ab_b)
        engine_seek((unsigned long long)ab_a);
    if (cue_playing)
        cue_sync_live();
    vis_look(screen_on && (mode == MODE_HOME || (mode == MODE_NOW && (opt_view == VIEW_SPECTRUM || opt_view == VIEW_WAVE))));
    /* Heard elsewhere than in Now Playing, or with the screen off. */
    if (cur_path[0] && engine_state() == ENG_PLAYING && now_ms - spec_at >= 1000) {
        vis_meter_t m;
        vis_meters(&m);
        trail_add(&m);
        spec_at = now_ms;
    }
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
    if (!batt_override && now_ms >= plug_poll_ms) {
        /* Check less often with the screen off. A charging change still
         * refreshes the percentage immediately. */
        plug_poll_ms = now_ms + (screen_on ? PLUG_POLL_MS : 5000);
        char st[32] = "";
        int st_ok = 0;
        FILE *f = fopen("/sys/class/power_supply/battery/status", "r");
        if (f) {
            st_ok = fgets(st, sizeof st, f) != NULL;
            fclose(f);
        }
        int chg = strncmp(st, "Charging", 8) == 0 || strncmp(st, "Full", 4) == 0;
        if (chg != batt_charging || now_ms >= batt_next_ms) {
            batt_next_ms = now_ms + (batt_pct >= 0 && batt_pct <= 20 ? 15000 :
                                     screen_on ? BATT_POLL_MS : 60000);
            int pct = -1;
            f = fopen("/sys/class/power_supply/battery/capacity", "r");
            if (f) {
                if (fscanf(f, "%d", &pct) != 1)
                    pct = -1;
                fclose(f);
            }
            if (pct != batt_pct || chg != batt_charging) {
                batt_pct = pct;
                batt_charging = chg;
                dirty = 1;
            }
        }
        if (st_ok)
            plug_note(chg, now_ms);
    }
    power_tick(now_ms);
    plug_tick(now_ms);
    if (usbi_inited && now_ms >= usbi_poll_ms) {
        usbi_poll_ms = now_ms + (screen_on ? USBI_POLL_MS : 2 * USBI_POLL_MS);
        (void)ui_usb_inspect_poll();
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
    if (animating() && now_cache - drawn_at >= frame_ms)
        return 1;
    if (spec_active() && now_cache - drawn_at >= spec_period())
        return 1;
    if (marq_wake && now_cache >= marq_wake)
        return 1;
    if ((long)(time(NULL) / 60) != drawn_min)
        return 1;   /* the clock */
    if (!cur_path[0])
        return 0;
    if (mode == MODE_NOW && opt_view == VIEW_LYRICS) {
        lyr_sync();
        if (lyr_line(engine_elapsed_ms(), engine_length_ms()) != drawn_lyr)
            return 1;
    }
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

/* Optical vertical centering: aligns the font's visible cap height cleanly
 * inside [box_y, box_y + box_h), eliminating upward/downward ascent drift. */
int text_mid(const font_t *f, int x, int box_y, int box_h, const char *s, uint32_t c,
                    int max_w)
{
    return gfx_text(f, x, ui_center_base(f, box_y, box_h), s, c, max_w);
}

static void text_mid_center(const font_t *f, int x, int w, int box_y, int box_h, const char *s,
                            uint32_t c)
{
    int tw = gfx_text_width(f, s);
    if (tw > w)
        tw = w;
    gfx_text(f, x + (w - tw) / 2, ui_center_base(f, box_y, box_h), s, c, w);
}

int text_mid_right(const font_t *f, int right, int box_y, int box_h, const char *s,
                          uint32_t c)
{
    int x = right - gfx_text_width(f, s);
    gfx_text(f, x, ui_center_base(f, box_y, box_h), s, c, 0);
    return x;
}

static void wake_at(long t)
{
    if (!marq_wake || t < marq_wake)
        marq_wake = t;
}

/* Text in a box `w` wide, optically centered in [box_y, box_y + box_h).
 * Scrolls smoothly when wider than w. */
static void marquee_mid(int slot, const font_t *f, int x, int box_y, int box_h, const char *s,
                        uint32_t c, int w)
{
    int by = ui_center_base(f, box_y, box_h);
    int tw = gfx_text_width(f, s);
    if (gfx_text_ink(f, s) <= w || w <= 0) {
        gfx_text(f, x, by, s, c, 0);
        return;
    }
    if (strcmp(marq[slot].key, s) != 0) {
        snprintf(marq[slot].key, sizeof marq[slot].key, "%s", s);
        marq[slot].since = now_cache;
    }
    int cycle = tw + MARQ_GAP;
    long run = (long)cycle * 1000 / MARQ_PX_S;
    long t = now_cache - marq[slot].since;
    if (t < MARQ_WAIT_MS || t >= MARQ_LOOPS * (MARQ_WAIT_MS + run)) {
        gfx_text(f, x, by, s, c, w);
        if (t < MARQ_WAIT_MS)
            wake_at(marq[slot].since + MARQ_WAIT_MS);
        return;
    }
    long in = t % (MARQ_WAIT_MS + run);
    int off = 0;
    if (in < MARQ_WAIT_MS)
        wake_at(now_cache - in + MARQ_WAIT_MS);
    else {
        off = (int)((in - MARQ_WAIT_MS) * MARQ_PX_S / 1000);
        marq_moving = 1;
    }
    gfx_text_clip(x, x + w);
    gfx_text(f, x - off, by, s, c, 0);
    gfx_text(f, x - off + cycle, by, s, c, 0);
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

/* Past the track number a file name starts with: "01 Name", "01. Name",
 * "12 - Name". A number that may belong to the title ("99 Luftballons")
 * stays, unless it is the track's place in its folder (`pos`, 0: not known). */
static const char *past_number(const char *s, int pos)
{
    const char *p = s;
    int v = 0;
    while (*p >= '0' && *p <= '9' && p - s < 3)
        v = v * 10 + *p++ - '0';
    if (p == s)
        return s;
    int sure = s[0] == '0' || v == pos;
    const char *q = p + strspn(p, " ._-)");
    if (!strncmp(p, ". ", 2) || !strncmp(p, ") ", 2) || !strncmp(p, " - ", 3))
        sure = 1;
    return q > p && *q && sure ? q : s;
}

/* What a track is called on every list: its title and artist from the tags,
 * else from a name like "01 - Artist - Title". The artist is "" when neither
 * tells. `pos`: its place in the folder, or 0. */
static void song_names(const char *path, int pos, char *title, unsigned ts, char *artist, unsigned as)
{
    const idx_track_t *t = index_find(path);
    char stem[LIB_PATH];
    strip_ext(stem, sizeof stem, base_name(path));
    int tagged = t && strcmp(t->artist, "Unknown artist") != 0;
    /* The index takes the end of the file name when there is no title tag. */
    size_t tl = t ? strlen(t->title) : 0, sl = strlen(stem);
    int own = t && !(tl <= sl && strcmp(stem + sl - tl, t->title) == 0);
    snprintf(artist, as, "%s", tagged ? t->artist : "");
    if (own || (tagged && strcmp(t->title, stem) != 0)) {
        snprintf(title, ts, "%s", t->title);
        return;
    }
    const char *name = past_number(stem, pos);
    if (strncmp(name, " - ", 3) == 0 && name[3])
        name += 3;
    const char *sep = strstr(name, " - ");
    if (sep && sep != name && sep[3]) {
        if (!tagged)
            snprintf(artist, as, "%.*s", (int)(sep - name), name);
        name = sep + 3;
    }
    snprintf(title, ts, "%s", name + strspn(name, " "));
}

static void song_title(const char *path, char *out, unsigned size)
{
    char artist[LIB_PATH];
    if (lib_is_audio(path))
        song_names(path, 0, out, size, artist, sizeof artist);
    else
        strip_ext(out, size, base_name(path));
}

/* The title to show: the tag, else what the file name says. */
static void track_title(char *out, unsigned size)
{
    if (cur_tags.title[0])
        snprintf(out, size, "%s", cur_tags.title);
    else
        song_title(cur_path, out, size);
}

static const char *track_artist(void)
{
    if (cur_tags.artist[0])
        return cur_tags.artist;
    /* No tag: who the lists say it is ("SZA - Special.flac"). */
    static char title[TAG_MAX], who[TAG_MAX];
    who[0] = '\0';
    if (cur_path[0] && !cur_tags.title[0])
        song_names(cur_path, 0, title, sizeof title, who, sizeof who);
    return who[0] ? who : cur_tags.album;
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

/* What a row says of a file: nothing when it is FLAC, as nearly all are. */
static const char *file_codec(const char *name)
{
    const char *c = lib_codec(name);
    return strcmp(c, "FLAC") == 0 ? "" : c;
}

/* Pure-integer geometric helpers: zero floating-point math on X1600E. */
static void outline(int x, int y, int w, int h, uint32_t c)
{
    ui_outline(x, y, w, h, c);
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

/* The spectrum and the meters from what the engine wrote (vis.c): read at
 * most every 60 ms. Bars rise at once and fall SPEC_FALL_DB_S; caps hold
 * SPEC_HOLD_MS. Not playing: bars and meters go to the floor. */
static int spec_level(int db10)
{
    if (db10 <= SPEC_FLOOR_DB10)
        return 0;
    if (db10 >= 0)
        return 100;
    return (db10 - SPEC_FLOOR_DB10) * 100 / -SPEC_FLOOR_DB10;
}

/* The place in the song, of a CUE track when one plays. */
static void np_span(unsigned long long *el, unsigned long long *len)
{
    *len = engine_length_ms();
    *el = engine_elapsed_ms();
    if (cue_playing && cue_loaded && cue_track_idx >= 0 && cue_track_idx < active_cue.ntracks) {
        const cue_track_t *ct = &active_cue.tracks[cue_track_idx];
        unsigned long long cend = ct->end_ms > ct->start_ms ? (unsigned long long)ct->end_ms : *len;
        if (cend > ct->start_ms) {
            *el = *el > ct->start_ms ? *el - ct->start_ms : 0;
            *len = cend - ct->start_ms;
            if (*el > *len)
                *el = *len;
        }
    }
}

/* How loud the song was where it has been heard: the progress bar takes its
 * shape from this. Nothing is read ahead; what was not heard stays flat. */
#define TRAIL_N 72
static struct {
    char path[LIB_PATH];
    int cue, at;                      /* the CUE track; the last slot */
    unsigned long long el;            /* the last place, and when that was */
    long ms, since;
    double sq[TRAIL_N], n[TRAIL_N];   /* sum of squares, frames */
} trail;

static void trail_add(const vis_meter_t *m)
{
    unsigned long long el, len;
    np_span(&el, &len);
    int cue = cue_playing ? cue_track_idx : -1;
    if (cue != trail.cue || strcmp(trail.path, cur_path) != 0) {
        memset(&trail, 0, sizeof trail);
        snprintf(trail.path, sizeof trail.path, "%s", cur_path);
        trail.cue = cue;
        trail.since = now_cache;
    }
    /* Just after a skip the engine still gives the place in the song before. */
    if (!len || engine_state() != ENG_PLAYING || now_cache - trail.since < 400)
        return;
    int at = (int)(el * TRAIL_N / len);
    if (at >= TRAIL_N)
        at = TRAIL_N - 1;
    /* One reading can cover a stretch (the screen was off): it all gets the
     * average. Not after a seek. */
    int from = el >= trail.el && el - trail.el <= (unsigned long long)(now_cache - trail.ms) + 1500 ? trail.at : at;
    if (from > at || from < 0)
        from = at;
    for (int i = from; i <= at && m->frames; i++) {
        trail.sq[i] += (double)(m->sumsq[0] + m->sumsq[1]) / 2 / (at - from + 1);
        trail.n[i] += (double)m->frames / (at - from + 1);
    }
    trail.at = at;
    trail.el = el;
    trail.ms = now_cache;
}

/* Slot i in pixels, 3 to 15; 0 when it was not heard. */
static int trail_h(int i)
{
    if (trail.n[i] < 1)
        return 0;
    int db = vis_db10(trail.sq[i] / trail.n[i] / (32768.0 * 32768.0));   /* tenths */
    int h = 3 + (db + 360) * 12 / 280;                                    /* -36 to -8 dB */
    return h < 3 ? 3 : h > 15 ? 15 : h;
}

int ui_now_trail(int i)
{
    return i >= 0 && i < TRAIL_N ? trail_h(i) : -1;
}

static void spec_step(void)
{
    if (spec_at && now_cache - spec_at < spec_period() && now_cache >= spec_at)
        return;
    long dt = spec_at && now_cache > spec_at ? now_cache - spec_at : 0;
    spec_at = now_cache;
    vis_meter_t m;
    vis_meters(&m);                       /* always read, so it starts afresh */
    trail_add(&m);
    if (engine_state() != ENG_PLAYING) {
        for (int b = 0; b < SPEC_BANDS; b++)
            spec_cur[b] = spec_peak[b] = 0;
        for (int c = 0; c < 2; c++) {
            met_rms[c] = met_hold[c] = -1000;
            met_over_until[c] = 0;
        }
        return;
    }

    if (mode == MODE_HOME || (mode == MODE_NOW && opt_view == VIEW_SPECTRUM)) {
        int db[SPEC_BANDS];
        unsigned rate;
        if (vis_snapshot(spec_buf, &rate) >= VIS_N / 4 && rate) {
            vis_spectrum(spec_buf, rate, db);
        } else {
            for (int b = 0; b < SPEC_BANDS; b++)
                db[b] = VIS_DB_NONE;
        }
        int fall = dt ? (int)(dt * SPEC_FALL_DB_S * 100 / (-SPEC_FLOOR_DB10 / 10) / 1000) : 100;
        if (dt && fall < 1)
            fall = 1;
        for (int b = 0; b < SPEC_BANDS; b++) {
            int t = spec_level(db[b]);
            spec_cur[b] = t >= spec_cur[b] ? t : spec_cur[b] - fall < t ? t : spec_cur[b] - fall;
            if (spec_cur[b] >= spec_peak[b]) {
                spec_peak[b] = spec_cur[b];
                spec_peak_at[b] = now_cache;
            } else if (now_cache - spec_peak_at[b] > SPEC_HOLD_MS) {
                spec_peak[b] -= (fall + 1) / 2;
                if (spec_peak[b] < spec_cur[b])
                    spec_peak[b] = spec_cur[b];
            }
        }
    }

    int mfall = dt ? (int)(dt * MET_FALL_DB_S / 100) : 1000;   /* tenths of dB */
    for (int c = 0; c < 2; c++) {
        int rms = -1000, pk = -1000;
        if (m.frames) {
            double ms = (double)m.sumsq[c] / m.frames / (32768.0 * 32768.0);
            double p = m.peak[c] / 32768.0;
            rms = vis_db10(ms);
            pk = vis_db10(p * p);
        }
        if (rms < -1000)
            rms = -1000;
        if (pk < -1000)
            pk = -1000;
        met_rms[c] = rms >= met_rms[c] ? rms : met_rms[c] - mfall < rms ? rms : met_rms[c] - mfall;
        if (pk >= met_hold[c]) {
            met_hold[c] = pk;
            met_hold_at[c] = now_cache;
        } else if (now_cache - met_hold_at[c] > MET_HOLD_MS) {
            met_hold[c] -= mfall;
            if (met_hold[c] < pk)
                met_hold[c] = pk;
        }
        if (m.over[c])
            met_over_until[c] = now_cache + MET_HOLD_MS;
    }
}

int ui_spec_level(int band)
{
    return band >= 0 && band < SPEC_BANDS ? spec_cur[band] : -1;
}

int ui_meter_db10(int ch, int peak)
{
    return peak ? met_hold[ch & 1] : met_rms[ch & 1];
}

int ui_meter_over(int ch)
{
    return met_over_until[ch & 1] > now_cache;
}

/* Battery: outline and fill; red only when low. A red bolt beside it while charging. */
static void battery_c(int x, int y, uint32_t ink, uint32_t soft, uint32_t mark)
{
    if (batt_pct < 0)
        return;
    if (batt_charging) {
        int bx = x - 8;
        gfx_rect(bx + 3, y,     2, 2, mark);
        gfx_rect(bx + 2, y + 2, 2, 2, mark);
        gfx_rect(bx + 1, y + 4, 5, 1, mark);
        gfx_rect(bx + 3, y + 5, 2, 2, mark);
        gfx_rect(bx + 2, y + 7, 2, 2, mark);
    }
    int low = !batt_charging && batt_pct <= 15;
    uint32_t frame_c = low ? mark : soft;
    outline(x, y, 18, 9, frame_c);
    gfx_rect(x + 18, y + 3, 2, 3, frame_c);
    int fw = batt_pct * 14 / 100;
    if (fw < 1)
        fw = 1;
    uint32_t fill_c = low ? mark : ink;
    gfx_rect(x + 2, y + 2, fw, 5, fill_c);
}

/* ---- the parts every screen shares: one-line row, info bar, scroll bar,
 * help bar ---- */

/* A one-line row, ROW1_H high: the label left, its value right. `live`: Play
 * (or Next / Prev) does something with it. */
void draw_row1(int y, int sel, const char *label, const char *val, int live)
{
    if (sel)
        ui_focus_bar(0, y, SCREEN_W, ROW1_H - 1);
    else
        gfx_rect(12, y + ROW1_H - 1, SCREEN_W - 24, 1, C_HAIR);
    int rx = 228;
    int room = rx - 12 - gfx_text_width(&font_g11, label) - 12;
    if (room < 70)
        room = 70;                            /* a long label gives way to its value */
    int vw = gfx_text_width(&font_g9, val);
    if (vw > room)
        vw = room;
    text_mid(&font_g9, rx - vw, y, ROW1_H - 1, val,
             sel ? (live ? C_ON : C_ON_SOFT) : live ? C_MUTED : C_DIM, room);
    text_mid(&font_g11, 12, y, ROW1_H - 1, label,
             sel ? C_ON : live ? C_SOFT : C_MUTED, rx - vw - 10 - 12);
}

/* A two-line row, ROW_H high, for the tools: draw_list has its own, with a
 * number or a folder mark in front. */
void draw_switch(int x1, int y, int h, int on, int sel)
{
    const int w = SWITCH_W, sh = 13, x = x1 - w, sy = y + (h - sh) / 2, way = w - 13;
    const uint32_t line = on ? C_GOLD : sel ? C_ON_DIM : C_DIM;      /* C_BORDER drowns in the dark styles */
    long t = now_cache - flip_at;
    int k = on ? way : 0;
    if (motion && sel && flip_at && t >= 0 && t < SLIDE_MS)      /* the knob on its way over */
        k = on ? (int)(way * t / SLIDE_MS) : way - (int)(way * t / SLIDE_MS);
    if (on)
        gfx_rect(x, sy, w, sh, C_GOLD);
    else
        ui_outline(x, sy, w, sh, line);
    gfx_rect(x + 3 + k, sy + 3, 7, 7, on ? C_INK_DARK : line);
}

void draw_row_switch(int y, int sel, const char *label, int on)
{
    if (sel)
        ui_focus_bar(0, y, SCREEN_W, ROW1_H - 1);
    else
        gfx_rect(12, y + ROW1_H - 1, SCREEN_W - 24, 1, C_HAIR);
    text_mid(&font_g11, 12, y, ROW1_H - 1, label, sel ? C_ON : C_SOFT, 180);
    draw_switch(228, y, ROW1_H - 1, on, sel);
}

void draw_row2(int y, int sel, const char *l1, const char *l2, uint32_t c2,
                      const char *right, uint32_t rc)
{
    if (sel) {
        ui_focus_bar(0, y, SCREEN_W, ROW_H - 1);
        c2 = C_ON_SOFT;
        rc = rc == C_GOLD ? C_ON_ACC : C_ON_SOFT;
    } else {
        gfx_rect(12, y + ROW_H - 1, SCREEN_W - 24, 1, C_HAIR);
    }
    int ty = l2[0] ? y + ROW_1 : y, th = l2[0] ? 17 : ROW_H;     /* alone: in the middle */
    int rx = text_mid_right(&font_g7, 228, ty, th, right, rc);
    text_mid(&font_g11, 12, ty, th, l1, sel ? C_ON : C_SOFT, rx - 22);
    text_mid(&font_g9, 12, y + ROW_2, 14, l2, c2, 216);
}

/* A state for the info bar, in capitals as everything there is. */
static const char *caps(const char *s)
{
    static char b[40];
    unsigned i = 0;
    for (; s[i] && i + 1 < sizeof b; i++)
        b[i] = s[i] >= 'a' && s[i] <= 'z' ? (char)(s[i] - 32) : s[i];
    b[i] = '\0';
    return b;
}

/* The line under the title, one look on every screen: what the page holds in
 * grey capitals, where the cursor is in a darker grey, red only for what is on
 * or wrong. */
static void info_line(const char *left, uint32_t lc, const char *right, uint32_t rc)
{
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_BG);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);
    int rx = 228;
    if (right && right[0])
        rx = text_mid_right(&font_g7, 228, HDR_H, BAR_H - 1, right, rc == C_GOLD ? C_GOLD : C_MUTED);
    text_mid(&font_g7, 12, HDR_H, BAR_H - 1, left, lc == C_GOLD ? C_GOLD : C_MUTED, rx - 22);
}

void draw_info(const char *left, uint32_t lc, const char *right, uint32_t rc)
{
    char b[96];
    unsigned i = 0;
    for (; left[i] && i + 1 < sizeof b; i++)
        b[i] = left[i] >= 'a' && left[i] <= 'z' ? (char)(left[i] - 32) : left[i];
    b[i] = '\0';
    info_line(b, lc, right, rc);
}

/* The same over a name (a network, a file), which keeps its own letters. */
void draw_info_name(const char *name, const char *right, uint32_t rc)
{
    info_line(name, C_DIM, right, rc);
}

void draw_scroll(int y, int h, int top_row, int vis, int n)
{
    if (n <= vis)
        return;
    int th = h * vis / n;
    if (th < 12)
        th = 12;
    gfx_rect(SCREEN_W - 6, y, 6, h, C_BG);
    gfx_rect(SCREEN_W - 3, y + 2, 2, h - 4, C_HAIR);
    gfx_rect(SCREEN_W - 3, y + (h - th) * top_row / (n - vis), 2, th, C_ACCENT);
}

/* The help bar: what the keys do here, and on the right what Back does. */
static void volume_text(char *out, unsigned size);

/* The bottom bar: what the keys do here. While the volume changes it is that,
 * on every screen; a message (draw_toast) stands here too. */
static void draw_help2(const char *left, uint32_t lc, const char *right, uint32_t rc)
{
    char vol[32];
    if (vol_shown) {
        volume_text(vol, sizeof vol);
        left = "";
        right = vol + 4;               /* without the word: the picture says it */
        rc = C_FG;
    }
    gfx_rect(0, HELP_Y, SCREEN_W, HELP_H, C_WELL);
    gfx_rect(0, HELP_Y, SCREEN_W, 1, C_HAIR);
    int rx = text_mid_right(&font_g7, 228, HELP_Y + 1, HELP_H - 1, right, rc);
    text_mid(&font_g7, 12, HELP_Y + 1, HELP_H - 1, left, lc, rx - 22);
    if (vol_shown) {
        /* A wedge of steps, the one it is at in red; beyond the limit there are none. */
        icon_draw("speaker", 12, HELP_Y + 8, 1, C_FG);
        for (int i = 1; i <= vol_cap(); i++) {
            int h = 3 + i * 13 / VOL_MAX, v = engine_volume();
            gfx_rect(30 + i * 7, HELP_Y + 21 - h, 5, h, i == v ? C_ACCENT : i < v ? C_FG : C_TRACK);
        }
    }
}

void draw_help(const char *hint)
{
    draw_help2(hint, C_MUTED, "BACK", C_FG);
}

void draw_help_back(const char *hint, const char *back)
{
    draw_help2(hint, C_MUTED, back, C_FG);
}

/* ---- the parts of the tool screens: a card, facts, tabs, a small heading,
 * a bar, and what an empty screen says ---- */

/* The one card: a sunken box from margin to margin. What is going on in it is
 * said in words, never by another border. */
void draw_card(int y, int h)
{
    gfx_rect(12, y, SCREEN_W - 24, h, C_WELL);
    ui_outline(12, y, SCREEN_W - 24, h, C_HAIR);
}

/* One fact between x0 and x1: its name, quiet, and its value at the right. */
static void fact_at(int x0, int x1, int y, int h, const char *label, const char *val, uint32_t c)
{
    int room = x1 - x0 - gfx_text_width(&font_g9, label) - 12;
    int vw = gfx_text_width(&font_g9, val);
    if (vw > room)
        vw = room;
    text_mid(&font_g9, x0, y, h, label, C_MUTED, 0);
    text_mid(&font_g9, x1 - vw, y, h, val, c, room);
}

/* A fact on the ground, FACT_H high with a line under it, and one in a card. */
void draw_fact(int y, const char *label, const char *val, uint32_t c)
{
    fact_at(12, 228, y, FACT_H - 1, label, val, c);
    gfx_rect(12, y + FACT_H - 1, SCREEN_W - 24, 1, C_HAIR);
}

/* A small heading over a block of facts, HEAD_H high. */
/* The letters to pick from: a band, REEL_H high, with the one Play adds larger
 * in the middle (at 0) and three on each side. */
void draw_reel(int y)
{
    gfx_rect(0, y, SCREEN_W, REEL_H, C_WELL);
    gfx_rect(0, y, SCREEN_W, 1, C_HAIR);
    gfx_rect(0, y + REEL_H - 1, SCREEN_W, 1, C_HAIR);
}

void draw_reel_key(int y, int at, const char *label)
{
    int x = SCREEN_W / 2 - 15 + at * 30, word = label[0] && label[1];
    if (at == 0)
        gfx_rect(x, y - 3, 30, REEL_H + 6, C_BLUE);
    text_mid_center(word ? (at ? &font_g7 : &font_g9) : &font_g11, x, 30, y, REEL_H, label,
                    at == 0 ? C_ON_BLUE : at == -1 || at == 1 ? C_MUTED : C_DIM);
}

/* What is typed so far, in a card at the top; its end shows when it is long. */
void draw_typed(const char *s, const char *hint)
{
    int x = 22;
    draw_card(PART_TOP + 6, 32);
    while (*s && gfx_text_width(&font_g11, s) > 184)
        do s++; while ((*s & 0xC0) == 0x80);
    if (*s)
        x = text_mid(&font_g11, 22, PART_TOP + 6, 32, s, C_FG, 0) + 3;
    else
        text_mid(&font_g9, 28, PART_TOP + 6, 32, hint, C_DIM, 188);
    gfx_rect(x, PART_TOP + 14, 2, 16, C_ACCENT);
}

void draw_head(int y, const char *s)
{
    text_mid(&font_g7, 12, y + 2, HEAD_H - 2, s, C_MUTED, 216);
}

/* The info bar as tabs: the open one in ink over the accent line. */
static void draw_tabs(const char *const *names, int n, int sel)
{
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_BG);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);
    int sum = 0;
    for (int i = 0; i < n; i++)
        sum += gfx_text_width(&font_g7, names[i]);
    int gap = n > 1 ? (216 - sum) / (n - 1) : 0;
    if (gap > 26)
        gap = 26;
    for (int i = 0, x = 12; i < n; i++) {
        int w = gfx_text_width(&font_g7, names[i]);
        text_mid(&font_g7, x, HDR_H, BAR_H - 2, names[i], i == sel ? C_FG : C_DIM, 0);
        if (i == sel)
            gfx_rect(x, LIST_Y - 3, w, 3, C_ACCENT);
        x += w + gap;
    }
}

/* How much of a whole is used. */
static void draw_share(int x, int y, int w, unsigned long long used, unsigned long long total)
{
    gfx_rect(x, y, w, 4, C_TRACK);
    if (total) {
        unsigned long long f = used >= total ? (unsigned long long)w : used * (unsigned)w / total;
        gfx_rect(x, y, (int)f, 4, C_BLUE);
    }
}

/* An empty screen: what is missing, and what to do about it. */
void draw_state(int y, int end, const char *icon, uint32_t ic, const char *what, const char *hint)
{
    int k = 4, ih = icon && end - y >= 116 ? ICON_PX * k + 12 : 0;
    char l1[96] = "";
    const char *l2 = "";
    if (hint) {                          /* a long one goes on in a second line */
        snprintf(l1, sizeof l1, "%.*s", gfx_text_fit(&font_g9, hint, 216), hint);
        l2 = hint + strlen(l1);
        while (*l2 == ' ')
            l2++;
    }
    int h = ih + 20 + (l1[0] ? 18 : 0) + (l2[0] ? 16 : 0);
    y += (end - y - h) / 2;
    if (ih)
        icon_draw(icon, (SCREEN_W - ICON_PX * k) / 2, y, k, ic);
    text_mid_center(&font_g11, 12, 216, y + ih, 20, what, C_FG);
    if (l1[0])
        text_mid_center(&font_g9, 12, 216, y + ih + 21, 16, l1, C_MUTED);
    if (l2[0])
        text_mid_center(&font_g9, 12, 216, y + ih + 37, 16, l2, C_MUTED);
}

static const char *item_icon(int it, const char **about);

/* The screen's own picture, as on the page it was opened from. */
static const char *mode_icon(void)
{
    static const struct { mode_t_ m; int item; } of[] = {
        {MODE_BROWSE, 1}, {MODE_ARTISTS, 2}, {MODE_ALBUMS, 3}, {MODE_TRACKS, 3}, {MODE_SEARCH, 4},
        {MODE_RECENT, 5}, {MODE_TOP, 6}, {MODE_FAVS, 8}, {MODE_QUEUE, 42}, {MODE_DAC, 11}, {MODE_USB, 12},
        {MODE_GENRES, 14}, {MODE_PLAYLISTS, 15}, {MODE_PLTRACKS, 15}, {MODE_MODEM, 16}, {MODE_IR, 17},
        {MODE_SIGGEN, 18}, {MODE_VAULT, 19}, {MODE_NETDIAG, 21}, {MODE_ISO, 22}, {MODE_SERIAL, 24},
        {MODE_BTDAC, 30}, {MODE_DUCKY, 31}, {MODE_BTHP, 34}, {MODE_TAGS, 37}, {MODE_WIFI, 38},
        {MODE_PROF, 41}, {MODE_THROW, 43}, {MODE_WAKE, 44}, {MODE_SCRIPTS, 45}, {MODE_RECOVER, 46}, {MODE_PASSKEY, 47}, {MODE_LAB, 49}, {MODE_AIR, 50}, {MODE_SNOOP, 56}, {MODE_SETTINGS, 36}, {MODE_STORAGE, 1}};
    const char *about;
    for (unsigned i = 0; i < sizeof of / sizeof of[0]; i++)
        if (of[i].m == mode)
            return item_icon(of[i].item, &about);
    return item_icon(32, &about);
}

void draw_none(int y, const char *what, const char *hint)
{
    draw_state(y, HELP_Y - (mini_on() ? MINI_H : 0), mode_icon(), C_BORDER, what, hint);
}

/* Where the rows of a list end: over the mini bar, or the help bar. */
static int list_bottom(void)
{
    return HELP_Y - (mini_on() ? MINI_H : 0);
}

/* The title block, as wide as the title, with the clock or volume at the right. */
/* The clock and the battery: on every screen on the same pixels. */
static void draw_clock(uint32_t c, uint32_t ink, uint32_t frame, uint32_t mark)
{
    char t[8];
    clock_text(t, sizeof t);
    text_mid_right(&font_g9, batt_pct < 0 ? 228 : batt_charging ? 194 : 202, 0, HDR_H - 1, t, c);
    battery_c(208, (HDR_H - 1 - 9) / 2, ink, frame, mark);
}

void draw_header(const char *title)
{
    int tw = gfx_text_width(&font_g11, title);
    int rw = tw + 24;
    if (rw > 156)
        rw = 156;
    ui_header_reload(SCREEN_W, HDR_H, rw);
    text_mid(&font_g11, 12, 0, HDR_H - 1, title, C_INK_DARK, rw - 24);
    draw_clock(C_MUTED, C_FG, C_MUTED, C_GOLD);
}

/* The tracks under a folder, from the index; 0 when it does not know. The
 * rows on screen are kept, as a marquee draws them many times a second. */
static int folder_tracks(const char *name)
{
    static struct { char path[LIB_PATH]; int n; } seen[8];
    static const idx_track_t *seen_t;
    static int seen_n, at;
    const idx_t *idx = index_get();
    char path[LIB_PATH];
    if (!idx || !idx->t || !idx->n || lib_join(path, sizeof path, dir, name) != 0)
        return 0;
    if (seen_t != idx->t || seen_n != idx->n) {
        memset(seen, 0, sizeof seen);
        seen_t = idx->t;
        seen_n = idx->n;
    }
    for (int i = 0; i < 8; i++)
        if (strcmp(seen[i].path, path) == 0)
            return seen[i].n;
    size_t len = strlen(path);
    int n = 0;
    for (int i = 0; i < idx->n; i++)
        n += strncmp(idx->t[i].path, path, len) == 0 && idx->t[i].path[len] == '/';
    snprintf(seen[at].path, sizeof seen[at].path, "%s", path);
    seen[at].n = n;
    at = (at + 1) % 8;
    return n;
}

/* A folder's row: its name over what is in it. */
static void folder_text(const char *name, char *l1, unsigned s1, char *l2, unsigned s2)
{
    int n = folder_tracks(name);
    snprintf(l1, s1, "%s", name);
    if (n)
        snprintf(l2, s2, "%d song%s", n, n == 1 ? "" : "s");
    else
        snprintf(l2, s2, "%s", index_get()->n && !index_busy() ? "No music" : "Folder");
}

/* ---- lists: the library and the favourites share one row layout ---- */

typedef struct {
    char l1[LIB_PATH], l2[LIB_PATH];
    const char *right;   /* codec, or NULL for a chevron (folder, artist, album) */
    int is_dir, playing, number;
    const char *icon;    /* a picture at the left; draw_list clears it before each row */
} row_t;

static int is_current(const char *path)
{
    return mini_on() && strcmp(cur_path, path) == 0;
}

/* A track's row on every list but its own folder's: title over artist, or
 * over the folder when nobody is named. */
static void path_row(const char *path, row_t *r)
{
    song_names(path, 0, r->l1, sizeof r->l1, r->l2, sizeof r->l2);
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

static void browse_row(int i, row_t *r)
{
    int nd = 0;
    while (nd < nents && ents[nd].is_dir)
        nd++;
    r->is_dir = ents[i].is_dir;
    int number = i - nd + 1;
    r->number = 0;
    r->right = r->is_dir ? NULL : file_codec(ents[i].name);
    r->playing = 0;
    char path[LIB_PATH];
    if (r->is_dir) {
        folder_text(ents[i].name, r->l1, sizeof r->l1, r->l2, sizeof r->l2);
    } else if (lib_join(path, sizeof path, dir, ents[i].name) == 0 && lib_is_audio(path)) {
        song_names(path, number, r->l1, sizeof r->l1, r->l2, sizeof r->l2);
        r->playing = is_current(path);
    } else {
        strip_ext(r->l1, sizeof r->l1, ents[i].name);
        r->l2[0] = '\0';
    }
}

static void fav_row(int i, row_t *r)
{
    path_row(favs[i], r);
    r->number = 0;
}

/* How many of n parts a level fills, over the 60 dB below full scale. */
static int dac_lit(int level, int n)
{
    int db10 = vis_db10((double)level * level / (32768.0 * 32768.0));
    return db10 <= -600 ? 0 : db10 >= 0 ? n : (600 + db10) * n / 600;
}

static void draw_mini(void)
{
    int y = HELP_Y - MINI_H;
    gfx_rect(0, y, SCREEN_W, MINI_H, C_WELL);
    if (usbdac_active()) {
        usbdac_info_t u;
        usbdac_get_info(&u);
        gfx_rect(0, y, SCREEN_W, 2, C_TRACK);
        gfx_rect(0, y, dac_lit(u.level[0] > u.level[1] ? u.level[0] : u.level[1], SCREEN_W), 2, C_GOLD);
        int cy = y + 2 + (MINI_H - 2) / 2;
        if (u.state == USBDAC_PLAYING)
            icon_play(14, cy, 4, C_GOLD);
        else
            icon_pause(15, cy, 4, C_MUTED);
        char sub[32], vol[16];
        if (u.state == USBDAC_PLAYING) {
            char rb[16];
            dac_rate_text(u.rate, rb, sizeof rb);
            snprintf(sub, sizeof sub, "%s · %u-bit", rb, u.bits ? u.bits : 24u);
        } else {
            snprintf(sub, sizeof sub, u.state == USBDAC_STARTING ? "Starting..." : "Ready");
        }
        volume_text(vol, sizeof vol);
        int tx = text_mid_right(&font_g9, 228, y + 2, MINI_H - 2, vol, C_MUTED);
        text_mid(&font_g9, 28, y + 5, 14, "USB DAC", C_FG, tx - 38);
        text_mid(&font_g7, 28, y + 20, 12, sub, C_DIM, tx - 38);
        return;
    }
    unsigned long long len = engine_length_ms(), el = engine_elapsed_ms();
    gfx_rect(0, y, SCREEN_W, 2, C_TRACK);
    if (len) {
        int fw = (int)(el * SCREEN_W / len);
        if (fw > SCREEN_W)
            fw = SCREEN_W;
        if (fw > 0) {
            gfx_rect(0, y, fw, 2, C_ACCENT);
        }
    }
    int cy = y + 2 + (MINI_H - 2) / 2;
    if (engine_state() == ENG_PLAYING)         /* how it is, as in the lists and on Now Playing */
        icon_play(14, cy, 4, C_FG);
    else
        icon_pause(15, cy, 4, C_FG);
    char t[32];
    mmss(t, sizeof t, el);
    int tx = text_mid_right(&font_g9, 228, y + 2, MINI_H - 2, t, C_MUTED);
    char title[LIB_PATH];
    track_title(title, sizeof title);
    const char *art_s = track_artist();
    if (art_s[0]) {
        marquee_mid(MQ_MINI, &font_g9, 28, y + 5, 14, title, C_FG, tx - 38);
        text_mid(&font_g7, 28, y + 20, 12, art_s, C_DIM, tx - 38);
    } else {
        marquee_mid(MQ_MINI, &font_g9, 28, y + 2, MINI_H - 2, title, C_FG, tx - 38);
    }
}

/* At the right of a long list, in place of the scroll bar: the letters there are, and the
 * one you are at. */
#define RAIL_MIN 30                    /* a shorter list is seen at a glance */
static int rail_on(int n)
{
    return n >= RAIL_MIN && key_at(0) && !(mode == MODE_ALBUMS && f_artist[0]);
}

static void draw_rail(int n, int cur)
{
    static mode_t_ at_mode;
    static int at_n;
    static uint32_t have;              /* bit 0: digits and signs, 1..26: A..Z, 27: other scripts */
    if (at_mode != mode || at_n != n || !have) {
        at_mode = mode, at_n = n, have = 0;
        for (int i = 0; i < n; i++) {
            int c = letter_of(key_at(i));
            have |= 1u << (c == '#' ? 0 : c == 1 ? 27 : c - 64);
        }
    }
    const int c = letter_of(key_at(cur)), here = c == '#' ? 0 : c == 1 ? 27 : c - 64;
    const int y0 = LIST_Y + 4, h = list_bottom() - y0 - 4;
    const int every = h >= 200 ? 2 : 4;        /* a letter, a dot, a letter; fewer with a song below */
    gfx_rect(SCREEN_W - 9, LIST_Y, 9, list_bottom() - LIST_Y, C_BG);
    for (int i = 0; i < 28; i++) {
        char v[2] = {i == 0 ? '#' : i == 27 ? '+' : (char)(64 + i), 0};
        const int m = y0 + (2 * i + 1) * h / 56, d = i > here ? i - here : here - i;       /* its middle */
        const uint32_t ink = have >> i & 1 ? C_MUTED : C_HAIR;
        if (d == 0) {
            gfx_rect(SCREEN_W - 9, m - 6, 9, 13, C_ACCENT);
            text_mid(&font_g7, SCREEN_W - 7, m - 6, 13, v, C_INK_DARK, 0);
        } else if (i % every == 0 && d * h / 28 > 11) {
            text_mid(&font_g7, SCREEN_W - 6, m - 6, 13, v, ink, 0);
        } else if (d * h / 28 > 8) {
            gfx_rect(SCREEN_W - 4, m, 2, 1, ink);
        }
    }
}

/* What an empty list says: "what is missing", or with "\n" and what to do. */
static void draw_empty(const char *s)
{
    char what[64];
    const char *nl = strchr(s, '\n');
    snprintf(what, sizeof what, "%.*s", nl ? (int)(nl - s) : (int)strlen(s), s);
    draw_none(LIST_Y, what, nl ? nl + 1 : NULL);
}

/* Draw a larger list name without letting it cover the row's status mark. */
static void list_title_large(int x, int baseline, int width, const char *s, uint32_t color)
{
    char label[LIB_PATH];
    if (gfx_text_width(&font_g11, s) * 2 <= width) {
        gfx_text_scaled(&font_g11, x, baseline, s, color, 2);
        return;
    }
    int room = width / 2 - gfx_text_width(&font_g11, "...");
    if (room <= 0)
        return;
    int bytes = gfx_text_fit(&font_g11, s, room);
    gfx_utf8_prefix(label, sizeof label, s, (size_t)bytes);
    size_t len = strlen(label);
    if (len + 3 < sizeof label)
        strcat(label, "...");
    gfx_text_scaled(&font_g11, x, baseline, label, color, 2);
}

/* Show the nearest parents in the narrow info bar. The title already names
 * the current page, so the trail supplies the context. */
static const char *list_crumb(char *out, size_t cap, const char *fallback)
{
    switch (mode) {
    case MODE_BROWSE:
        if (!strcmp(dir, root))
            snprintf(out, cap, "Card / Folders");
        else {
            char rel[LIB_PATH];
            size_t n = strlen(root);
            snprintf(rel, sizeof rel, "%s", !strncmp(dir, root, n) && dir[n] == '/' ? dir + n + 1 : dir);
            char *last = strrchr(rel, '/');
            if (last) {
                *last++ = 0;
                char *parent = strrchr(rel, '/');
                snprintf(out, cap, "... / %.100s / %.100s", parent ? parent + 1 : rel, last);
            } else
                snprintf(out, cap, "Card / %.150s", rel);
        }
        return out;
    case MODE_ARTISTS: return "Music / Artists";
    case MODE_ALBUMS:
        snprintf(out, cap, "Music / %s", f_artist[0] ? f_artist : "Albums");
        return out;
    case MODE_TRACKS:
        if (f_genre[0])
            snprintf(out, cap, "Genres / %.70s / %.70s", f_genre, f_album[0] ? f_album : "Songs");
        else if (f_artist[0] && f_album[0])
            snprintf(out, cap, "Artists / %.70s / %.70s", f_artist, f_album);
        else
            snprintf(out, cap, "Music / %s", f_artist[0] ? f_artist : f_album[0] ? f_album : "Songs");
        return out;
    case MODE_GENRES: return "Music / Genres";
    case MODE_FAVS: return "Music / Favourites";
    case MODE_QUEUE: return q_edit ? "Queue / Move added song" : "Music / Queue";
    case MODE_RECENT: return "Music / History";
    case MODE_TOP: return "Music / Most played";
    default: return fallback;
    }
}

static void draw_list(const char *title, const char *info, const char *hint, int n, int cur, int *tp,
                      void (*get)(int, row_t *), const char *empty)
{
    gfx_clear(C_BG);

    int nrows = rows(), rh = list_row_h(), compact = rh == ROW1_H;
    if (cur >= *tp + nrows)
        *tp = cur - nrows + 1;
    if (cur < *tp)
        *tp = cur;
    if (n == 0)
        draw_empty(empty);
    int scroll = n > nrows;
    const int by_letter = rail_on(n);
    int right = SCREEN_W - (by_letter ? 11 : scroll ? 6 : 0);
    int off = slide_offset(now_cache);
    static row_t r;
    for (int k = off < 0 ? 0 : -1; k < nrows + (off < 0 ? 1 : 0); k++) {
        int i = *tp + k;
        if (i < 0 || i >= n)
            continue;
        r.icon = NULL;
        get(i, &r);
        int y = LIST_Y + k * rh + off;
        int sel = i == cur;
        if (sel)
            ui_focus_bar(0, y, right, rh - 1);
        else
            gfx_rect(12, y + rh - 1, right - 24, 1, C_HAIR);

        /* A number only where the order is the point (an album, a playlist, the
         * queue, Most played); the song that plays has its mark there. Elsewhere
         * the names begin at the margin and the mark is at the right. */
        int rx = right - 12, text_r = rx, x = r.number > 0 ? 36 : 12;
        uint32_t mark = sel ? C_ON_ACC : C_GOLD, quiet = sel ? C_ON_SOFT : C_DIM;
        if (r.playing) {
            int px = x > 12 ? 15 : rx - 6;
            if (engine_state() == ENG_PLAYING)
                icon_play(px, y + rh / 2, 4, mark);
            else
                icon_pause(px + 1, y + rh / 2, 4, mark);
            if (x == 12)
                text_r = rx - 6;
        } else if (r.number > 0) {
            char num[12];
            snprintf(num, sizeof num, "%02d", r.number);
            text_mid(&font_g7, 12, y, rh, num, sel ? C_ON : C_DIM, 0);
        }
        if (text_r == rx) {
            if (r.icon) {
                text_r = rx - ICON_PX;
                icon_draw(r.icon, text_r, y + (rh - ICON_PX) / 2, 1, quiet);
            } else if (r.is_dir || !r.right) {     /* it opens */
                text_r = text_mid_right(&font_g11, rx, y, rh, "›", quiet);
            } else if (r.right[0]) {
                text_r = text_mid_right(&font_g7, rx, y, rh, r.right, quiet);
            }
        }

        uint32_t c1 = sel ? C_ON : C_SOFT;
        int text_w = text_r - (text_r < rx ? 8 : 0) - x;
        int second = !compact && r.l2[0];
        int ty = second ? y + ROW_1 : y, th = second ? 17 : rh;
        if (opt_readable & 1)
            list_title_large(x, second ? y + 22 : y + (rh + 22) / 2,
                             text_w, r.l1, c1);
        else if (sel && !off)
            marquee_mid(MQ_ROW, &font_g11, x, ty, th, r.l1, c1, text_w);
        else
            text_mid(&font_g11, x, ty, th, r.l1, c1, text_w);
        if (second)
            text_mid(opt_readable & 1 ? &font_g11 : &font_g9, x, y + ROW_2, 14,
                     r.l2, sel ? C_ON_SOFT : C_MUTED, text_w);
    }
    int list_end = LIST_Y + nrows * rh;
    if (off)
        gfx_rect(0, list_end, SCREEN_W, SCREEN_H - list_end, C_BG);
    draw_header(title);
    char pos[32] = "";
    if (n)
        snprintf(pos, sizeof pos, "%d / %d", cur + 1, n);
    char crumb[2 * TAG_MAX + 32];
    draw_info(list_crumb(crumb, sizeof crumb, info), C_DIM, pos, C_MUTED);
    if (by_letter)
        draw_rail(n, cur);
    else
        draw_scroll(LIST_Y, nrows * rh, *tp, nrows, n);
    if (mini_on())
        draw_mini();
    /* Keep the action visible and use the same word for the hold menu. */
    char help[80];
    const char *hold = hint ? strstr(hint, "HOLD: OPTIONS") : NULL;
    if (hold) {
        snprintf(help, sizeof help, "%.*sHOLD: MENU", (int)(hold - hint), hint);
        hint = help;
    }
    draw_help(n && hint ? hint : "");
}

static int card_missing;   /* the card did not mount at start (main.c) */

void ui_set_card_missing(int missing)
{
    card_missing = missing != 0;
    dirty = 1;
}

/* An empty library list: blame a missing card before an empty one. */
static const char *lib_empty(const char *usual)
{
    return card_missing ? "No card found" : index_busy() ? "Reading the tags…" : usual;
}

const char *ui_library_empty_text(void)
{
    return lib_empty("No music on the card");
}

static void draw_browse(void)
{
    int nd = 0;
    for (int i = 0; i < nents; i++)
        nd += ents[i].is_dir;
    char info[64];
    if (nd && nents - nd)
        snprintf(info, sizeof info, "%d FOLDERS · %d SONGS", nd, nents - nd);
    else if (nd)
        snprintf(info, sizeof info, "%d FOLDERS", nd);
    else
        snprintf(info, sizeof info, "%d SONGS", nents);
    draw_list(strcmp(dir, root) == 0 ? "FOLDERS" : base_name(dir), info,
              nents && ents[cursor].is_dir ? "PLAY: OPEN · HOLD: OPTIONS" : "PLAY: START · HOLD: OPTIONS", nents, cursor, &top,
              browse_row, strcmp(dir, root) == 0 && card_missing ? "No card found"
                                                                 : "No music in this folder");
}

static void artist_row(int i, row_t *r)
{
    snprintf(r->l1, sizeof r->l1, "%s", cname(art[i].rep));
    if (art[i].sub > 1)
        snprintf(r->l2, sizeof r->l2, "%d albums · %d songs", art[i].sub, art[i].count);
    else
        snprintf(r->l2, sizeof r->l2, "%d song%s", art[i].count, art[i].count == 1 ? "" : "s");
    r->right = NULL;
    r->is_dir = 0;
    r->playing = 0;
    r->number = 0;
}

static void album_row(int i, row_t *r)
{
    const grp_t *g = &alb[i];
    if (g->rep < 0) {
        snprintf(r->l1, sizeof r->l1, "All songs");
        snprintf(r->l2, sizeof r->l2, "%d song%s", g->count, g->count == 1 ? "" : "s");
    } else {
        const idx_track_t *t = ix(g->rep);
        snprintf(r->l1, sizeof r->l1, "%s", t->album);
        if (f_artist[0])
            snprintf(r->l2, sizeof r->l2, "%d song%s", g->count, g->count == 1 ? "" : "s");
        else
            snprintf(r->l2, sizeof r->l2, "%s · %d song%s",
                     t->albumartist[0] ? t->albumartist : g->sub ? "Various artists" : t->artist,
                     g->count, g->count == 1 ? "" : "s");
    }
    r->right = NULL;
    r->is_dir = 0;
    r->playing = 0;
    r->number = 0;
}

static void track_row(int i, row_t *r)
{
    const idx_track_t *t = ix(trk[i]);
    snprintf(r->l1, sizeof r->l1, "%s", t->title);
    snprintf(r->l2, sizeof r->l2, "%s", f_album[0] ? t->artist : t->album);
    r->right = file_codec(t->path);
    r->is_dir = 0;
    r->playing = is_current(t->path);
    r->number = ntrk > 1 && f_album[0] && strcmp(f_album, "Unknown album") != 0 ? i + 1 : 0;
}

static void genre_row(int i, row_t *r)
{
    const grp_t *g = &gen[i];
    snprintf(r->l1, sizeof r->l1, "%s", genre_of(ix(g->rep)));
    if (g->sub > 1)
        snprintf(r->l2, sizeof r->l2, "%d albums · %d songs", g->sub, g->count);
    else
        snprintf(r->l2, sizeof r->l2, "%d song%s", g->count, g->count == 1 ? "" : "s");
    r->right = NULL;
    r->is_dir = 0;
    r->playing = 0;
    r->number = 0;
}

static void playlist_row(int i, row_t *r)
{
    m3u_title(m3u_files[i], r->l1, sizeof r->l1);
    char d[LIB_PATH];
    snprintf(d, sizeof d, "%s", m3u_files[i]);
    char *sl = strrchr(d, '/');
    if (sl)
        *sl = '\0';
    snprintf(r->l2, sizeof r->l2, "%s", strcmp(d, root) == 0 ? "Card" : base_name(d));
    r->right = NULL;
    r->is_dir = 0;
    r->playing = 0;
    r->number = 0;
}

static void pltrack_row(int i, row_t *r)
{
    path_row(plm_path(i), r);
    r->number = i + 1;
}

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
    draw_list("ARTISTS", info, "PLAY: OPEN · HOLD: OPTIONS", nart, art_cursor, &art_top, artist_row,
              lib_empty("No music on the card"));
}

static void draw_albums(void)
{
    char info[64];
    int n = nalb - (f_artist[0] && nalb ? 1 : 0);
    index_info(info, sizeof info, n, n == 1 ? "ALBUM" : "ALBUMS");
    draw_list(f_artist[0] ? f_artist : "ALBUMS", info, "PLAY: OPEN · HOLD: OPTIONS", nalb, alb_cursor, &alb_top, album_row,
              lib_empty("No albums"));
}

static void draw_tracks(void)
{
    char info[64];
    snprintf(info, sizeof info, "%d SONG%s", ntrk, ntrk == 1 ? "" : "S");
    draw_list(f_whole == 2 ? f_by : f_genre[0] ? f_genre : f_album[0] ? f_album : f_artist[0] ? f_artist : "SONGS", info,
              "PLAY: START · HOLD: OPTIONS", ntrk, trk_cursor, &trk_top, track_row, "No songs");
}

static void draw_genres(void)
{
    char info[64];
    index_info(info, sizeof info, ngen, ngen == 1 ? "GENRE" : "GENRES");
    draw_list("GENRES", info, "PLAY: OPEN · HOLD: OPTIONS", ngen, gen_cursor, &gen_top, genre_row,
              lib_empty("No music on the card"));
}

static void draw_playlists(void)
{
    char info[64];
    snprintf(info, sizeof info, "%d PLAYLIST%s · .M3U ON THE CARD", nm3u, nm3u == 1 ? "" : "S");
    draw_list("PLAYLISTS", info, "PLAY: OPEN", nm3u, m3u_cursor, &m3u_top, playlist_row,
              card_missing ? "No card found" : "No playlists on the card\nPut .m3u files on it");
}

static void draw_pltracks(void)
{
    char info[64];
    if (plm.missing)
        snprintf(info, sizeof info, "%d SONG%s · %d NOT FOUND", plm.n, plm.n == 1 ? "" : "S",
                 plm.missing);
    else
        snprintf(info, sizeof info, "%d SONG%s", plm.n, plm.n == 1 ? "" : "S");
    draw_list(plm_name, info, "PLAY: START · HOLD: OPTIONS", plm.n, plm_cursor, &plm_top, pltrack_row, "No songs");
}

static void draw_favs(void)
{
    char info[64];
    snprintf(info, sizeof info, "%d SONG%s", nfav, nfav == 1 ? "" : "S");
    draw_list("FAVOURITES", info, "PLAY: START · HOLD: OPTIONS", nfav, fav_cursor, &fav_top, fav_row,
              "No favourites yet\nHold Play on a song to add it");
}

/* ---- Home: the Now Playing card, four cards, Tools ---- */

static int boot_shot;               /* drawing the picture for the next start */

/* Where a small text will stand. */
static void blank_text(int x, int y, int w)
{
    gfx_rect(x, y, w, 7, C_GRID);
}

/* Home's top row: whose V1 it is, or what is on for a while. */
/* Home's top: the time large, at the right the V1's name or what goes on, and the day. */
static void draw_status_row(const char *what, uint32_t c)
{
    static const char *const day[] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
    static const char *const month[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
    char v[24];
    if (boot_shot) {
        gfx_rect(12, 7, 66, 21, C_GRID);
        blank_text(168, 20, 60);
        text_mid_right(&font_g7, 228, 4, 13, what, c);
        return;
    }
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    clock_text(v, sizeof v);
    gfx_text_scaled(&font_g11, 12, 29, v, C_FG, 2);
    char n[40];
    snprintf(n, sizeof n, "%s", what);
    while (n[0] && gfx_text_width(&font_g7, n) > 130)
        n[strlen(n) - 1] = '\0', gfx_utf8_trim_tail(n);
    text_mid_right(&font_g7, 228, 4, 13, n, c);
    snprintf(v, sizeof v, "%s %d %s", day[tm.tm_wday], tm.tm_mday, month[tm.tm_mon]);
    text_mid_right(&font_g7, batt_pct < 0 ? 228 : batt_charging ? 194 : 202, 17, 13, v, C_MUTED);
    battery_c(208, 19, C_FG, C_MUTED, C_GOLD);
}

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
        subs[3][0] = '\0';
    if (nrecent)
        song_title(recent[0], subs[4], sizeof subs[4]);
    else
        snprintf(subs[4], sizeof subs[4], "None yet");
    if (ntop)
        snprintf(subs[5], sizeof subs[5], "%d song%s", ntop, ntop == 1 ? "" : "s");
    else
        snprintf(subs[5], sizeof subs[5], "None yet");
    snprintf(subs[7], sizeof subs[7], "%d song%s", nfav, nfav == 1 ? "" : "s");
    snprintf(subs[56], sizeof subs[56], "Browse by rating");
    snprintf(subs[57], sizeof subs[57], "Quick access");
    {
        usbdac_info_t u;
        usbdac_get_info(&u);
        if (u.state == USBDAC_PLAYING && u.rate)
            dac_rate_text(u.rate, subs[10], sizeof subs[10]);
        else
            snprintf(subs[10], sizeof subs[10], "%s", usbdac_active() ? "On" : "Off");
    }
    snprintf(subs[11], sizeof subs[11], usb_state == USB_ON && !usb_iso_active ? "On the computer" : "Off");
    if (ngen)
        snprintf(subs[13], sizeof subs[13], "%d genre%s", ngen, ngen == 1 ? "" : "s");
    else
        snprintf(subs[13], sizeof subs[13], "%s", index_busy() ? "Reading tags…" : "None");
    subs[14][0] = '\0';
    subs[15][0] = '\0';
    snprintf(subs[16], sizeof subs[16], "%d codes", ir_count_in_cat_all(V1_IR_CAT_ALL));
    snprintf(subs[17], sizeof subs[17], ui_siggen_running() ? "Playing" : "");
    if (!ui_vault_clock_synced())
        snprintf(subs[18], sizeof subs[18], "Clock not set");
    else if (vault_from_card)
        snprintf(subs[18], sizeof subs[18], "%d account%s", vault_n, vault_n == 1 ? "" : "s");
    else
        snprintf(subs[18], sizeof subs[18], "Samples");
    subs[19][0] = '\0';
    if (net_initialized && net_snap.primary_ip[0])
        snprintf(subs[20], sizeof subs[20], "%s", net_snap.primary_ip);
    else
        subs[20][0] = '\0';
    if (usb_iso_active && usb_state == USB_ON)
        snprintf(subs[21], sizeof subs[21], "%s", usb_iso_name);
    else
        subs[21][0] = '\0';
    serial_ensure_init();
    snprintf(subs[23], sizeof subs[23], "%d baud", ser_con.baud);
    {
        int sc[3];
        ui_smart_counts(sc);
        for (int i = 0; i < 2; i++) {
            int c = sc[i == 0 ? SMART_RECENT_ADDED : SMART_UNPLAYED];
            snprintf(subs[24 + i], sizeof subs[24], "%d song%s", c, c == 1 ? "" : "s");
        }
    }
    subs[27][0] = '\0';
    snprintf(subs[35], sizeof subs[35], "%s", sound_name());
    snprintf(subs[29], sizeof subs[29], "%s", bt_inited ? btdac_state_text(&bt_dac) : "Off");
    subs[30][0] = '\0';
    subs[31][0] = '\0';
    subs[32][0] = '\0';
    subs[34][0] = '\0';
    subs[41][0] = '\0';
    snprintf(subs[36], sizeof subs[36], "%s", tagui_state());
    snprintf(subs[42], sizeof subs[42], "%s", throwui_state());
    subs[43][0] = '\0';
    snprintf(subs[44], sizeof subs[44], "%s", scriptui_state());
    snprintf(subs[45], sizeof subs[45], "%s", recui_state());
    /* The Deck's groups: what goes on inside, else nothing. */
    subs[50][0] = subs[54][0] = '\0';
    snprintf(subs[51], sizeof subs[51], "%s", tagui_on() ? tagui_state() : "");
    snprintf(subs[55], sizeof subs[55], "%s", snoopui_state());
    snprintf(subs[52], sizeof subs[52], "%s", recui_state()[0] ? recui_state() : snoopui_state());
    snprintf(subs[53], sizeof subs[53], "%s", scriptui_state());
    if (wifi_asleep)
        snprintf(subs[37], sizeof subs[37], "Asleep");
    else
        wifi_link_label(subs[37], sizeof subs[37]);
    battery_text(subs[38], sizeof subs[38]);
    snprintf(subs[39], sizeof subs[39], "%s", keys_custom() ? "Custom" : "Default");
    snprintf(subs[40], sizeof subs[40], "Who is around");
    snprintf(subs[33], sizeof subs[33], "%s", hp.state == HP_ON ? hp_name(hp.mac) : bthp_state_text(&hp));
}

static void draw_menucard(int x, int y, int w, int h, int sel, const char *icon, const char *name, const char *val,
                      uint32_t valc);
#ifndef ICON_K
#define ICON_K 2                       /* pixels for each one of a card's picture */
#endif

static void draw_home(void)
{
    gfx_clear(C_BG);
    char line[56], rate[16], vol[32];
    int dac_live = usbdac_active();
    usbdac_info_t udi;
    usbdac_get_info(&udi);
    if (udi.rate)
        dac_rate_text(udi.rate, rate, sizeof rate);
    else
        rate[0] = '\0';
    if (dac_live) {
        const char *badge = udi.state == USBDAC_PLAYING ? (udi.silent ? "USB DAC · SILENT" : "USB DAC · PLAYING")
                          : udi.state == USBDAC_NO_CABLE ? "USB DAC · NO CABLE"
                          : udi.state == USBDAC_STARTING ? "USB DAC · STARTING"
                          : udi.state == USBDAC_STOPPING ? "USB DAC · STOPPING"
                          : "USB DAC · READY";
        draw_status_row(badge, C_GOLD);
    } else
    if (hp_music) {
        snprintf(line, sizeof line, "BT%s%s", hp.codec[0] ? " · " : "", hp.codec);
        draw_status_row(line, C_CYAN);
    } else if (sleep_mode_val == -1 || sleep_until) {
        if (sleep_until)
            snprintf(line, sizeof line, "SLEEP IN %ld MIN", (sleep_until - now_cache + 59999) / 60000);
        else
            snprintf(line, sizeof line, "SLEEP AFTER THIS");
        draw_status_row(line, C_CYAN);
    } else {
        draw_status_row(opt_device_name, C_MUTED);
    }
    spec_step();

    /* Cursor 0: the Now Playing card. Its bars are the music, so without any
     * there are none: a resting line when paused, nothing when nothing is on. */
    eng_state_t st = engine_state();
    unsigned long long len = engine_length_ms(), el = engine_elapsed_ms();
    int np_sel = home_cursor == 0;
    int hx = 12, hy = HDR_H, hw = 216, hh = 56;
    ui_tile_card(hx, hy, hw, hh, np_sel);

    const char *tag = "NOW PLAYING";
    char np_title[LIB_PATH];
    char np_sub[LIB_PATH] = "";
    int bars = 0;
    if (dac_live) {
        tag = udi.state == USBDAC_PLAYING ? "USB DAC" : "USB DAC READY";
        bars = udi.state == USBDAC_PLAYING && !udi.silent;
        if (udi.state == USBDAC_PLAYING) {
            snprintf(np_title, sizeof np_title, "%s · %u-bit", rate[0] ? rate : "USB audio",
                     udi.bits ? udi.bits : 24u);
            snprintf(np_sub, sizeof np_sub, udi.silent ? "The computer is silent" : "From the computer");
        } else if (udi.state == USBDAC_NO_CABLE) {
            snprintf(np_title, sizeof np_title, "No USB cable");
            snprintf(np_sub, sizeof np_sub, "Connect to a computer");
        } else if (udi.state == USBDAC_STARTING) {
            snprintf(np_title, sizeof np_title, "Starting...");
            snprintf(np_sub, sizeof np_sub, "USB will blink briefly");
        } else if (udi.state == USBDAC_STOPPING) {
            snprintf(np_title, sizeof np_title, "Stopping...");
            snprintf(np_sub, sizeof np_sub, "Restoring USB");
        } else {
            snprintf(np_title, sizeof np_title, "Pick \"TempoTec V1\"");
            snprintf(np_sub, sizeof np_sub, "%s", udi.msg[0] ? udi.msg : "Computer sound output");
        }
    } else
    if (cur_path[0] && st != ENG_STOPPED) {
        tag = st == ENG_PLAYING ? "NOW PLAYING" : "PAUSED";
        bars = 1;
        track_title(np_title, sizeof np_title);
        const char *ar = track_artist();
        if (ar[0])
            snprintf(np_sub, sizeof np_sub, "%s", ar);
        else
            mmss(np_sub, sizeof np_sub, el);
    } else if (resume_path[0]) {
        char at[16];
        tag = "GO ON WITH";
        char who[LIB_PATH] = "";
        if (lib_is_audio(resume_path))
            song_names(resume_path, 0, np_title, sizeof np_title, who, sizeof who);
        else
            strip_ext(np_title, sizeof np_title, base_name(resume_path));
        mmss(at, sizeof at, resume_ms);
        if (resume_ms < 1000)
            snprintf(at, sizeof at, "the start");
        snprintf(np_sub, sizeof np_sub, "From %s%s%.400s", at, who[0] ? " · " : "", who);
    } else {
        tag = "NOTHING ON";
        snprintf(np_title, sizeof np_title, "Pick some music");
        snprintf(np_sub, sizeof np_sub, "Play opens the card");
    }

    if (bars && dac_live) {                  /* the spectrum is the player's own songs': two levels here */
        for (int c = 0; c < 2; c++)
            for (int k = 0, lit = dac_lit(udi.level[c], 5); k < 5; k++)
                gfx_rect(hx + hw - 43 + k * 7, hy + hh - 23 + c * 8 + (k < lit ? 0 : 4), 5, k < lit ? 5 : 1,
                         np_sel ? C_ON : C_FG);
    } else if (bars) {
        static const int mini_idx[5] = {2, 6, 10, 14, 17};
        int eq_x = hx + hw - 43, eq_base = hy + hh - 11;
        for (int b = 0; b < 5; b++) {
            int bh = st == ENG_PLAYING ? spec_cur[mini_idx[b]] * 28 / 100 : 2;
            if (bh < 2)
                bh = 2;
            if (bh > 28)
                bh = 28;
            for (int k = 0; k < bh; k += 4)
                gfx_rect(eq_x + b * 7, eq_base - k - (bh < 3 ? 2 : 3), 5, bh < 3 ? 2 : 3, np_sel ? C_ON : C_FG);
        }
    }

    int tx0 = hx + 10, tw = bars ? 150 : hw - 20;
    if (np_sel)
        text_mid(&font_g7, tx0, hy + 5, 12, tag, C_ON_ACC, 0);
    else
        ui_tag(&font_g7, hx, hy, 14, tag, 0);
    marquee_mid(MQ_HOME, &font_g11, tx0, hy + 18, 17, np_title, np_sel ? C_ON : C_FG, tw);
    text_mid(&font_g9, tx0, hy + 36, 13, np_sub, np_sel ? C_ON_SOFT : C_MUTED, tw);

    /* How far the track is, along the bottom of the card. */
    if (cur_path[0] && st != ENG_STOPPED && len) {
        int fw = (int)(el * (unsigned long long)hw / len);
        if (fw > hw)
            fw = hw;
        gfx_rect(hx, hy + hh - 2, fw, 2, np_sel ? C_ON_ACC : C_ACCENT);
    }

    /* Cursors 1..4: the 2 x 2 cards. */
    static char cs[4][LIB_PATH];
    home_subs();
    snprintf(cs[0], sizeof cs[0], "%s", subs[1]);
    snprintf(cs[1], sizeof cs[1], eq_cfg.on ? "EQ %.40s" : "EQ off", sound_name());
    if (dac_live)
        snprintf(cs[2], sizeof cs[2], udi.state == USBDAC_PLAYING ? (udi.silent ? "USB DAC, silent" : "USB DAC playing")
                 : udi.state == USBDAC_NO_CABLE ? "USB DAC, no cable"
                 : udi.state == USBDAC_STARTING ? "USB DAC starting"
                 : udi.state == USBDAC_STOPPING ? "USB DAC stopping"
                 : "USB DAC ready");
    else if (hp.state == HP_ON)
        snprintf(cs[2], sizeof cs[2], "%.60s", hp_name(hp.mac));
    else if (wifi_asleep)
        snprintf(cs[2], sizeof cs[2], "Wi-Fi asleep");
    else
        snprintf(cs[2], sizeof cs[2], "Wi-Fi: %.60s", subs[37]);
    snprintf(cs[3], sizeof cs[3], "%s", batt_pct < 0 || boot_shot ? "Screen, power, keys" : subs[38]);

    static const char *const labels[4] = {"Music", "Sound", "Connect", "Settings"};
    static const char *const icons[4] = {"note", "speaker", "plug", "gear"};
    for (int i = 0; i < 4; i++) {
        int cx = 12 + (i & 1) * 112, cy = 99 + (i >> 1) * 69, cw = 104, ch = 62;
        int sel = i + 1 == home_cursor;
        draw_menucard(cx, cy, cw, ch, sel, icons[i], labels[i], cs[i],
                  sel ? C_ON_SOFT : i == 2 && (dac_live) ? C_GOLD : C_MUTED);
    }

    /* Cursor 5: the Tools card. */
    int tools_sel = home_cursor == 1 + GRP_TOOLS;
    const char *busy = boot_shot ? "" : deckui_busy()[0] ? deckui_busy() : snoopui_on() ? "Snoop log is on" : "";
    int dx = 12, dy = 237, dw = 216, dh = 48;
    ui_tile_card(dx, dy, dw, dh, tools_sel);
    icon_draw("deck", dx + 10, dy + (dh - ICON_PX * ICON_K) / 2, ICON_K, tools_sel ? C_ON_ACC : C_FG);
    text_mid(&font_g11, dx + 21 + ICON_PX * ICON_K, dy + 8, 16, "Deck", tools_sel ? C_ON : C_FG, 160);
    text_mid(&font_g7, dx + 21 + ICON_PX * ICON_K, dy + 27, 13, busy[0] ? busy : "Logins, radio, scripts, rescue",
             tools_sel ? C_ON_SOFT : busy[0] ? C_GOLD : C_MUTED, 160);

    if (boot_shot) {
        draw_help2("STARTING", C_MUTED, "", C_MUTED);
        return;
    }

    /* The help bar: the sound that goes out and its volume, or the keys. */
    char khz[16];
    rate_text(khz, sizeof khz);
    if (dac_live)
        snprintf(line, sizeof line, "USB DAC%s%s", rate[0] ? " · " : "", rate);
    else if (cur_path[0] && khz[0])
        snprintf(line, sizeof line, "%s %s", cur_codec, khz);
    else
        snprintf(line, sizeof line, "PREV / NEXT: MOVE · PLAY: OPEN");
    volume_text(vol, sizeof vol);
    draw_help2(line, C_MUTED, vol, C_MUTED);
}

/* ---- settings pages ---- */

/* A setting: its name and its value. */
static void setting_text(int r, const char **label, char *val, unsigned size)
{
    static const char *const l[] = {
        [R_CHAIN] = "Next folder", [R_RESUME] = "Resume", [R_FADE] = "Fade",
        [R_CROSSFADE] = "Crossfade", [R_READABLE] = "Readability", [R_COMPACT] = "Compact lists",
        [R_SLEEPEND] = "After sleep", [R_PLAYIDLE] = "Auto off, music",
        [R_MAXVOL] = "Max volume", [R_BOOTVOL] = "Start volume", [R_BALANCE] = "Balance",
        [R_RG] = "ReplayGain", [R_XFEED] = "Crossfeed", [R_DYNEQ] = "Dynamic EQ", [R_LOUDNESS] = "Adaptive Loudness",
        [R_TIMEOUT] = "Screen off", [R_BRIGHT] = "Brightness", [R_LOCK] = "Key lock",
        [R_KEYRESET] = "Reset keys", [R_DEVNAME] = "Device name", [R_ACCENT] = "Style",
        [R_AALIST] = "Artists list", [R_USBRO] = "Card access",
        [R_AUTOOFF] = "Auto off", [R_WIFISAVE] = "Wi-Fi sleep",
    };
    const char *v = "";
    char b[24];
    *label = l[r];
    switch (r) {
    case R_CHAIN: v = opt_chain ? "On" : "Off"; break;
    case R_RESUME: v = opt_resume ? "On" : "Off"; break;
    case R_FADE: v = fade_names[opt_fade]; break;
    case R_CROSSFADE: v = crossfade_names[opt_crossfade]; break;
    case R_READABLE: v = readable_names[opt_readable]; break;
    case R_COMPACT: v = opt_compact ? "On" : "Off"; break;
    case R_SLEEPEND: v = opt_sleepoff ? "Power off" : "Pause"; break;
    case R_PLAYIDLE: v = playidle_names[opt_playidle]; break;
    case R_MAXVOL: v = maxvol_names[opt_maxvol]; break;
    case R_BOOTVOL: v = bootvol_names[opt_bootvol]; break;
    case R_AUTOOFF: v = autooff_names[opt_autooff]; break;
    case R_WIFISAVE: v = opt_wifisave ? "On" : "Off"; break;
    case R_BALANCE:
        balance_text(b, sizeof b, engine_balance());
        v = b;
        break;
    case R_RG: v = rg_names[opt_rg]; break;
    case R_XFEED: v = xfeed_names[opt_xfeed]; break;
    case R_DYNEQ: v = dyneq_names[opt_dyneq]; break;
    case R_LOUDNESS: v = loudness_names[opt_loudness]; break;
    case R_TIMEOUT: v = timeout_names[opt_timeout]; break;
    case R_BRIGHT:
        snprintf(b, sizeof b, "%d/%d", opt_bright + 1, N_BRIGHT);
        v = b;
        break;
    case R_LOCK: v = opt_lock ? "Screen off" : "Off"; break;
    case R_KEYRESET: v = keys_custom() ? "Reset" : "Default"; break;
    case R_DEVNAME: v = opt_device_name; break;
    case R_ACCENT: v = accent_names[ui_theme_accent]; break;
    case R_AALIST: v = opt_aa_list ? "Album artist" : "Track artist"; break;
    case R_USBRO: v = usb_ro ? "Read-only" : "Read and write"; break;
    default:
        *label = key_row_names[r - R_KEY];
        v = key_job_names[key_map[r - R_KEY]];
        break;
    }
    snprintf(val, size, row_edit == r + 1 ? "< %s >" : "%s", v);
}

/* The name of a group's item. */
static const char *item_name(int it)
{
    const char *label;
    char val[64];
    if (it < SET_BASE)
        return tile_names[it];
    setting_text(it - SET_BASE, &label, val, sizeof val);
    return label;
}

static const char *item_icon(int it, const char **about)
{
    for (unsigned i = 0; i < sizeof item_about / sizeof item_about[0]; i++)
        if (item_about[i].item == it) {
            *about = item_about[i].about;
            return item_about[i].icon;
        }
    *about = "";
    return "";
}

/* A card, on Home and behind it: picture, name, and what it holds now. */
static void draw_menucard(int x, int y, int w, int h, int sel, const char *icon, const char *name, const char *val,
                      uint32_t valc)
{
    int k = ICON_K, ih = ICON_PX * k, gap = (h - ih - 27) / 3;
    ui_tile_card(x, y, w, h, sel);
    icon_draw(icon, x + 10, y + gap + 1, k, sel ? C_ON_ACC : C_FG);
    text_mid(&font_g11, x + 10, y + h - gap - 28, 16, name, sel ? C_ON : C_FG, w - 18);
    text_mid(&font_g7, x + 10, y + h - gap - 11, 12, val, valc, w - 18);
}

/* One card of a group. */
static const char *item_words(int it, char *set, size_t cap, const char **val)
{
    const char *name = "";
    if (it < SET_BASE) {
        *val = subs[it - 1];
        return tile_names[it];
    }
    setting_text(it - SET_BASE, &name, set, cap);
    *val = set;
    return name;
}

/* 1: Play opens a page. The rest starts something or changes a value. */
static int item_opens(int it)
{
    return it < SET_BASE && it != 28 && it != 12;       /* Shuffle all, USB storage */
}

/* Under a row's name: what is inside a group, from its own list, in whole names and how many
 * more ("Doom +2") when they do not all fit in w; else what the row is for. */
static void grp_second(int it, char *o, size_t cap, int w)
{
    const char *about;
    (void)item_icon(it, &about);
    snprintf(o, cap, "%s", about);
    for (int g = 0; g < N_GRP; g++)
        if (grp_from[g].item == it) {
            const int n = hgroups[g].n;
            for (int show = n; show > 0; show--) {
                o[0] = '\0';
                for (int i = 0; i < show; i++) {
                    size_t l = strlen(o);
                    snprintf(o + l, cap - l, "%s%s", i ? ", " : "", tile_names[hgroups[g].items[i]]);
                }
                if (show < n) {
                    size_t l = strlen(o);
                    snprintf(o + l, cap - l, " +%d", n - show);
                }
                if (gfx_text_width(&font_g9, o) <= w)
                    break;
            }
        }
}

static void draw_group_row(int it, int y, int right, int sel, int two_lines)
{
    char set[64];
    const char *val, *about, *icon = item_icon(it, &about);
    const char *name = item_words(it, set, sizeof set, &val);
    int editing = sel && row_edit && it >= SET_BASE, h = (two_lines ? ROW_H : GRP_H) - 1, rx = right - 12, x;
    uint32_t vc = editing ? C_ON_ACC : sel ? C_ON_SOFT : C_MUTED;
    if (sel)
        ui_focus_bar(0, y, right, h);
    icon_draw(icon, 14, y + (h - ICON_PX) / 2, 1, sel ? C_ON_ACC : C_FG);
    if (two_lines) {
        char l2[96];
        grp_second(it, l2, sizeof l2, right - 48);
        if (!sel)
            gfx_rect(36, y + h, right - 48, 1, C_HAIR);
        text_mid(&font_g9, 36, y + ROW_2, 14, l2, sel ? C_ON_SOFT : C_MUTED, right - 48);
        y += ROW_1;                    /* the name and the value beside it */
        h = 17;
    }
    if (it == SET(R_BRIGHT)) {
        x = rx + 2 - N_BRIGHT * 6 - (editing ? 9 : 0);
        ui_level_meter(x, y + (h - 7) / 2, opt_bright + 1, N_BRIGHT, sel);
        if (editing) {
            text_mid(&font_g9, x - 9, y, h, "‹", C_ON_ACC, 0);
            text_mid_right(&font_g9, rx, y, h, "›", C_ON_ACC);
        }
    } else {
        const int r = it - SET_BASE, two = it >= SET_BASE && row_values(r) == 2;
        if (item_opens(it))
            rx = text_mid_right(&font_g11, rx, y, h, "›", sel ? C_ON_SOFT : C_DIM) - 6;
        if (two && (strcmp(val, "On") == 0 || strcmp(val, "Off") == 0)) {
            draw_switch(rx, y, h, val[1] == 'n', sel);
            x = rx - SWITCH_W;
        } else if (sel && it >= SET_BASE && row_value(r) >= 0) {
            /* how many values there are, and which one this is */
            const int n = row_values(r), px = rx - n * 6 + 2;
            x = text_mid_right(&font_g9, rx, y - 3, h, val, vc);
            for (int i = 0; i < n; i++)
                gfx_rect(px + i * 6, y + h - 6, 4, 2, i == row_value(r) ? C_ON_ACC : C_ON_DIM);
            x = x < px ? x : px;
        } else {
            x = text_mid_right(&font_g9, rx, y, h, val, vc);
        }
    }
    text_mid(&font_g11, 36, y, h, name, sel ? C_ON : C_FG, x - 42);
}

int ui_card_ok(void)
{
    if (mode != MODE_GROUP)
        return 0;
    for (unsigned i = 0; i < sizeof item_about / sizeof item_about[0]; i++)
        if (item_about[i].item == hgroups[home_group].items[grp_cursor])
            return icon_has(item_about[i].icon) && item_about[i].about[0];
    return 0;
}

/* A group: its screens and settings, eight on a page. */
static void draw_group(void)
{
    const hgroup_t *g = &hgroups[home_group];
    if (g->n <= 0) {
        gfx_clear(C_BG);
        draw_header(g->name);
        draw_none(LIST_Y, "Nothing pinned", "Hold Play on a setting to pin it");
        draw_help("BACK");
        return;
    }
    int cur = g->items[grp_cursor], row = grp_row(g, grp_cursor), n = grp_row(g, g->n);
    int end = grp_end(g, grp_top), first = grp_row(g, grp_top), vis = grp_row(g, end) - first;
    int off = slide_offset(now_cache), right = SCREEN_W - (vis < n ? 6 : 0), y = LIST_Y + off;
    const char *about;
    char at[32];
    home_subs();
    gfx_clear(C_BG);
    for (int i = 0; i < grp_top; i++)
        y -= grp_h(g, i);
    /* Only whole rows, and no heading without one under it; while it slides, all there is. */
    for (int i = 0; i < g->n; y += grp_h(g, i++)) {
        if (off ? y <= LIST_Y - GRP_H || y >= HELP_Y : i < grp_top || i >= end)
            continue;
        if (g->items[i] > 0)
            draw_group_row(g->items[i], y, right, i == grp_cursor, grp_two(g));
        else if (off || i + 1 < end)
            draw_head(y, grp_heads[-g->items[i]]);
    }
    draw_scroll(LIST_Y, GRP_ROOM, first, vis, n);
    draw_header(g->name);
    /* With a second line each row says it itself: here is what the group is for. */
    (void)item_icon(grp_from[home_group].item ? grp_from[home_group].item : cur, &about);
    snprintf(at, sizeof at, "%d / %d", row + 1, n);
    draw_info(about, C_MUTED, at, C_MUTED);
    draw_help(row_edit                         ? "PREV / NEXT: SET · PLAY: KEEP"
              : cur >= SET_BASE && pin_allowed(cur - SET_BASE)
                  ? (pin_mask & (1u << (cur - SET_BASE)) ? "PLAY: CHANGE · HOLD: UNPIN" : "PLAY: CHANGE · HOLD: PIN")
              : cur == 28                      ? "PLAY: START"
              : cur < SET_BASE                 ? "PLAY: OPEN"
                                               : "PLAY: CHANGE");
}

/* A band's frequency with its unit: "250 Hz", "4 kHz". */
static const char *eq_hz_text(int hz)
{
    static char t[24];
    unsigned n;
    eq_freq_text(t, 16, hz);
    n = (unsigned)strlen(t);
    if (n && t[n - 1] == 'k')
        snprintf(t + n - 1, sizeof t - n + 1, " kHz");
    else
        snprintf(t + n, sizeof t - n, " Hz");
    return t;
}

static void set_row(int i, const char **label, char *val, unsigned size, int *editable)
{
    *editable = 1;
    if (page == PAGE_EQ) {
        static const char *const band_label[EQ_BANDS] = {"Band 1", "Band 2", "Band 3",
                                                         "Band 4", "Band 5"};
        static char edit_label[32];
        if (i == EQ_ROW_ON) {
            *label = "Equalizer";
            snprintf(val, size, "%s", eq_cfg.on ? "On" : "Off");
        } else if (i == EQ_ROW_PRESET) {
            *label = "Preset";
            int p = eq_preset_of(&eq_cfg);
            snprintf(val, size, eq_edit == i ? "< %s >" : "%s", p < 0 ? "Custom" : eq_presets[p].name);
        } else if (i == EQ_ROW_AUTOEQ) {
            *label = "AutoEQ";
            if (aeq_in_use()) {
                /* The name, cut so the label keeps its room. */
                unsigned len = (unsigned)strlen(aeq_cur_name);
                if (len > 16)
                    snprintf(val, size, "%.14s..", aeq_cur_name);
                else
                    snprintf(val, size, "%s", aeq_cur_name);
            } else {
                snprintf(val, size, "Pick file");
            }
        } else if (i == EQ_ROW_PREAMP) {
            char g[16];
            *label = "Preamp";
            eq_gain_text(g, sizeof g, eq_cfg.preamp_hd);
            snprintf(val, size, eq_edit == i ? "< %s dB >" : "%s dB", g);
        } else {
            const eq_band_t *b = &eq_cfg.band[i - EQ_ROW_BAND];
            char g[16];
            eq_gain_text(g, sizeof g, b->gain_hd);
            if (eq_edit == i) {
                snprintf(edit_label, sizeof edit_label, "%s %s", band_label[i - EQ_ROW_BAND],
                         eq_field_names[eq_field]);
                *label = edit_label;
                switch (eq_field) {
                case EQF_GAIN: snprintf(val, size, "< %s dB >", g); break;
                case EQF_FREQ: snprintf(val, size, "< %s >", eq_hz_text(b->freq)); break;
                case EQF_Q: snprintf(val, size, "< Q %.2f >", b->q100 / 100.0); break;
                default: snprintf(val, size, "< %s >", eq_type_names[b->type]); break;
                }
            } else {
                *label = band_label[i - EQ_ROW_BAND];
                snprintf(val, size, "%s, %s, %s dB", eq_type_short[b->type], eq_hz_text(b->freq), g);
            }
        }
    } else if (page == PAGE_AUTOEQ) {
        static char name[LIB_NAME];
        if (!aeq_n) {
            *label = "No profiles";
            *editable = 0;
            snprintf(val, size, "-");
        } else {
            aeq_name(aeq_files[i], name, sizeof name);
            *label = name;
            snprintf(val, size, "%s", aeq_in_use() && strcmp(name, aeq_cur_name) == 0 ? "In use" : "");
        }
    } else {
        setting_text(button_rows[i], label, val, size);
    }
}

const char *ui_setting_row(void)
{
    static char row[128];
    const char *label = "";
    char val[64];
    int editable;
    if (mode == MODE_GROUP && home_group >= 0) {
        if (hgroups[home_group].n <= 0)
            return "";
        int it = hgroups[home_group].items[grp_cursor];
        if (it < SET_BASE) {
            home_subs();
            snprintf(row, sizeof row, "%s: %.60s", tile_names[it], subs[it - 1]);
            return row;
        }
        setting_text(it - SET_BASE, &label, val, sizeof val);
    } else if (mode == MODE_SETTINGS) {
        set_row(set_cursor, &label, val, sizeof val, &editable);
    } else {
        return "";
    }
    snprintf(row, sizeof row, "%s: %s", label, val);
    return row;
}

#define EQ_PLOT_H 70               /* six rows are left under it */

/* What the five bands do to the sound, low notes left: an ink line around
 * 0 dB over a light fill, 8 dB to each side, or 16 when a band needs it; the
 * corner says which. The band under the cursor has its mark on the line.
 * Grey while the equaliser is off. */
static void draw_eq_plot(void)
{
    enum { GX = 12, GY = 62, GW = 216, GH = 49, MID = GY + GH / 2 };
    static int db[GW], have, span;
    static eq_params_t of;
    if (!have || memcmp(&of, &eq_cfg, sizeof of) != 0) {
        eq_curve(&eq_cfg, 44100, db, GW);
        of = eq_cfg;
        have = 1;
        span = 80;
        for (int x = 0; x < GW; x++)
            if (db[x] > 80 || db[x] < -80)
                span = 160;
    }
    static const struct { int hz; const char *name; } tick[] = {
        {63, "63"}, {250, "250"}, {1000, "1k"}, {4000, "4k"}, {16000, "16k"}};
    gfx_rect(GX, GY, GW, GH, C_WELL);
    int ys[GW];
    for (int x = 0; x < GW; x++) {
        int d = db[x] > span ? span : db[x] < -span ? -span : db[x];
        ys[x] = MID - (d * (GH / 2 - 1) + (d < 0 ? -span : span) / 2) / span;
        if (ys[x] != MID)
            gfx_rect(GX + x, ys[x] < MID ? ys[x] : MID, 1, ys[x] < MID ? MID - ys[x] : ys[x] - MID, C_TRACK);
    }
    for (int i = 0; i < 5; i++) {
        int x = GX + eq_curve_at(tick[i].hz, GW), w = gfx_text_width(&font_g7, tick[i].name);
        for (int y = GY; y < GY + GH; y += 4)
            gfx_rect(x, y, 1, 2, C_BG);
        text_mid(&font_g7, x - w / 2, GY + GH + 1, 12, tick[i].name, C_DIM, 0);
    }
    gfx_rect(GX, MID, GW, 1, C_HAIR);
    for (int x = 0; x < GW; x++) {
        int from = x ? ys[x - 1] : ys[x], lo = from < ys[x] ? from : ys[x], hi = from < ys[x] ? ys[x] : from;
        gfx_rect(GX + x, lo, 1, hi - lo + 2, eq_cfg.on ? C_CYAN : C_MUTED);
    }
    text_mid_right(&font_g7, GX + GW - 4, GY + 1, 11, span == 80 ? "8 dB" : "16 dB", C_DIM);
    int b = set_cursor - EQ_ROW_BAND;
    if (b >= 0 && b < EQ_BANDS) {
        int x = eq_curve_at(eq_cfg.band[b].freq, GW);
        gfx_rect(GX + (x < 3 ? 0 : x > GW - 4 ? GW - 7 : x - 3), ys[x] - 3, 7, 7, C_ACCENT);
    }
}

static void draw_settings(void)
{
    gfx_clear(C_BG);
    draw_header(page == PAGE_EQ ? "EQUALIZER" : page == PAGE_AUTOEQ ? "AUTOEQ" : "BUTTONS");
    int n = set_count(), warn = page == PAGE_EQ && eq_cfg.on && eq_warn && !eq_edit;
    char pos[16];
    snprintf(pos, sizeof pos, "%d / %d", set_cursor + 1, n);
    draw_info(page == PAGE_BUTTONS    ? "KEYS IN NOW PLAYING ONLY"
              : page == PAGE_AUTOEQ   ? (aeq_n ? "FITTED INTO THE 5 BANDS" : "PUT THEM IN THE EQ FOLDER")
              : warn                  ? "BOOST ABOVE 0 DB: LOWER THE PREAMP"
                                      : "FIVE BANDS",
              warn ? C_GOLD : C_DIM, page == PAGE_AUTOEQ && !aeq_n ? NULL : pos, C_MUTED);
    if (page == PAGE_AUTOEQ && !aeq_n) {
        draw_none(LIST_Y, "No profiles on the card", "They are ParametricEQ.txt files");
        if (mini_on())
            draw_mini();
        draw_help("");
        return;
    }
    int y0 = LIST_Y + (page == PAGE_EQ ? EQ_PLOT_H : 0);
    if (page == PAGE_EQ)
        draw_eq_plot();
    int vis = (list_bottom() - y0) / ROW1_H;
    if (set_cursor < set_top)
        set_top = set_cursor;
    if (set_cursor >= set_top + vis)
        set_top = set_cursor - vis + 1;
    if (set_top > n - vis)
        set_top = n - vis;
    if (set_top < 0)
        set_top = 0;
    for (int i = set_top; i < set_top + vis && i < n; i++) {
        const char *label;
        char val[64];
        int editable;
        set_row(i, &label, val, sizeof val, &editable);
        int y = y0 + (i - set_top) * ROW1_H;
        if (page == PAGE_EQ && i == EQ_ROW_ON)
            draw_row_switch(y, i == set_cursor, label, eq_cfg.on);
        else
            draw_row1(y, i == set_cursor, label, val, editable);
    }
    draw_scroll(y0, vis * ROW1_H, set_top, vis, n);
    if (mini_on())
        draw_mini();
    draw_help(row_edit ? "PREV / NEXT: SET · PLAY: KEEP"
              : eq_edit ? (eq_edit >= EQ_ROW_BAND ? "PREV / NEXT: SET · PLAY: NEXT FIELD"
                                                            : "PREV / NEXT: SET · PLAY: KEEP")
              : page == PAGE_AUTOEQ                             ? (!aeq_n ? "" : aeq_in_use() && aeq_on_cursor() ? "PLAY: OFF" : "PLAY: USE IT")
              : page == PAGE_EQ && set_cursor == EQ_ROW_AUTOEQ  ? "PLAY: OPEN"
              : page == PAGE_BUTTONS && button_rows[set_cursor] == R_KEYRESET   ? "PLAY: RESET"
                                                                : "PLAY: CHANGE");
}

/* ---- Now Playing ---- */

/* The title in one line, or in two when it is wider than `w`: broken before
 * a bracket when both halves then fit, else at the last space, else after a
 * whole letter. The second line may still be too long; it scrolls. */
static void split_title(const char *s, int w)
{
    snprintf(now_lines[0], sizeof now_lines[0], "%s", s);
    now_lines[1][0] = '\0';
    if (gfx_text_width(&font_g11, s) <= w)
        return;
    size_t n = (size_t)gfx_text_fit(&font_g11, s, w);
    for (size_t i = 1; i <= n && s[i]; i++)
        if ((s[i] == '(' || s[i] == '[') && s[i - 1] == ' ' &&
            gfx_text_width(&font_g11, s + i) <= w)
            n = i;
    size_t from = n;
    while (n > 0 && s[n - 1] == ' ')
        n--;
    while (s[from] == ' ')
        from++;
    now_lines[0][n] = '\0';
    snprintf(now_lines[1], sizeof now_lines[1], "%s", s + from);
}

static void next_title(char *out, unsigned size)
{
    if (cue_playing && cue_loaded && active_cue.ntracks > 0 && cue_track_idx >= 0) {
        int nxt = -1;
        if (opt_repeat == REP_ONE)
            nxt = cue_track_idx;
        else if (cue_track_idx + 1 < active_cue.ntracks)
            nxt = cue_track_idx + 1;
        else if (opt_repeat == REP_ALL)
            nxt = 0;
        if (nxt >= 0) {
            const cue_track_t *nt = &active_cue.tracks[nxt];
            if (nt->title[0])
                snprintf(out, size, "%02d. %s", nt->number, nt->title);
            else
                snprintf(out, size, "Track %02d", nt->number);
        } else {
            snprintf(out, size, "End of CUE");
        }
        return;
    }
    char path[LIB_PATH];
    int pos, kind = decide_next(1, path, sizeof path, &pos);
    if (kind != NX_NONE)
        song_title(path, out, size);
    else
        snprintf(out, size, "End of list");
}

/* The lyrics stage: the line now sung in white on the fourth row, the
 * ones before it dim, the next ones grey. Long lines wrap. */
static void draw_lyrics(int sx, int sy, int sw, int sh, unsigned long long el,
                        unsigned long long len)
{
    const int row_h = lyr.n ? 18 : 16, top_y = sy + 2, nrows = (sh - 2) / row_h;
    int cur = lyr_line(el, len);
    drawn_lyr = cur;
    if (!lyr.n) {
        text_mid_center(&font_g9, sx, sw, top_y + row_h * 2 - 4, row_h, "No lyrics for this song",
                        C_ON);
        text_mid_center(&font_g7, sx, sw, top_y + row_h * 3, row_h,
                        "Put Song.lrc beside Song.flac", C_ON_DIM);
        return;
    }
    /* Wrap the lines around the one shown into screen rows. */
    struct {
        const char *p;
        int n, line;
    } rw[48];
    int nr = 0, anchor = cur < 0 ? 0 : cur, anchor_row = 0, maxw = sw - 16;
    for (int i = anchor > 3 ? anchor - 3 : 0; i < lyr.n && nr < 48 && i <= anchor + nrows; i++) {
        const char *t = lrc_text(&lyr, i);
        if (i == anchor)
            anchor_row = nr;
        if (!*t) {
            rw[nr].p = t;
            rw[nr].n = 0;
            rw[nr++].line = i;
            continue;
        }
        while (*t && nr < 48) {
            int k = gfx_text_fit(&font_g9, t, maxw);
            if (k <= 0)
                k = (int)strlen(t);
            rw[nr].p = t;
            rw[nr].n = k;
            rw[nr++].line = i;
            t += k;
            while (*t == ' ')
                t++;
        }
    }
    int first = lyr.synced ? anchor_row - 3 : anchor_row;
    if (first > nr - nrows)
        first = nr - nrows;
    if (first < 0)
        first = 0;
    for (int r = 0; r < nrows && first + r < nr; r++) {
        char buf[LRC_LINE_MAX + 1];
        int n = rw[first + r].n;
        memcpy(buf, rw[first + r].p, (size_t)n);
        buf[n] = '\0';
        int ln = rw[first + r].line, y = top_y + r * row_h;
        if (!lyr.synced) {
            text_mid_center(&font_g9, sx + 4, sw - 8, y, row_h, buf, C_ON);
        } else if (ln == cur) {
            text_mid_center(gfx_text_width(&font_g11, buf) <= maxw ? &font_g11 : &font_g9,
                            sx + 4, sw - 8, y, row_h, buf, C_ON);
        } else {
            text_mid_center(&font_g9, sx + 4, sw - 8, y, row_h, buf, ln < cur ? C_ON_DIM : C_ON_SOFT);
        }
    }
}

/* The cover stage: the picture on the left, the album beside it. */
static void draw_cover(int sx, int sy, int sw, int sh, unsigned long long len)
{
    (void)sh;
    int bx = sx, by = sy, bs = COVER_BOX;
    const cover_img_t *c = cov_wait ? NULL : cover_current();
    if (c) {
        gfx_blit(bx + (bs - c->w) / 2, by + (bs - c->h) / 2, c->w, c->h, c->px);
    } else if (!cov_wait) {
        ui_outline(bx, by, bs, bs, C_ON_DIM);
        int bad = cover_status() == COVER_BAD;
        text_mid_center(&font_g9, bx, bs, by + 28, 16, bad ? "Can't show" : "No cover", C_ON);
        text_mid_center(&font_g9, bx, bs, by + 44, 16, bad ? "this cover" : "", C_ON);
        text_mid_center(&font_g7, bx, bs, by + 64, 13, bad ? "Save it as a" : "Put cover.jpg", C_ON_DIM);
        text_mid_center(&font_g7, bx, bs, by + 77, 13, bad ? "baseline JPEG" : "in the folder", C_ON_DIM);
    }
    int tx = bx + bs + 10, tw = sx + sw - tx;
    char line[TAG_MAX + 32];
    /* The album name over up to three rows. */
    const char *al = cur_tags.album[0] ? cur_tags.album : "Unknown album";
    int y = sy;
    for (int r = 0; r < 3 && *al; r++, y += 15) {
        int k = gfx_text_fit(&font_g9, al, tw);
        if (k <= 0)
            k = (int)strlen(al);
        if (r == 2 && al[k]) {
            text_mid(&font_g9, tx, y, 15, al, C_ON, tw);   /* cut with an ellipsis */
            y += 15;
            break;
        }
        char part[TAG_MAX];
        snprintf(part, sizeof part, "%.*s", k, al);
        text_mid(&font_g9, tx, y, 15, part, C_ON, tw);
        al += k;
        while (*al == ' ')
            al++;
    }
    const char *aa = cur_tags.albumartist[0] ? cur_tags.albumartist : cur_tags.artist;
    if (aa[0])
        text_mid(&font_g7, tx, y + 2, 13, aa, C_ON_SOFT, tw);
    if (cur_tags.track) {
        snprintf(line, sizeof line, "TRACK %d", cur_tags.track);
        text_mid(&font_g7, tx, sy + sh - 34, 13, line, C_ON_DIM, tw);
    }
    unsigned long long kbps = (len && cur_size) ? (cur_size * 8 / len) : 0;
    if (kbps >= 32)
        snprintf(line, sizeof line, "%s %lluK", cur_codec, kbps);
    else
        snprintf(line, sizeof line, "%s", cur_codec);
    text_mid(&font_g7, tx, sy + sh - 20, 13, line, C_ON_DIM, tw);
}

/* White tag (dark text goes on it) with an accent bar after it. */

/* The real wave: the last samples of one channel as the DAC got them, drawn
 * as a scope. It starts at a rising zero crossing so a steady tone holds
 * still. Each pixel column spans the samples it covers (min to max), so
 * nothing is invented and nothing is skipped. */
#define SCOPE_W 960
static int16_t scope_buf[2][VIS_N];
static int scope_n;

static void draw_scope(int x0, int y0, int x1, int y1, int ch, uint32_t line, int gain_q4)
{
    int cy = (y0 + y1) / 2, amp = (y1 - y0) / 2 - 2, w = x1 - x0;
    gfx_rect(x0, cy, w, 1, C_BLUE_DARK);
    if (scope_n < VIS_N / 2 || w <= 0)
        return;
    const int16_t *s = scope_buf[ch];
    int start = VIS_N - SCOPE_W;
    for (int i = VIS_N - SCOPE_W - 1; i > 0; i--)
        if (s[i - 1] < 0 && s[i] >= 0) {
            start = i;
            break;
        }
    int prev = cy;
    for (int x = 0; x < w; x++) {
        int a = start + (int)((long)x * SCOPE_W / w), b = start + (int)((long)(x + 1) * SCOPE_W / w);
        if (b <= a)
            b = a + 1;
        int lo = 32767, hi = -32768;
        for (int i = a; i < b && i < VIS_N; i++) {
            if (s[i] < lo)
                lo = s[i];
            if (s[i] > hi)
                hi = s[i];
        }
        int ylo = cy - (int)((long)hi * gain_q4 * amp / (32768 * 16)), yhi = cy - (int)((long)lo * gain_q4 * amp / (32768 * 16));
        if (prev < ylo)
            ylo = prev;
        if (prev > yhi)
            yhi = prev;
        gfx_rect(x0 + x, ylo, 1, yhi - ylo + 1, line);
        prev = cy - (int)((long)((lo + hi) / 2) * gain_q4 * amp / (32768 * 16));
    }
}

/* Waves view: L and R, one scope each. */
static void draw_waves(int sx, int sy, int sw, int sh)
{
    unsigned rate;
    scope_n = engine_state() == ENG_PLAYING ? vis_scope(scope_buf[0], scope_buf[1], &rate) : 0;
    /* One gain for both channels (so L against R stays true): the loudest
     * sample in view fills 90% of a lane, at most x64. */
    int pk = 0;
    for (int c = 0; c < 2 && scope_n; c++)
        for (int i = VIS_N - SCOPE_W; i < VIS_N; i++) {
            int v = scope_buf[c][i] < 0 ? -scope_buf[c][i] : scope_buf[c][i];
            if (v > pk)
                pk = v;
        }
    int gain_q4 = pk > 32 ? (int)(32768L * 16 * 9 / 10 / pk) : 16;
    if (gain_q4 > 64 * 16)
        gain_q4 = 64 * 16;
    if (gain_q4 < 16)
        gain_q4 = 16;
    for (int c = 0; c < 2; c++) {
        int y0 = sy + c * (sh / 2) + 2, y1 = y0 + sh / 2 - 4;
        text_mid(&font_g9, sx, (y0 + y1) / 2 - 8, 16, c ? "R" : "L", C_ON_DIM, 0);
        draw_scope(sx + 14, y0, sx + sw, y1, c, ui_meter_over(c) ? C_ON_ACC : C_ON, gain_q4);
    }
}

/* The title as large as it goes: twice the size on one line, or on two
 * lines broken between words; else the normal size. What stands in brackets at
 * its end ("Remastered 2011") goes to the artist's line when that lets the name
 * be large. Gives the scale. */
static int title_large(const char *title)
{
    split_title(title, 108);
    int whole = !now_lines[1][0] || strlen(now_lines[0]) + strlen(now_lines[1]) < strlen(title);
    return whole && gfx_text_width(&font_g11, now_lines[0]) <= 108 &&
           gfx_text_width(&font_g11, now_lines[1]) <= 108;
}

static int fit_title(const char *title)
{
    size_t n = strlen(title);
    const char *open = strstr(title, " (") ? strstr(title, " (") : strstr(title, " [");
    now_note[0] = '\0';
    if (open && open > title && (title[n - 1] == ')' || title[n - 1] == ']')) {
        char name[LIB_PATH];
        snprintf(name, sizeof name, "%.*s", (int)(open - title), title);
        if (title_large(name)) {
            snprintf(now_note, sizeof now_note, "%.*s", (int)(title + n - 1 - (open + 2)), open + 2);
            return 2;
        }
    }
    if (title_large(title))
        return 2;
    split_title(title, 216);
    return 1;
}

/* Now Playing: an ink panel with what the music does, and on the ground under
 * it the song, how far it is and what comes next. */
#define NP_PANEL 136
#define NP_TALL 176                    /* with lyrics in it */

/* A restored session is ready to resume without starting the decoder or
 * playing audio during boot. The saved time remains intact until Play. */
static void draw_resume(void)
{
    char title[LIB_PATH], artist[LIB_PATH], time[24];
    song_names(resume_path, 0, title, sizeof title, artist, sizeof artist);
    mmss(time, sizeof time, resume_ms);
    gfx_clear(C_BG);
    draw_header("NOW PLAYING");
    draw_info("Resume session", C_DIM, "PAUSED", C_MUTED);
    gfx_rect(12, 77, 216, 111, C_SURFHI);
    gfx_rect(12, 77, 3, 111, C_ACCENT);
    text_mid(&font_g9, 24, 86, 18, "LAST SONG", C_ON_DIM, 192);
    marquee_mid(MQ_NOW, &font_g11, 24, 108, 22, title, C_ON, 192);
    text_mid(&font_g9, 24, 134, 18, artist, C_ON_SOFT, 192);
    text_mid(&font_g9, 24, 159, 18, time, C_ON_ACC, 192);
    ui_focus_bar(12, 205, 216, 38);
    icon_play(29, 224, 5, C_ON_ACC);
    text_mid(&font_g11, 44, 205, 38, "Resume playback", C_ON, 174);
    draw_help("PLAY: RESUME · BACK: HOME");
}

/* A quiet view for listening without a visualizer. The same transport keys
 * work here; the next two entries stay visible when the queue permits it. */
static void draw_focus(void)
{
    eng_state_t st = engine_state();
    unsigned long long el, len;
    np_span(&el, &len);
    if (len && el > len) el = len;
    char title[LIB_PATH], line[TAG_MAX + 64], time[24], remain[24], next[LIB_PATH];
    track_title(title, sizeof title);
    now_scale = fit_title(title);
    gfx_clear(C_BG);
    gfx_rect(0, 0, SCREEN_W, 154, C_SURFHI);
    if (st == ENG_PLAYING)
        icon_play(16, 17, 4, C_ON_ACC);
    else
        icon_pause(15, 17, 4, C_ON_ACC);
    text_mid(&font_g9, 24, 0, HDR_H - 1, "NOW PLAYING", C_ON, 126);
    draw_clock(C_ON_SOFT, C_ON, C_ON_SOFT, C_ON_ACC);
    if (cue_playing && cue_loaded && cue_track_idx >= 0)
        snprintf(line, sizeof line, "TRACK %d / %d", cue_track_idx + 1, active_cue.ntracks);
    else if (pidx >= 0)
        snprintf(line, sizeof line, "TRACK %d / %d", pidx + 1, nplist);
    else
        snprintf(line, sizeof line, "QUEUE");
    text_mid(&font_g7, 12, 38, 17, line, C_ON_DIM, 0);
    if (seek_until_ms)
        text_mid_right(&font_g7, 228, 38, 17, "SEEK", C_ON_ACC);
    if (gfx_text_width(&font_g11, title) * 2 <= 216)
        gfx_text_scaled(&font_g11, 12, 94, title, C_ON, 2);
    else
        marquee_mid(MQ_NOW, &font_g11, 12, 60, 38, title, C_ON, 216);
    text_mid(&font_g9, 12, 106, 20, track_artist(), C_ON_SOFT, 216);
    if (cur_tags.album[0] && strcmp(cur_tags.album, track_artist()) != 0)
        text_mid(&font_g7, 12, 128, 16, cur_tags.album, C_ON_DIM, 216);

    gfx_rect(12, 167, 216, 7, C_TRACK);
    if (len) {
        int fill = (int)(el * 216 / len);
        if (fill > 0) gfx_rect(12, 167, fill, 7, C_ACCENT);
        gfx_rect(12 + (fill > 214 ? 214 : fill), 164, 2, 13, C_FG);
    }
    mmss(time, sizeof time, el);
    text_mid(&font_g9, 12, 181, 18, time, C_FG, 0);
    if (len) {
        remain[0] = '-';
        mmss(remain + 1, sizeof remain - 1, len - el);
        text_mid_right(&font_g9, 228, 181, 18, remain, C_MUTED);
    }
    if (opt_shuffle || opt_repeat != REP_OFF) {
        snprintf(line, sizeof line, "%s%s%s", opt_shuffle ? "SHUFFLE" : "",
                 opt_shuffle && opt_repeat != REP_OFF ? " · " : "",
                 opt_repeat == REP_ONE ? "REPEAT 1" : opt_repeat == REP_ALL ? "REPEAT" : "");
        text_mid_center(&font_g7, 52, 136, 181, 18, line, C_DIM);
    }
    gfx_rect(12, 207, 216, 1, C_HAIR);
    text_mid(&font_g7, 12, 210, 16, nq && opt_repeat != REP_ONE ? "QUEUE · NEXT" : "NEXT", C_DIM, 216);
    next_title(next, sizeof next);
    marquee_mid(MQ_ROW, &font_g11, 12, 226, 22, next, C_FG, 216);
    if (!cue_playing && opt_repeat != REP_ONE && up_n() > 1) {
        char path[LIB_PATH], artist[LIB_PATH];
        if (up_path(1, path, sizeof path) == 0) {
            song_names(path, 0, next, sizeof next, artist, sizeof artist);
            text_mid(&font_g7, 12, 251, 18, "THEN", C_DIM, 0);
            text_mid(&font_g9, 48, 251, 18, next, C_MUTED, 180);
        }
    }
    volume_text(line, sizeof line);
    draw_help2(st == ENG_PLAYING ? "PLAY: PAUSE · HOLD: CONTROLS" : "PLAY: RESUME · HOLD: CONTROLS", C_MUTED, line, C_FG);
}

static void draw_now(void)
{
    if (usbdac_active()) {
        draw_dac();
        return;
    }
    eng_state_t st = engine_state();
    char line[TAG_MAX + 64], khz[16];
    gfx_clear(C_BG);
    spec_step();
    if (cue_playing)
        cue_sync_live();
    if (opt_view == VIEW_FOCUS) {
        draw_focus();
        return;
    }
    unsigned long long len = engine_length_ms(), el = engine_elapsed_ms(), disp_el, disp_len;
    np_span(&disp_el, &disp_len);

    /* Another song while this screen shows: its name comes in from the side
     * the skip went to. */
    static char shown[LIB_PATH];
    static long shown_at;
    if (strcmp(shown, cur_path) != 0) {
        if (now_dir && now_cache - shown_at < 1500 && now_cache >= shown_at) {
            slide_from = now_dir * 48;
            slide_at = now_cache;
        }
        now_dir = 0;
        snprintf(shown, sizeof shown, "%s", cur_path);
    }
    shown_at = now_cache;
    int dx = now_shift = slide_offset(now_cache);

    if (opt_view == VIEW_LYRICS)
        lyr_sync();
    /* Lyrics take the room of the large title. */
    const int tall = opt_view == VIEW_LYRICS && lyr.n > 0, panel = tall ? NP_TALL : NP_PANEL;
    gfx_rect(0, 0, SCREEN_W, panel, C_SURFHI);

    /* Top row: the state as a picture, which song of how many, what is set
     * for a while (sleep, speed, A-B), the clock. */
    if (st == ENG_PLAYING) {
        for (int i = 0; i < 5; i++)
            gfx_rect(12 + i, 13 + i, 1, 9 - 2 * i, C_ON_ACC);
    } else if (st == ENG_PAUSED) {
        gfx_rect(12, 13, 2, 9, C_ON_ACC);
        gfx_rect(16, 13, 2, 9, C_ON_ACC);
    } else {
        gfx_rect(12, 14, 7, 7, C_ON_DIM);
    }
    if (cue_playing && cue_loaded && cue_track_idx >= 0)
        snprintf(line, sizeof line, "%d / %d", cue_track_idx + 1, active_cue.ntracks);
    else if (from_queue || pidx < 0)
        snprintf(line, sizeof line, "QUEUE");
    else
        snprintf(line, sizeof line, "%d / %d", pidx + 1, nplist);
    text_mid(&font_g9, 24, 0, HDR_H - 1, line, C_ON, 60);

    line[0] = '\0';
    if (sleep_mode_val == -1)
        snprintf(line, sizeof line, "SLEEP AT END");
    else if (sleep_until && sleep_fade_active)
        snprintf(line, sizeof line, "FADE %lds", (sleep_until - now_cache + 999) / 1000);
    else if (sleep_until)
        snprintf(line, sizeof line, "SLEEP %ldm", (sleep_until - now_cache + 59999) / 60000);
    else if (ab_b >= 0)
        snprintf(line, sizeof line, "A-B REPEAT");
    else if (ab_a >= 0)
        snprintf(line, sizeof line, "A SET");
    else if (engine_speed() != 100)
        snprintf(line, sizeof line, "%d.%02dx", engine_speed() / 100, engine_speed() % 100);
    text_mid_center(&font_g7, 82, 84, 0, HDR_H - 1, line, C_ON_ACC);

    draw_clock(C_ON_SOFT, C_ON, C_ON_SOFT, C_ON_ACC);

    /* The panel: 20 live bands, lyrics, cover or waves. */
    if (opt_view == VIEW_LYRICS) {
        draw_lyrics(12, 28, 216, panel - 32, el, len);
    } else if (seek_until_ms && disp_len) {
        /* Next or Prev held: where it is now, and how far that is. */
        long long d = (long long)el - seek_from_ms;
        mmss(line, sizeof line, disp_el);
        gfx_text_scaled(&font_g11, (SCREEN_W - 2 * gfx_text_width(&font_g11, line)) / 2, 82, line, C_ON, 2);
        line[0] = d < 0 ? '-' : '+';
        mmss(line + 1, sizeof line - 1, (unsigned long long)(d < 0 ? -d : d));
        text_mid_center(&font_g9, 12, 216, 92, 16, line, C_ON_ACC);
    } else if (opt_view == VIEW_COVER) {
        cover_sync();
        draw_cover(12, 28, 216, COVER_BOX, len);
    } else if (opt_view == VIEW_WAVE) {
        draw_waves(12, 28, 216, NP_PANEL - 34);
    } else {
        /* as wide as the text under the panel */
        const int plot_h = NP_PANEL - 42, base = NP_PANEL - 12, dark = ui_theme_accent != UI_ACCENT_PAPER;
        int top = 0;
        for (int b = 0; b < SPEC_BANDS; b++) {
            int bx = 12 + b * 11;
            int bh = 2 + spec_cur[b] * (plot_h - 6) / 100, ph = 2 + spec_peak[b] * (plot_h - 6) / 100;
            /* in blocks, as the volume and the line of the song */
            int full = (bh + 1) / 4;
            for (int k = 0; k < full; k++)
                gfx_rect(bx, base - 3 - k * 4, 7, 3, dark ? C_CYAN : C_ON);
            if (!full)
                gfx_rect(bx, base - 1, 7, 1, C_ON_DIM);
            if (spec_peak[b] > 4)
                gfx_rect(bx, base - 3 - (ph / 4 > full ? ph / 4 : full) * 4, 7, 3, dark ? C_ON : C_ACCENT);
            top = spec_peak[b] > top ? spec_peak[b] : top;
        }
        if (st == ENG_PAUSED && top < 40)
            gfx_text_scaled(&font_g11, (SCREEN_W - 2 * gfx_text_width(&font_g11, "Paused")) / 2, 86,
                            "Paused", C_ON_DIM, 2);
    }

    /* The song: its name large, who, and the album where there is room. */
    char title[LIB_PATH];
    track_title(title, sizeof title);
    if (tall) {
        snprintf(now_lines[0], sizeof now_lines[0], "%s", title);
        now_lines[1][0] = '\0';
        now_note[0] = '\0';
    }
    int k = now_scale = tall ? 1 : fit_title(title), two = now_lines[1][0] != '\0';
    int lh = k == 2 ? 30 : 18, th = lh * (1 + two);
    const char *art_s = track_artist();
    int album = !tall && !(k == 2 && two) && cur_tags.album[0] && strcmp(cur_tags.album, art_s) != 0;
    int y = panel + 2 + (220 - panel - 2 - th - 18 - album * 14) / 2;
    for (int i = 0; i <= two; i++) {
        if (k == 2)
            gfx_text_scaled(&font_g11, 12 + dx, y + i * lh + 25, now_lines[i], C_FG, 2);
        else
            marquee_mid(MQ_NOW, &font_g11, 12 + dx, y + i * lh, lh, now_lines[i], C_FG, 216);
    }
    y += th + 2;
    int fav = cur_path[0] && fav_index(cur_path) >= 0;
    snprintf(line, sizeof line, art_s[0] && now_note[0] ? "%s · %s" : "%s%s", art_s, now_note);
    text_mid(&font_g9, 12 + dx, y, 16, line, C_MUTED, fav ? 196 : 216);
    if (fav && !dx)
        icon_draw("heart", 217, y + 3, 1, C_GOLD);      /* as on Favourites */
    if (album)
        text_mid(&font_g7, 12 + dx, y + 16, 13, cur_tags.album, C_DIM, 216);

    /* How far it is. */
    const int by = 222, bh = 15, mid = by + bh / 2;
    int here = disp_len ? (int)(disp_el * TRAIL_N / disp_len) : -1;
    for (int i = 0; i < TRAIL_N; i++) {
        int h = trail_h(i);
        uint32_t c = i <= here ? C_ACCENT : h ? C_DIM : C_TRACK;
        if (!h)
            h = 3;
        gfx_rect(12 + i * 3, mid - h / 2, 2, h, c);
    }
    if (disp_len) {
        gfx_rect(12 + (here >= TRAIL_N ? TRAIL_N - 1 : here) * 3, by, 2, bh, C_FG);   /* where it is */
        if (ab_a >= 0 && len > 0) {
            int ax = 12 + (int)((unsigned long long)ab_a * 216ULL / len), bx = ax;
            if (ab_b > ab_a)
                bx = 12 + (int)((unsigned long long)ab_b * 216ULL / len);
            if (ax > 226)
                ax = 226;
            if (bx > 226)
                bx = 226;
            gfx_rect(ax, by - 3, 2, bh + 6, C_FG);
            if (bx > ax) {
                gfx_rect(ax, by - 3, bx - ax, 1, C_FG);
                gfx_rect(ax, by + bh + 2, bx - ax, 1, C_FG);
                gfx_rect(bx, by - 3, 2, bh + 6, C_FG);
            }
        }
        mmss(line, sizeof line, disp_len);
        text_mid_right(&font_g9, 228, by + 18, 16, line, C_MUTED);
    }
    mmss(line, sizeof line, disp_el);
    text_mid(&font_g9, 12, by + 18, 16, line, C_FG, 0);

    /* In the middle: the order when it is not the plain one, else the file. */
    rate_text(khz, sizeof khz);
    unsigned long long kbps = len && cur_size ? cur_size * 8 / len : 0;
    int order = opt_shuffle || opt_repeat != REP_OFF;
    if (order)
        snprintf(line, sizeof line, "%s%s%s", opt_shuffle ? "SHUFFLE" : "",
                 opt_shuffle && opt_repeat != REP_OFF ? " · " : "",
                 opt_repeat == REP_ONE ? "REPEAT 1" : opt_repeat != REP_OFF ? "REPEAT" : "");
    else if (hp_music)
        snprintf(line, sizeof line, "BT %s", hp.codec);
    else if (kbps >= 32 && khz[0])
        snprintf(line, sizeof line, "%s %s · %lluK", cur_codec, khz, kbps);
    else
        snprintf(line, sizeof line, "%s %s", cur_codec, khz);
    text_mid_center(&font_g7, 52, 136, by + 18, 16, line, order ? C_GOLD : C_DIM);

    /* What comes next, then the help bar. While the volume changes it is a
     * bar there too. */
    const char *nl = nq && opt_repeat != REP_ONE ? "QUEUE" : "NEXT";
    char nt[LIB_PATH];
    gfx_rect(12, 261, 216, 1, C_HAIR);
    int nx = ui_tag(&font_g7, 12, 269, 14, nl, 0) + 8;
    next_title(nt, sizeof nt);
    text_mid(&font_g9, nx, 267, 18, nt, C_FG, 228 - nx);
    volume_text(line, sizeof line);
    char hint[48];
    snprintf(hint, sizeof hint, "PLAY: %s · HOLD: CONTROLS",
             st == ENG_PLAYING ? "PAUSE" : st == ENG_PAUSED ? "RESUME" : "START");
    if (undo_ready()) {
        char at[16];
        mmss(at, sizeof at, undo.ms);
        snprintf(hint, sizeof hint, "PREV: BACK TO %s", at);
    }
    draw_help2(hint, C_MUTED, line, C_FG);
}

static void recent_row(int i, row_t *r)
{
    path_row(recent[i], r);
    r->number = 0;
}

static void top_row(int i, row_t *r)
{
    path_row(top_path(i), r);
    char l2[LIB_PATH];
    int n = plays_at(top_ids[i])->n;
    snprintf(l2, sizeof l2, "%d play%s · %.400s", n, n == 1 ? "" : "s", r->l2);
    snprintf(r->l2, sizeof r->l2, "%s", l2);
    r->number = i + 1;
}

static void search_row(int i, row_t *r)
{
    if (i < n_sgrp) {
        const char *by = s_grp[i].album ? ix(all_alb[s_grp[i].rep].rep)->albumartist : "";
        r->icon = s_grp[i].album ? "disc" : "person";
        snprintf(r->l1, sizeof r->l1, "%s", grp_name(i));
        snprintf(r->l2, sizeof r->l2, "%s%s%s · %d songs", s_grp[i].album ? "Album" : "Artist",
                 by[0] ? " · " : "", by, s_grp[i].n);
        r->right = NULL;
        r->is_dir = r->playing = r->number = 0;
        return;
    }
    i -= n_sgrp;
    const idx_track_t *t = ix(sres[i]);
    snprintf(r->l1, sizeof r->l1, "%s", t->title);
    snprintf(r->l2, sizeof r->l2, "%s · %s", t->artist, t->album);
    r->right = file_codec(t->path);
    r->is_dir = 0;
    r->playing = is_current(t->path);
    r->number = 0;
}

static void draw_recent(void)
{
    char info[64];
    snprintf(info, sizeof info, "%d SONG%s · NEWEST FIRST", nrecent, nrecent == 1 ? "" : "S");
    draw_list("HISTORY", info, "PLAY: START · HOLD: OPTIONS", nrecent, rec_cursor, &rec_top, recent_row,
              "Nothing played yet\nSongs you play show here");
}

static void draw_top(void)
{
    char info[64];
    snprintf(info, sizeof info, "%d SONG%s · MOST PLAYS FIRST", ntop, ntop == 1 ? "" : "S");
    draw_list("MOST PLAYED", info, "PLAY: START · HOLD: OPTIONS", ntop, top_cursor, &top_top, top_row,
              "Nothing counted yet\nA song counts after 30 s");
}

static void draw_search(void)
{
    if (s_focus) {
        char title[SQ_MAX + 8], info[64];
        snprintf(title, sizeof title, "“%s”", sq);
        if (s_total > nsres)
            snprintf(info, sizeof info, "FIRST %d OF %d", nsres, s_total);
        else
            snprintf(info, sizeof info, "%d SONG%s", nsres, nsres == 1 ? "" : "S");
        draw_list(title, info, s_cursor < n_sgrp ? "PLAY: OPEN · HOLD: OPTIONS" : "PLAY: START · HOLD: OPTIONS", s_rows(), s_cursor, &s_top, search_row, "No matches");
        return;
    }
    gfx_clear(C_BG);
    draw_header("SEARCH");
    char info[64];
    if (!sq_len)
        snprintf(info, sizeof info, "%s", index_busy() ? "READING TAGS…" : "ARTISTS, TITLES AND ALBUMS");
    else if (s_total)
        snprintf(info, sizeof info, "%d SONG%s", s_total, s_total == 1 ? "" : "S");
    else
        snprintf(info, sizeof info, "%s", index_busy() ? "NO MATCH YET · READING TAGS" : "NO MATCHES");
    draw_info(info, C_DIM, NULL, 0);

    draw_typed(sq_len ? sq : "", "Artist, title, album…");
    const int py = REEL_Y;
    draw_reel(py);
    int live = 0;
    for (int k = 0; k < N_PICK; k++)
        live += s_live[k];
    for (int d = -3; d <= 3; d++) {
        if (d < -((live - 1) / 2) || d > live / 2)
            continue;                 /* a few left: each once */
        int k = s_pick;
        for (int j = d; j; j += j < 0 ? 1 : -1)
            k = pick_step(k, d < 0 ? -1 : 1);
        char buf[2];
        draw_reel_key(py, d, pick_label(k, buf));
    }

    /* Preview results / quiet instructions. */
    int y = py + REEL_H + 8, bottom = list_bottom();
    if (!sq_len) {
        text_mid(&font_g9, 12, y + 4, 16, "Prev / Next: move along the letters", C_DIM, 212);
        text_mid(&font_g9, 12, y + 22, 16, "Play: add it. No accents needed", C_DIM, 212);
        text_mid(&font_g9, 12, y + 40, 16, "Letters that find nothing drop out", C_DIM, 212);
        text_mid(&font_g9, 12, y + 58, 16, "Hold Play: go to the results", C_DIM, 212);
    }
    for (int i = 0; i < s_rows() && y + ROW_H - 1 <= bottom; i++, y += ROW_H) {
        static row_t r;
        r.icon = NULL;
        search_row(i, &r);
        int w = r.icon ? 196 : 216;
        if (r.icon)
            icon_draw(r.icon, 217, y + (ROW_H - ICON_PX) / 2, 1, C_MUTED);
        text_mid(&font_g11, 12, y + ROW_1, 17, r.l1, C_FG, w);
        text_mid(&font_g9, 12, y + ROW_2, 14, r.l2, C_MUTED, w);
        gfx_rect(12, y + ROW_H - 1, 216, 1, C_HAIR);
    }
    if (mini_on())
        draw_mini();
    draw_help2("PLAY: TYPE · HOLD: RESULTS", C_MUTED, "BACK", C_FG);
}

/* The big letter while a held key runs through a sorted list. */
static void draw_jump(int letter)
{
    char s[4] = {(char)letter, 0, 0, 0};
    if (letter == 1)
        snprintf(s, sizeof s, "…");
    int w = 76, x = (SCREEN_W - w) / 2, y = LIST_Y + 56;
    gfx_rect(x - 2, y - 2, w + 4, w + 4, C_BG);
    gfx_rect(x + 3, y + 3, w, w, C_ACCENT);
    gfx_rect(x, y, w, w, C_FG);
    int nw = gfx_text_width(&font_g11, s) * 4 - 4;
    int tx = x + (w - nw) / 2;
    int ty = y + (w + 44) / 2;
    gfx_text_scaled(&font_g11, tx, ty, s, C_INK_DARK, 4);
}

static void queue_row(int i, row_t *r)
{
    char path[LIB_PATH];
    if (up_path(i, path, sizeof path) != 0)
        return;
    path_row(path, r);
    r->playing = 0;
    r->number = i + 1;
    if (i < nq)
        r->right = "ADDED";
    if (q_edit && i == q_cursor)
        r->right = "MOVE";
}

const char *ui_song_names(const char *path, int pos)
{
    static char out[2 * LIB_PATH + 4];
    char title[LIB_PATH], artist[LIB_PATH];
    song_names(path, pos, title, sizeof title, artist, sizeof artist);
    snprintf(out, sizeof out, "%s | %s", title, artist);
    return out;
}

/* The first line of the row under the cursor, on the lists of tracks. */
const char *ui_cursor_title(void)
{
    static row_t r;
    memset(&r, 0, sizeof r);
    if (mode == MODE_BROWSE && nents)
        browse_row(cursor, &r);
    else if (mode == MODE_QUEUE && up_n())
        queue_row(q_cursor, &r);
    else if (mode == MODE_FAVS && nfav)
        fav_row(fav_cursor, &r);
    return r.l1;
}

static void draw_queue(void)
{
    char info[64];
    int n = up_n();
    up_clamp();
    if (opt_repeat == REP_ONE)
        snprintf(info, sizeof info, "REPEAT ONE IS ON");
    else if (nq)
        snprintf(info, sizeof info, "%d UP NEXT · %d ADDED", n, nq);
    else
        snprintf(info, sizeof info, "%d UP NEXT%s", n, opt_shuffle ? " · SHUFFLED" : "");
    draw_list(q_edit ? "MOVE SONG" : "QUEUE", info,
              q_edit ? "PREV/NEXT: MOVE · PLAY: KEEP" : "PLAY: START · HOLD: OPTIONS", n, q_cursor, &q_top, queue_row,
              cue_playing      ? "A CUE sheet plays\nits own tracks in order"
              : next_kind == NX_FOLDER ? "The last song of this folder\nThe next folder plays after it"
              : nplist && pidx >= 0 ? "This is the last song\nTo go round: Repeat, in Controls"
                                    : "Nothing plays yet\nStart a song: the next ones show here");
}

/* The Play-hold menu: a sheet over the dimmed screen, titled with the song.
 * As much room under the last row as beside the rows. */
static void draw_menu(void)
{
    int w = 216, hdr = 28, h = hdr + menu_n * ROW1_H + 1;
    int x = (SCREEN_W - w) / 2, y = (HELP_Y - h) / 2 + come_in(menu_at, 28);
    gfx_dim(0, 0, SCREEN_W, HELP_Y);
    gfx_rect(x, y, w, h, C_SURF);
    gfx_rect(x, y, w, hdr, menu_confirm ? C_GOLD : C_FG);
    char name[LIB_PATH], title[LIB_PATH + 16];
    if (menu_group)
        snprintf(name, sizeof name, "%s", menu_path);
    else
        song_title(menu_path, name, sizeof name);
    snprintf(title, sizeof title, menu_confirm == 1 ? "Delete %s?" : "%s", name);
    text_mid(&font_g9, x + 12, y, hdr, title, C_INK_DARK, w - 24);
    for (int i = 0; i < menu_n; i++) {
        int ry = y + hdr + i * ROW1_H;
        int sel = i == menu_cursor;
        if (sel)
            ui_focus_bar(x, ry, w, ROW1_H);
        else if (i + 1 < menu_n && i + 1 != menu_cursor)
            gfx_rect(x + 12, ry + ROW1_H - 1, w - 24, 1, C_HAIR);
        text_mid(&font_g11, x + 12, ry, ROW1_H - 1, menu_label(menu_items[i]),
                 sel ? C_ON : C_SOFT, w - 24);
    }
    ui_outline(x, y, w, h, C_FG);
    draw_help("PLAY: CHOOSE");
}

/* The quick panel, over the lower part of Now Playing. */
/* A panel from the bottom: what is above it steps back, a tab with its name. */
static void panel_head(int y, const char *name)
{
    gfx_dim(0, 0, SCREEN_W, y);
    gfx_rect(0, y, SCREEN_W, SCREEN_H - y, C_SURF);
    int w = gfx_text_width(&font_g11, name) + 24;
    gfx_rect(0, y, SCREEN_W, 1, C_FG);
    gfx_rect(0, y, w, 28, C_FG);
    gfx_rect(w + 3, y, 3, 28, C_ACCENT);
    gfx_rect(0, y + 28, SCREEN_W, 1, C_FG);
    text_mid(&font_g11, 12, y, 28, name, C_INK_DARK, 0);
}

static void draw_quick(void)
{
    int y = SCREEN_H - QUICK_H + panel_offset(quick_at, QUICK_H);
    panel_head(y, "CONTROLS");
    char val[112], v[24];
    snprintf(v, sizeof v, "%d / %d", quick_cur + 1, N_QP);
    text_mid_right(&font_g7, 228, y, 28, v, C_MUTED);
    for (int k = 0; k < QP_VIS; k++) {
        int i = quick_top + k, sel = i == quick_cur;
        const char *l = quick_text(i, val, sizeof val);
        if (i == QP_SHUFFLE || i == QP_FAV)
            draw_row_switch(y + 29 + k * ROW1_H, sel, l, i == QP_FAV ? val[0] == 'Y' : val[1] == 'n');
        else
            draw_row1(y + 29 + k * ROW1_H, sel, l, val, 1);
    }
    draw_scroll(y + 29, QP_VIS * ROW1_H, quick_top, QP_VIS, N_QP);
    if (y + QUICK_H <= SCREEN_H)
        draw_help(quick_cur == QP_AB       ? (ab_a < 0   ? "PLAY: SET A"
                                              : ab_b < 0 ? "PLAY: SET B"
                                                         : "PLAY: OFF")
                  : quick_cur == QP_DELETE ? "PLAY: ASKS FIRST"
                  : quick_cur == QP_QUEUE || quick_cur == QP_RATE || quick_cur == QP_ALBUM || quick_cur == QP_LIST ? "PLAY: OPEN"
                                           : "PLAY: CHANGE");
}

/* Home before it knows anything: the same cards in the same places, so that
 * nothing jumps when the real one comes. `status` stands in the help bar. Also
 * the start-up's picture as long as there is no saved one
 * (firmware/os/rootfs/etc/v1-boot.raw). */
void ui_splash(const char *status)
{
    static const short card[6][4] = {{12, HDR_H, 216, 56}, {12, 99, 104, 62}, {124, 99, 104, 62},
                                     {12, 168, 104, 62}, {124, 168, 104, 62}, {12, 237, 216, 48}};
    style_load();
    gfx_clear(C_BG);
    blank_text(12, 14, 72);
    blank_text(202 - 26, 14, 26);
    for (int i = 0; i < 6; i++) {
        int x = card[i][0], y = card[i][1], w = card[i][2], h = card[i][3];
        ui_tile_card(x, y, w, h, 0);
        if (i == 0) {
            blank_text(x + 10, y + 23, 110);
            blank_text(x + 10, y + 39, 84);
        } else if (i == 5) {
            gfx_rect(x + 10, y + 14, 20, 20, C_GRID);
            blank_text(x + 43, y + 13, 44);
            blank_text(x + 43, y + 31, 104);
        } else {
            gfx_rect(x + 10, y + 7, 20, 20, C_GRID);
            blank_text(x + 10, y + 36, 50);
            blank_text(x + 10, y + 51, 34);
        }
    }
    char s[64];
    snprintf(s, sizeof s, "%s", status && status[0] ? status : "Starting");
    draw_help2(caps(s), C_MUTED, "", C_MUTED);
}

/* Home as the next start will find it, for the start-up to show at once
 * (firmware/os/v1-boot.c). What will have changed by then, the clock and the
 * battery, is left blank. The last thing before the player ends. */
void ui_boot_picture(void)
{
    if (cur_path[0]) {
        snprintf(resume_path, sizeof resume_path, "%s", cur_path);
        resume_ms = (unsigned long long)settings_load_int("lastpos", 0) * 1000;
    }
    engine_halt();
    cur_path[0] = toast[0] = '\0';
    menu_on = quick_on = plug_on = usbi_on = powering_off = vol_shown = hp_music = 0;
    sleep_until = sleep_mode_val = 0;
    jump_until_ms = 0;
    mode = MODE_HOME;
    home_group = -1;
    home_cursor = resume_path[0] ? 0 : 1;
    screen_on = boot_shot = 1;
    ui_draw();
    boot_shot = 0;
}

/* Keeps that picture in `path`: the pixels, then the colour of the line that the
 * start-up draws under it. Written only when it is another one. */
int ui_boot_save(const char *path)
{
    char tmp[1100];
    static unsigned char a[4096], b[4096];
    ui_boot_picture();
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (gfx_dump_raw(tmp) != 0)
        return -1;
    uint32_t c = C_ACCENT;
    unsigned v = (c >> 19 & 31) << 11 | (c >> 10 & 63) << 5 | (c >> 3 & 31);
    FILE *f = fopen(tmp, "ab"), *g;
    int bad = !f || fputc((int)(v & 255), f) == EOF || fputc((int)(v >> 8), f) == EOF;
    if (f && fclose(f) != 0)
        bad = 1;
    int same = 0;
    f = fopen(tmp, "rb");
    g = fopen(path, "rb");
    if (f && g) {
        size_t n, m;
        do {
            n = fread(a, 1, sizeof a, f);
            m = fread(b, 1, sizeof b, g);
            same = n == m && memcmp(a, b, n) == 0;
        } while (same && n);
    }
    if (f)
        fclose(f);
    if (g)
        fclose(g);
    if (bad || same) {
        unlink(tmp);
        return bad ? -1 : 0;
    }
    return rename(tmp, path);
}

/* A short message in a strip of its own at the very top, over the header:
 * nothing from the rows down is ever covered. Two small lines when it is
 * too long for one. */
static void draw_toast(void)
{
    int y = HELP_Y + come_in(toast_at, HELP_H), h = HELP_H;
    gfx_rect(0, y, SCREEN_W, h, C_SURFHI);
    gfx_rect(0, y, 4, h, C_GOLD);
    if (gfx_text_width(&font_g9, toast) <= 212) {
        text_mid(&font_g9, 12, y, h, toast, C_ON, 216);
        return;
    }
    char l1[sizeof toast];
    size_t n = gfx_text_fit(&font_g7, toast, 212);
    snprintf(l1, sizeof l1, "%.*s", (int)n, toast);
    const char *l2 = toast + n;
    while (*l2 == ' ')
        l2++;
    int m = h / 2;
    text_mid(&font_g7, 12, y + 1, m, l1, C_ON, 216);
    text_mid(&font_g7, 12, y + m, h - 1 - m, l2, C_ON, 216);
}

/* A new state is drawn at once, wherever it shows; the level moves meanwhile. */
static void usbdac_tick_ui(long now_ms)
{
    static long drawn_ms;
    static usbdac_state_t was;
    usbdac_info_t u;
    usbdac_get_info(&u);
    char msg[96], said[128];
    unsigned sec = 0;
    rw_state_t rw = rw_poll(msg, sizeof msg, &sec);
    if (rw == RW_SAVED) {
        snprintf(said, sizeof said, "Saved the last %u:%02u, in Rewind", sec / 60, sec % 60);
        hp_toast(said);
        index_start(root);               /* it is a song on the card now */
    } else if (rw == RW_FAILED) {
        hp_toast(msg);
    }
    int moving = u.state == USBDAC_PLAYING && screen_on &&
                 now_ms - drawn_ms >= (mode == MODE_DAC ? 150 : mode == MODE_HOME ? 400 : 1000);
    if (u.state == was && !moving)
        return;
    if (u.state == USBDAC_FAILED && was != u.state && mode != MODE_DAC)
        hp_toast(u.msg);
    was = u.state;
    drawn_ms = now_ms;
    dirty = 1;
}

/* The facts of a status page stand at the bottom; the state fills the rest. */
#define FACTS_Y(n) (HELP_Y - 6 - (n) * FACT_H)

/* "Last 2:14", what Play would save now. */
static void dac_kept(char *out, unsigned size)
{
    unsigned n = rw_seconds();
    if (n)
        snprintf(out, size, "Last %u:%02u", n / 60, n % 60);
    else
        snprintf(out, size, "Listening");
}

/* One side of the music in blocks, 60 dB in all, red where it nears full scale. */
#define DAC_BLOCKS 25
static void dac_side(int y, const char *side, int level)
{
    const int lit = dac_lit(level, DAC_BLOCKS), dark = ui_theme_accent != UI_ACCENT_PAPER;
    text_mid(&font_g7, 12, y, 14, side, C_ON_SOFT, 12);
    for (int i = 0; i < DAC_BLOCKS; i++)
        if (i < lit)
            gfx_rect(29 + i * 8, y, 7, 14, i >= DAC_BLOCKS - 2 ? C_WARN : dark ? C_CYAN : C_ON);
        else
            gfx_rect(29 + i * 8, y + 12, 7, 2, C_ON_DIM);
}

/* Between the panel and the facts from end on: large letters, unless it is long. */
#define DAC_PANEL 92
static void dac_title(int end, const char *big, const char *small)
{
    int y = LIST_Y + DAC_PANEL + (end - LIST_Y - DAC_PANEL - 48) / 2;
    if (gfx_text_width(&font_g11, big) <= 108)
        gfx_text_scaled(&font_g11, 12, y + 25, big, C_FG, 2);
    else
        text_mid(&font_g11, 12, y + 9, 20, big, C_FG, 216);
    text_mid(&font_g9, 12, y + 31, 16, small, C_MUTED, 216);
}

/* What comes over the cable, on Now Playing's dark panel, with its format under
 * it in large letters. A computer that sends only zeros is told apart: the V1
 * does its part then, and the fault is on the other side. */
static void dac_stream(const usbdac_info_t *u, int end)
{
    char l[48], rate[20];
    gfx_rect(0, LIST_Y, SCREEN_W, DAC_PANEL, C_SURFHI);
    dac_side(LIST_Y + 16, "L", u->level[0]);
    dac_side(LIST_Y + 40, "R", u->level[1]);
    static const char *const db[] = {"-60", "-40", "-20", "0 dB"};
    for (int i = 0; i < 4; i++) {
        int w = gfx_text_width(&font_g7, db[i]), x = 29 + i * 200 / 3;
        text_mid(&font_g7, i == 3 ? 228 - w : x, LIST_Y + 64, 14, db[i], C_ON_DIM, w);
    }
    dac_rate_text(u->rate, rate, sizeof rate);
    snprintf(l, sizeof l, "From the computer, %u bit to the DAC", u->bits ? u->bits : 24u);
    dac_title(end, u->silent ? "Silence" : rate, u->silent ? "Paused or muted on the computer?" : l);
}

static void draw_dac(void)
{
    usbdac_info_t u;
    usbdac_get_info(&u);
    gfx_clear(C_BG);
    draw_header("USB DAC");
    static const char *const name[] = {
        [USBDAC_OFF] = "OFF", [USBDAC_STARTING] = "STARTING", [USBDAC_NO_CABLE] = "NO CABLE",
        [USBDAC_WAITING] = "READY", [USBDAC_PLAYING] = "PLAYING", [USBDAC_STOPPING] = "STOPPING",
        [USBDAC_FAILED] = "FAILED"};
    const int playing = u.state == USBDAC_PLAYING, bad = u.state == USBDAC_FAILED || strstr(u.msg, "refused");
    const unsigned kept = rw_seconds();
    draw_info("SOUND FROM A COMPUTER", C_DIM, playing && u.silent ? "SILENT" : name[u.state],
              playing || bad ? C_GOLD : C_MUTED);
    const char *help = kept ? "PLAY: SAVE THE LAST MINUTES" : "HOLD BACK: HOME, IT PLAYS ON";

    /* The facts at the bottom: how loud it is always, for the keys work here. */
    int rows = playing ? 3 : u.state == USBDAC_WAITING ? 1 + !!kept : u.state == USBDAC_OFF ? 1 : 0;
    int end = rows ? FACTS_Y(rows) : HELP_Y, y = end;
    char v[48];
    if (rows) {
        volume_text(v, sizeof v);
        const int mute = engine_volume() <= 0;
        draw_fact(y, "Volume", mute ? "Muted" : v + 4, mute ? C_GOLD : C_FG);
        y += FACT_H;
    }
    if (playing) {
        snprintf(v, sizeof v, "%u", u.underruns);
        draw_fact(y, "Dropouts", u.underruns ? v : "None", u.underruns ? C_GOLD : C_FG);
        y += FACT_H;
    }
    if (rows > 1) {                      /* it stopped, but what it played can still be saved */
        dac_kept(v, sizeof v);
        draw_fact(y, "Rewind", v, C_FG);
    }

    switch (u.state) {
    case USBDAC_PLAYING:
        dac_stream(&u, end);
        break;
    case USBDAC_WAITING:
        if (bad)
            draw_state(LIST_Y, end, "dac", C_ACCENT, "It cannot play this", u.msg);
        else
            draw_state(LIST_Y, end, "dac", C_FG, "Play something there",
                       "No sound? Pick \"TempoTec V1\" in the computer's sound settings");
        break;
    case USBDAC_NO_CABLE:
        draw_state(LIST_Y, end, "plug", C_BORDER, "No cable", "Connect the V1 to a computer");
        help = "HOLD BACK: HOME";
        break;
    case USBDAC_STARTING:
        draw_state(LIST_Y, end, "dac", C_BORDER, "Starting…", "The USB link drops for a moment");
        help = "";
        break;
    case USBDAC_STOPPING:
        draw_state(LIST_Y, end, "dac", C_BORDER, "Stopping…", "The USB link drops for a moment");
        help = "";
        break;
    case USBDAC_FAILED:
        draw_state(LIST_Y, end, "dac", C_ACCENT, "It did not start", u.msg);
        help = "PLAY: TRY AGAIN";
        break;
    default:
        draw_state(LIST_Y, end, "dac", C_BORDER, "The computer plays, V1 sounds", "Play stops your music and starts it");
        help = "PLAY: START";
    }
    draw_help2(help, C_MUTED, u.state == USBDAC_WAITING || u.state == USBDAC_NO_CABLE || playing ? "BACK: STOP" : "BACK", C_FG);
}

static void draw_modem(void)
{
    if (modem_n <= 0)
        modem_load_messages();
    gfx_clear(C_BG);
    draw_header("MODEM");
    char v[64];
    snprintf(v, sizeof v, "%d / %d", modem_idx + 1, modem_n);
    draw_info("TEXT AS SOUND, OUT OF THE JACK", C_DIM, v, C_MUTED);

    /* The chosen message */
    const modem_msg_t *cur = &modem_msgs[modem_idx];
    unsigned len = (unsigned)strlen(cur->text);
    unsigned dur10 = (modem_frame_frames(len) * 10u + 24000u) / 48000u;
    draw_card(62, 64);
    text_mid(&font_g11, 22, 68, 16, cur->text, C_FG, 196);
    snprintf(v, sizeof v, "%u character%s, %u.%u s", len, len == 1 ? "" : "s", dur10 / 10u, dur10 % 10u);
    text_mid(&font_g9, 22, 87, 14, v, C_MUTED, 196);
    if (modem_tx_count > 0)
        snprintf(v, sizeof v, modem_tx_count == 1 ? "Sent once" : "Sent %u times", modem_tx_count);
    else
        snprintf(v, sizeof v, "%s", modem_from_card ? "From modem.txt on the card"
                                                    : "Put your own in modem.txt on the card");
    text_mid(&font_g7, 22, 106, 12, v, modem_tx_count > 0 ? C_GOLD : C_DIM, 196);

    int vis = TOOL_ROWS;
    for (int k = 0; k < vis && modem_top + k < modem_n; k++) {
        int i = modem_top + k;
        unsigned d = (modem_frame_frames((unsigned)strlen(modem_msgs[i].text)) * 10u + 24000u) / 48000u;
        snprintf(v, sizeof v, "%u.%u s", d / 10u, d % 10u);
        draw_row1(TOOL_Y + k * ROW1_H, i == modem_idx, modem_msgs[i].label, v, 1);
    }
    draw_scroll(TOOL_Y, vis * ROW1_H, modem_top, vis, modem_n);
    draw_help("PLAY: SEND");
}

static void draw_ir(void)
{
    if (ir_scene_page) {
        const ir_scene_t *s = &ir_scenes[ir_scene_cursor];
        gfx_clear(C_BG);
        draw_header("AV SCENES");
        draw_info("TV AND PROJECTOR COMMANDS", C_DIM, "IR", C_MUTED);
        draw_card(62, 64);
        text_mid(&font_g11, 22, 68, 14, s->name, C_FG, 196);
        for (int i = 0; i < s->count; i++) {
            char step[40];
            snprintf(step, sizeof step, "%d. %s", i + 1, s->keys[i]);
            text_mid(&font_g7, 22, 85 + i * 12, 12, step, C_MUTED, 196);
        }
        for (int i = 0; i < IR_SCENE_N; i++)
            draw_row1(TOOL_Y + i * ROW1_H, i == ir_scene_cursor, ir_scenes[i].name, "", 1);
        draw_help("PLAY: SEND SCENE");
        return;
    }
    v1_ir_preset_t p_buf;
    const v1_ir_preset_t *p = ir_get_preset_any(ir_preset_idx, &p_buf) ? &p_buf : NULL;
    char v[64];
    gfx_clear(C_BG);
    draw_header("IR BLASTER");
    snprintf(v, sizeof v, "%d CODES", ir_count_in_cat_all(ir_cat));
    draw_info("AN IR LED IN THE JACK", C_DIM, v, C_MUTED);

    /* The chosen code: its name, its bursts of light, and what it is */
    draw_card(62, 64);
    if (p) {
        int nx = 218;
        if (ir_tx_count > 0) {
            snprintf(v, sizeof v, "SENT %u", ir_tx_count);
            nx = text_mid_right(&font_g7, 218, 68, 14, v, C_GOLD);
        }
        text_mid(&font_g11, 22, 68, 14, p->name, C_FG, nx - 30);

        uint8_t env[32];
        v1_ir_burst_envelope(p, env, 32u);
        for (int i = 0; i < 32; i++) {
            int h = env[i] * 16 / 100;
            if (h < 1)
                h = 1;
            gfx_rect(22 + i * 6 + i / 8, 104 - h, 4, h, C_BLUE);
        }

        snprintf(v, sizeof v, p->proto == V1_IR_NEC_EXT ? "%s %04X %02X, %u kHz" : "%s %02X %02X, %u kHz",
                 v1_ir_proto_name(p->proto),
                 (unsigned)(p->proto == V1_IR_NEC_EXT ? p->address : p->address & 0xFFu),
                 (unsigned)p->command, p->optical_hz / 1000u);
        text_mid(&font_g7, 22, 109, 12, v, C_MUTED, 196);
    }

    /* The kind, the sound rate, the sweep, then the codes */
    int total = ir_total_rows(), vis = TOOL_ROWS;
    for (int k = 0; k < vis && ir_top + k < total; k++) {
        int i = ir_top + k;
        char name[32] = "", val[28] = "";
        if (i == ir_scene_row()) {
            snprintf(name, sizeof name, "AV scenes");
            snprintf(val, sizeof val, "%d scenes", IR_SCENE_N);
        } else if (i == 0) {
            snprintf(name, sizeof name, "Codes for");
            snprintf(val, sizeof val, "%s", ir_cat_text());
        } else if (i == 1) {
            snprintf(name, sizeof name, "Sound rate");
            snprintf(val, sizeof val, "%u kHz", ir_rate / 1000u);
        } else if (i == 2) {
            snprintf(name, sizeof name, "Try every power key");
            snprintf(val, sizeof val, "%d", v1_ir_sweep_power_indices(ir_cat, NULL, 0));
        } else {
            v1_ir_preset_t pr;
            if (ir_get_preset_any(ir_index_in_cat_all(ir_cat, i - 3), &pr)) {
                snprintf(name, sizeof name, "%s", pr.name);
                snprintf(val, sizeof val, "%s", pr.category == V1_IR_CAT_PROJ ? "Projector" : "TV");
            }
        }
        draw_row1(TOOL_Y + k * ROW1_H, i == ir_cursor, name, val, 1);
    }
    draw_scroll(TOOL_Y, vis * ROW1_H, ir_top, vis, total);
    draw_help(ir_cursor == ir_scene_row() ? "PLAY: OPEN SCENES" : ir_cursor < 2 ? "PLAY: CHANGE" : ir_cursor == 2 ? "PLAY: SEND THEM ALL" : "PLAY: SEND");
}

static void draw_siggen(void)
{
    int running = 0;
    v1_sig_wave_t w;
    int f_idx, inv, lv_idx;
    pthread_mutex_lock(&sig_mu);
    running = sig_running;
    w = sig_wave;
    f_idx = sig_freq_idx;
    inv = sig_invert_r;
    lv_idx = sig_level_idx;
    pthread_mutex_unlock(&sig_mu);

    gfx_clear(C_BG);
    draw_header("SIGNAL GEN");
    draw_info("TEST TONES, OUT OF THE JACK", C_DIM, running ? "PLAYING" : "OFF", running ? C_GOLD : C_MUTED);

    /* Two waves of what comes out: the left ear in ink, the right in red when
     * it differs. Each step is joined to the last, so an edge is a line. */
    draw_card(62, 64);
    {
        v1_siggen_t g;
        v1_siggen_init(&g, w, 48000u, w == V1_SIG_SWEEP ? 440u : 1500u, 24000);
        v1_siggen_set_phase_invert(&g, inv);
        if (w == V1_SIG_SWEEP)
            v1_siggen_set_sweep(&g, 400u, 10000u, 2u);
        int16_t buf[98 * 2];
        v1_siggen_fill(&g, buf, 98u);
        int mid_y = 94, last[2] = {0, 0};
        gfx_rect(22, mid_y, 196, 1, C_TRACK);
        for (int i = 0; i < 98; i++) {
            for (int c = 0; c < 2; c++) {
                if (c == 0 ? inv == 3 : inv != 1 && inv != 3)
                    continue;
                int y = mid_y - buf[i * 2 + c] * 24 / 24000;
                int y0 = i ? last[c] : y;
                int a = y < y0 ? y : y0, b = y < y0 ? y0 : y;
                gfx_rect(22 + i * 2, a, 2, b - a + 2, c ? C_GOLD : C_CYAN);
                last[c] = y;
            }
        }
    }

    static const char *const sides[4] = {"Both the same", "Right flipped", "Left only", "Right only"};
    static const char *const labels[5] = {"Wave", "Frequency", "Sides", "Level", "Tone"};
    char vals[4][24];
    snprintf(vals[0], sizeof vals[0], "%s", sig_wave_names[w]);
    if (w == V1_SIG_SWEEP)
        snprintf(vals[1], sizeof vals[1], "20 Hz to 20 kHz");
    else if (w == V1_SIG_PINK)
        snprintf(vals[1], sizeof vals[1], "All of them");
    else
        snprintf(vals[1], sizeof vals[1], "%u Hz", sig_freqs[f_idx]);
    snprintf(vals[2], sizeof vals[2], "%s", sides[inv & 3]);
    snprintf(vals[3], sizeof vals[3], "%s", sig_level_names[lv_idx]);
    for (int i = 0; i < 4; i++)
        draw_row1(TOOL_Y + i * ROW1_H, i == sig_cursor, labels[i], vals[i], 1);
    draw_row_switch(TOOL_Y + 4 * ROW1_H, sig_cursor == 4, labels[4], running);

    draw_help2(sig_cursor == 4 ? (running ? "PLAY: STOP" : "PLAY: START") : "PLAY: CHANGE", C_MUTED,
               running ? "BACK: STOP" : "BACK", C_FG);
}

static void draw_vault(void)
{
    if (vault_n <= 0)
        vault_load_entries();
    int code = 0, rem = 30, synced = 1;
    vault_compute(vault_idx, &code, &rem, &synced);

    gfx_clear(C_BG);
    draw_header("2FA VAULT");
    char v[44];
    snprintf(v, sizeof v, "%d / %d", vault_idx + 1, vault_n);
    draw_info(!vault_from_card ? "SAMPLES: SEE LOGINS.TXT IN THE GUIDE"
              : vault_qr       ? "SCAN IT WITH A PHONE"
              : safe_count()   ? "KEPT ON THE V1"
                               : "ON THE CARD", C_DIM, v, C_MUTED);

    const v1_vault_entry_t *e = &vault_entries[vault_idx];
    if (vault_qr) {
        uint8_t mods[V1_QR_SIZE * V1_QR_SIZE];
        int sz = v1_qr_encode(e->qr_payload, mods);
        int cell = 4;
        int quiet = 20; /* 5-module pure-white quiet zone (>= ISO/IEC 18004 4-module spec) */
        int box = V1_QR_SIZE * cell + quiet * 2; /* 156x156 px */
        int ox = (SCREEN_W - box) / 2;           /* x = 42..198 */
        int oy = 62;                             /* y = 62..218 */
        gfx_rect(ox, oy, box, box, 0xFFFFFFu);
        ui_outline(ox - 1, oy - 1, box + 2, box + 2, C_BORDER);
        if (sz == V1_QR_SIZE) {
            for (int y = 0; y < V1_QR_SIZE; y++) {
                for (int x = 0; x < V1_QR_SIZE; x++) {
                    if (mods[y * V1_QR_SIZE + x])
                        gfx_rect(ox + quiet + x * cell, oy + quiet + y * cell, cell, cell, 0x000000u);
                }
            }
        } else {
            text_mid_center(&font_g9, ox + 8, box - 16, oy + box / 2 - 8, 16,
                            "Too long for a QR", 0x000000u);
        }
        text_mid_center(&font_g11, 12, 216, 234, 18, e->qr_title, C_FG);
        text_mid_center(&font_g9, 12, 216, 254, 16, e->label, C_MUTED);
        draw_help("PLAY: BACK TO THE CODE");
        return;
    }

    vault_drawn_sec = vault_now_sec();

    /* The chosen account: whose it is, the code, how long it still holds */
    const ks_entry_t *lg = &vault_login[vault_idx];
    int late = synced && rem <= 5, has = lg->secret[0] != '\0';
    draw_card(62, 88);
    int rx = 218;
    if (synced && has) {
        snprintf(v, sizeof v, "%d s", rem);
        rx = text_mid_right(&font_g9, 218, 69, 14, v, late ? C_GOLD : C_MUTED);
    }
    text_mid(&font_g9, 22, 69, 14, e->label, C_FG, rx - 32);
    if (!has) {
        gfx_text_scaled(&font_g11, 22, 115, "••••••", C_FG, 2);
    } else {
        if (synced)
            snprintf(v, sizeof v, "%03d %03d", code / 1000, code % 1000);
        gfx_text_scaled(&font_g11, 22, 115, synced ? v : "--- ---", synced ? C_FG : C_DIM, 2);
        if (synced) {
            gfx_rect(22, 124, 196, 4, C_TRACK);
            gfx_rect(22, 124, 196 * rem / 30, 4, late ? C_GOLD : C_BLUE);
        }
    }
    /* What Play does now, and whether the computer would get it */
    char stp[48], ln[80];
    uk_state_t uk = uk_state();
    ks_step_name(lg, vault_step, stp, sizeof stp);
    if (has && !synced)
        snprintf(ln, sizeof ln, "Join Wi-Fi to set the clock");
    else if (vault_due)
        snprintf(ln, sizeof ln, "Waits for the next code");
    else if (uk == UK_TYPING)
        snprintf(ln, sizeof ln, "Typing…");
    else if (ks_steps(lg) > 1)
        snprintf(ln, sizeof ln, "Play types %d of %d: %s", vault_step + 1, ks_steps(lg), stp);
    else
        snprintf(ln, sizeof ln, "Play types: %s", stp);
    text_mid(&font_g7, 22, 132, 12, ln, (has && !synced) || vault_due || uk == UK_TYPING ? C_GOLD : C_MUTED, 196);

    /* The accounts, a window of four */
    int vis = vault_n < 4 ? vault_n : 4;
    int top = vault_idx - 1;
    if (top > vault_n - vis)
        top = vault_n - vis;
    if (top < 0)
        top = 0;
    for (int row = 0; row < vis; row++) {
        int i = top + row, c = 0;
        if (!vault_login[i].secret[0]) {
            snprintf(v, sizeof v, "%.24s", vault_login[i].user);
        } else if (synced) {
            vault_compute(i, &c, NULL, NULL);
            snprintf(v, sizeof v, "%03d %03d", c / 1000, c % 1000);
        } else {
            snprintf(v, sizeof v, "-");
        }
        draw_row1(156 + row * ROW1_H, i == vault_idx, vault_entries[i].label, v, 1);
    }
    draw_scroll(156, vis * ROW1_H, top, vis, vault_n);
    draw_help(uk == UK_STARTING ? "GETTING READY TO TYPE… · HOLD: MORE" : "PLAY: TYPE IT · HOLD: MORE");
}

static void draw_txt(void)
{
    char l[256];
    int at = txt_pages[txt_page], y = LIST_Y + 5;
    for (int i = 0; i < TXT_ROWS && at < txt_len; i++, y += TXT_ROW_H) {
        at = txt_line(at, l, sizeof l);
        text_mid(&font_g9, 12, y, TXT_ROW_H, l, C_FG, 214);
    }
    if (txt_page || at < txt_len)
        draw_scroll(LIST_Y, HELP_Y - LIST_Y, txt_pages[txt_page], at - txt_pages[txt_page], txt_len);
    draw_help(txt_page || at < txt_len ? "PREV / NEXT: PAGE · PLAY: BYTES" : "PLAY: BYTES");
}

static void draw_hex(void)
{
    char v[64], sz[24];
    gfx_clear(C_BG);
    draw_header("FILE");
    if (hex_size < 1024)
        snprintf(sz, sizeof sz, "%u B", (unsigned)hex_size);
    else
        v1_sys_format_kb(hex_size / 1024, sz, sizeof sz);
    draw_info_name(base_name(hex_path), sz, C_MUTED);
    if (txt_on) {
        draw_txt();
        return;
    }

    /* 6 rows of 8 bytes: where, the bytes, the letters. Each in its column. */
    const int foot = 66 + 6 * 18 + 2;
    draw_card(62, foot + 20 - 62);
    if (!hex_buf_len)
        text_mid_center(&font_g9, 18, 204, 66, 6 * 18, hex_bad ? "Cannot read it" : "It is empty", C_MUTED);
    for (int row = 0; row < 6; row++) {
        size_t pos = (size_t)row * 8u;
        int y = 66 + row * 18;
        if (pos >= hex_buf_len)
            break;
        snprintf(v, sizeof v, "%04X", (unsigned)((hex_offset + pos) & 0xFFFFu));
        text_mid(&font_g7, 18, y, 18, v, C_DIM, 0);
        for (size_t k = 0; k < 8u && pos + k < hex_buf_len; k++) {
            uint8_t b = hex_buf[pos + k];
            snprintf(v, sizeof v, "%02X", (unsigned)b);
            text_mid(&font_g7, 48 + (int)k * 14 + (k > 3 ? 3 : 0), y, 18, v, C_FG, 0);
            snprintf(v, sizeof v, "%c", b >= 0x20 && b <= 0x7E ? (char)b : '.');
            text_mid_center(&font_g7, 167 + (int)k * 7, 7, y, 18, v, C_MUTED);
        }
    }
    gfx_rect(18, foot, 204, 1, C_HAIR);
    snprintf(v, sizeof v, "Bytes %llu to %llu of %llu", hex_size ? hex_offset + 1 : 0,
             hex_offset + hex_buf_len, hex_size);
    text_mid(&font_g7, 18, foot + 2, 18, v, C_MUTED, 204);

    draw_head(foot + 28, "SHA-256");
    if (hex_sha256[0]) {
        for (int k = 0; k < 8; k++) {         /* two lines of four groups of eight */
            snprintf(v, sizeof v, "%.8s", hex_sha256 + k * 8);
            text_mid(&font_g9, 12 + k % 4 * 56, foot + 46 + k / 4 * 17, 16, v, C_FG, 0);
        }
    } else if (hex_f) {
        snprintf(v, sizeof v, "%d%%", hex_size ? (int)(hex_done * 100 / hex_size) : 0);
        fact_at(12, 228, foot + 46, 18, "Reading all of it", v, C_FG);
        draw_share(12, foot + 68, 216, hex_done, hex_size);
    } else {
        text_mid(&font_g9, 12, foot + 46, 16, "Tells one copy from another", C_MUTED, 216);
    }
    draw_help(txt ? "PREV / NEXT: MOVE · PLAY: TEXT" : hex_f ? "PLAY: STOP" : hex_sha256[0] ? "PREV / NEXT: MOVE" : "PREV / NEXT: MOVE · PLAY: CHECK");
}

static void cue_row(int i, row_t *r)
{
    static char at[20];
    const cue_track_t *t = &active_cue.tracks[i];
    memset(r, 0, sizeof *r);
    if (t->title[0])
        snprintf(r->l1, sizeof r->l1, "%s", t->title);
    else
        snprintf(r->l1, sizeof r->l1, "Track %d", t->number);
    snprintf(r->l2, sizeof r->l2, "%s", t->performer);
    mmss(at, sizeof at, t->start_ms);
    r->right = at;
    r->playing = cue_playing && cue_track_idx == i && is_current(cur_path);
    r->number = t->number;
}

static void draw_cue(void)
{
    char info[64];
    int n = active_cue.ntracks;
    snprintf(info, sizeof info, "%d TRACK%s IN ONE FILE", n, n == 1 ? "" : "S");
    draw_list(active_cue.title[0] ? active_cue.title : "CUE ALBUM", info, "PLAY: START", n, cue_cursor,
              &cue_top, cue_row, "No tracks in this sheet");
}

static void fmt_iso_size(uint64_t bytes, char *out, size_t cap)
{
    if (bytes >= 1048576ULL)
        snprintf(out, cap, "%.1f MB", (double)bytes / 1048576.0);
    else if (bytes >= 1024ULL)
        snprintf(out, cap, "%.0f KB", (double)bytes / 1024.0);
    else
        snprintf(out, cap, "%llu B", (unsigned long long)bytes);
}

static const char *net_probe_text(v1_net_probe_status_t st)
{
    switch (st) {
    case V1_PROBE_OPEN:    return "It answers";
    case V1_PROBE_REFUSED: return "It is there, port closed";
    case V1_PROBE_TIMEOUT: return "No answer";
    case V1_PROBE_UNREACH: return "No way to it";
    case V1_PROBE_INVALID: return "Not an address";
    default:               return "Not tried yet";
    }
}

static void draw_netdiag(void)
{
    static const char *const tabs[3] = {"THIS V1", "NEIGHBOURS", "REACH"};
    char v[64];
    gfx_clear(C_BG);
    draw_header("NET DIAG");
    draw_tabs(tabs, 3, net_view);

    int y = LIST_Y;
    if (net_view == 0) {
        int up = net_snap.primary_ip[0] != '\0';
        draw_fact(y, "Address", up ? net_snap.primary_ip : "Not on a network", up ? C_FG : C_DIM);
        draw_fact(y + FACT_H, "Router", net_snap.default_gw[0] ? net_snap.default_gw : "None",
                  net_snap.default_gw[0] ? C_FG : C_DIM);
        y += 2 * FACT_H;
        for (int i = 0, k = 0; i < net_snap.n_ifaces && k < 3; i++) {
            const v1_net_iface_t *inf = &net_snap.ifaces[i];
            if (inf->loopback)
                continue;
            if (!k++) {
                draw_head(y, "INTERFACES");
                y += HEAD_H;
            }
            draw_fact(y, inf->name, inf->up ? inf->ip : "Down", inf->up ? C_FG : C_DIM);
            y += FACT_H;
        }
        if (net_snap.n_routes > 0) {
            draw_head(y, "ROUTES");
            y += HEAD_H;
        }
        for (int i = 0; i < net_snap.n_routes && y + FACT_H <= HELP_Y; i++, y += FACT_H) {
            const v1_net_route_t *r = &net_snap.routes[i];
            if (r->is_default)
                snprintf(v, sizeof v, "%s, %s", r->gateway, r->iface);
            else
                snprintf(v, sizeof v, "%s", r->iface);
            draw_fact(y, r->is_default ? "Everything else" : r->dest, v, C_FG);
        }
    } else if (net_view == 1) {
        if (net_snap.n_arp == 0)
            draw_none(LIST_Y, "Nobody seen yet", "Reach something first, then look here");
        for (int i = 0; i < net_snap.n_arp && i < 5; i++) {
            const v1_net_arp_t *a = &net_snap.arp[i];
            snprintf(v, sizeof v, "%s · %s", a->mac, a->iface);
            draw_row2(LIST_Y + i * ROW_H, 0, a->ip, v, C_MUTED, a->state, C_MUTED);
        }
    } else {
        const v1_net_probe_t *pr = &net_snap.last_probe;
        draw_fact(y, "Where", net_active_target(), C_FG);
        snprintf(v, sizeof v, "%u", (unsigned)net_preset_ports[net_port_idx]);
        draw_fact(y + FACT_H, "Port", v, C_FG);

        y += 2 * FACT_H + 6;
        draw_card(y, 88);
        if (pr->rtt_us > 0)
            snprintf(v, sizeof v, "%.1f ms", (double)pr->rtt_us / 1000.0);
        else
            snprintf(v, sizeof v, "- ms");
        gfx_text_scaled(&font_g11, 22, y + 36, v, pr->reachable ? C_FG : C_DIM, 2);
        text_mid(&font_g9, 22, y + 46, 16, net_probe_text(pr->status),
                 pr->status == V1_PROBE_IDLE ? C_MUTED : pr->reachable ? C_FG : C_WARN, 196);
        if (pr->status != V1_PROBE_IDLE) {
            if (pr->is_ping)
                snprintf(v, sizeof v, "Ping to %s", pr->host);
            else
                snprintf(v, sizeof v, "%s, port %u", pr->host, (unsigned)pr->port);
            text_mid(&font_g7, 22, y + 65, 14, v, C_MUTED, 196);
        }
    }

    if (net_view == 2)
        draw_help("PLAY: TRY · HOLD: WHERE, PORT");
    else
        draw_help2(net_exported ? "SAVED TO NETDIAG.TXT" : "PLAY: REFRESH · HOLD: SAVE",
                   net_exported ? C_GOLD : C_MUTED, "BACK", C_FG);
}

/* A figure of the whole machine with its bar under it, METER_H high. */
#define METER_H 32
static int draw_meter(int y, const char *label, const char *value,
                      unsigned long long used, unsigned long long total)
{
    if (!total) {                      /* no bar: a plain fact */
        draw_fact(y, label, value, C_DIM);
        return FACT_H;
    }
    fact_at(12, 228, y, 20, label, value, C_FG);
    draw_share(12, y + 22, 216, used, total);
    return METER_H + 4;
}

/* "3 d 4 h", "5 h", "12 min" */
static void span_text(long sec, char *out, size_t cap)
{
    long m = sec / 60;
    if (m >= 24 * 60)
        snprintf(out, cap, "%ld d %ld h", m / 1440, m % 1440 / 60);
    else
        battlog_time(m, out, (unsigned)cap);
}

static int sys_mem_pct(void)
{
    unsigned long long avail = sys_info.mem_avail_kb ? sys_info.mem_avail_kb : sys_info.mem_free_kb;
    return sys_info.mem_total_kb > avail ? (int)((sys_info.mem_total_kb - avail) * 100 / sys_info.mem_total_kb) : -1;
}

/* The supply that measures something (axp_battery reports 0 V). */
static const v1_sys_supply_t *sys_cell(void)
{
    for (int i = 0; i < sys_info.n_supplies; i++)
        if (sys_info.supplies[i].voltage_uv > 0)
            return &sys_info.supplies[i];
    return NULL;
}

/* Half the width: a figure in percent and its bar. */
static void sys_gauge(int x, const char *label, int pct)
{
    char v[16];
    snprintf(v, sizeof v, pct < 0 ? "-" : "%d%%", pct);
    fact_at(x, x + 102, 60, 20, label, v, pct >= 90 ? C_GOLD : C_FG);
    draw_share(x, 82, 102, (unsigned long long)(pct > 0 ? pct : 0), 100);
}

/* The processor and the memory over the last two hours, 72 high. */
static void draw_sys_hours(int gy)
{
    static bb_sample_t h[BB_HIST_LEN];
    int n = bb_get_samples(diag_blackbox(), h, BB_HIST_LEN), gh = 56;
    gfx_rect(12, gy, 216, gh, C_WELL);
    for (int i = 1; i < 4; i++)
        gfx_rect(12, gy + gh * i / 4, 216, 1, C_GRID);
    if (n > 108) {
        memmove(h, h + n - 108, 108 * sizeof h[0]);
        n = 108;
    }
    for (int i = 0; i < n; i++) {
        int x = 228 - (n - i) * 2, c = h[i].cpu_pct * (gh - 2) / 100, m = h[i].mem_pct * (gh - 2) / 100;
        gfx_rect(x, gy + gh - c, 2, c, C_TRACK);
        gfx_rect(x, gy + gh - c - 1, 2, 2, C_FG);
        gfx_rect(x, gy + gh - m - 1, 2, 2, C_GOLD);
    }
    if (!n)
        text_mid_center(&font_g9, 12, 216, gy, gh, "One reading a minute", C_MUTED);
    text_mid(&font_g7, 12, gy + gh + 3, 14, "CPU", C_FG, 60);
    text_mid(&font_g7, 40, gy + gh + 3, 14, "MEMORY", C_GOLD, 60);
    text_mid_right(&font_g7, 228, gy + gh + 3, 14, "LAST 2 HOURS", C_DIM);
}

static void draw_sys_now(void)
{
    char v[64], t[32];
    const v1_sys_supply_t *cell = sys_cell();
    if (sys_info.uptime_s) {
        span_text((long)sys_info.uptime_s, t, sizeof t);
        snprintf(v, sizeof v, "RUNNING FOR %s", t);
    } else {
        snprintf(v, sizeof v, "HOW IT IS NOW");
    }
    t[0] = '\0';
    if (cell && cell->temp_dc != V1_SYS_NA && cell->temp_dc > 0)
        snprintf(t, sizeof t, "%d.%d °C", cell->temp_dc / 10, cell->temp_dc % 10);
    draw_info(caps(v), C_MUTED, t, C_DIM);
    sys_gauge(12, "CPU", sys_cpu);
    sys_gauge(126, "Memory", sys_mem_pct());

    draw_sys_hours(98);
    for (int i = SYS_PAST; i < N_SYS; i++) {
        v[0] = '\0';
        if (i == SYS_PAST && sys_nev) {
            snprintf(v, sizeof v, "%.40s", sys_ev[0].text);
        } else if (i == SYS_CARD && stor_total_kb) {
            v1_sys_format_kb(stor_free_kb, t, sizeof t);
            snprintf(v, sizeof v, "%s free", t);
        } else if (i == SYS_PROGRAMS) {
            snprintf(v, sizeof v, "%d", sys_info.n_procs_total);
        } else if (i == SYS_MACHINE && cell) {
            snprintf(v, sizeof v, "%d.%02d V", cell->voltage_uv / 1000000, cell->voltage_uv / 10000 % 100);
        }
        snprintf(v + strlen(v), sizeof v - strlen(v), "%s›", v[0] ? " " : "");
        draw_row1(180 + (i - 1) * ROW1_H, i == sys_row, sys_names[i], v, 1);
    }
    draw_help("PLAY: OPEN");
}

/* The events, crashes and sound breaks in red. */
static void draw_sys_past(void)
{
    char v[48];
    int y = LIST_Y;
    snprintf(v, sizeof v, "%d EVENT%s", sys_nev, sys_nev == 1 ? "" : "S");
    draw_info("NEWEST FIRST", C_MUTED, v, C_DIM);
    if (!sys_nev)
        draw_none(y, "Nothing yet", "Wi-Fi, Bluetooth, cables, crashes come here");
    long t0 = (long)time(NULL);
    for (int i = sys_top; i < sys_nev && i < sys_top + SYS_PAST_ROWS; i++, y += FACT_H) {
        const bb_event_t *e = &sys_ev[i];
        long ago = t0 - e->unix_ts;
        v[0] = '\0';
        if (e->unix_ts > 0 && ago >= 0 && ago < 60)
            snprintf(v, sizeof v, "now");
        else if (e->unix_ts > 0 && ago >= 0)
            span_text(ago, v, sizeof v);
        text_mid_right(&font_g9, 226, y, FACT_H - 1, v, C_MUTED);
        char what[sizeof e->text];                   /* "crash: ..." comes from a signal handler */
        snprintf(what, sizeof what, "%s", e->text);
        if (what[0] >= 'a' && what[0] <= 'z')
            what[0] = (char)(what[0] - 32);
        text_mid(&font_g9, 12, y, FACT_H - 1, what, e->kind == BB_EV_CRASH || e->kind == BB_EV_AUDIO ? C_GOLD : C_FG,
                 206 - gfx_text_width(&font_g9, v));
        gfx_rect(12, y + FACT_H - 1, 214, 1, C_HAIR);
    }
}

static void draw_sys_machine(void)
{
    const blackbox_t *bb = diag_blackbox();
    char a[24], b[24], v[64];
    int y = LIST_Y;
    draw_info("WHAT IT IS, AND ITS RECORDS", C_MUTED, "1 / 3", C_DIM);
    draw_fact(y, "Kernel", sys_info.kernel[0] ? sys_info.kernel : "Unknown", C_FG);
    snprintf(v, sizeof v, "%d", sys_info.ncpus);
    draw_fact(y += FACT_H, "Processor cores", sys_info.ncpus > 0 ? v : "Unknown", C_FG);
    snprintf(v, sizeof v, "%u.%02u, %u.%02u, %u.%02u",
             sys_info.load_x100[0] / 100, sys_info.load_x100[0] % 100,
             sys_info.load_x100[1] / 100, sys_info.load_x100[1] % 100,
             sys_info.load_x100[2] / 100, sys_info.load_x100[2] % 100);
    draw_fact(y += FACT_H, "Load, 1 5 15 min", v, C_FG);
    snprintf(v, sizeof v, "%u.%u s", bb->boot_ms / 1000, bb->boot_ms / 100 % 10);
    draw_fact(y += FACT_H, "Last start took", bb->boot_ms ? v : "Unknown", C_FG);
    snprintf(v, sizeof v, "%d%%, memory %d%%", bb->peak_cpu, bb->peak_mem);
    draw_fact(y += FACT_H, "Busiest seen", bb->hist_count ? v : "Unknown", C_FG);
    snprintf(v, sizeof v, "%u, sound breaks %u", bb->crash_count, bb->audio_count);
    draw_fact(y += FACT_H, "Crashes", v, bb->crash_count ? C_GOLD : C_FG);
    y += FACT_H;

    unsigned long long avail = sys_info.mem_avail_kb ? sys_info.mem_avail_kb : sys_info.mem_free_kb;
    unsigned long long used = sys_info.mem_total_kb > avail ? sys_info.mem_total_kb - avail : 0;
    v1_sys_format_kb(used, a, sizeof a);
    v1_sys_format_kb(sys_info.mem_total_kb, b, sizeof b);
    snprintf(v, sizeof v, "%s of %s", a, b);
    y += draw_meter(y, "Memory", sys_info.mem_total_kb ? v : "Unknown", used, sys_info.mem_total_kb);
    used = sys_info.swap_total_kb > sys_info.swap_free_kb ? sys_info.swap_total_kb - sys_info.swap_free_kb : 0;
    v1_sys_format_kb(used, a, sizeof a);
    v1_sys_format_kb(sys_info.swap_total_kb, b, sizeof b);
    snprintf(v, sizeof v, "%s of %s", a, b);
    (void)draw_meter(y, "Swap", sys_info.swap_total_kb ? v : "None", used, sys_info.swap_total_kb);
}

static void draw_sysinfo(void)
{
    gfx_clear(C_BG);
    char a[24], b[24], v[64];
    snprintf(v, sizeof v, "%s", sys_names[sys_view]);
    draw_header(caps(v));
    if (sys_view == SYS_NOW) {
        draw_sys_now();
        return;
    }
    int y = LIST_Y + 4, n = sysinfo_rows(), page_n = sysinfo_page();
    if (sys_view == SYS_PAST) {
        draw_sys_past();
    } else if (sys_view == SYS_MACHINE) {
        draw_sys_machine();
    } else if (sys_view == SYS_DISKS) {
        snprintf(v, sizeof v, "DISKS: %d MOUNTED", n);
        draw_info(v, C_MUTED, "2 / 3", C_DIM);
        if (n == 0)
            draw_none(LIST_Y, "No disks to show", NULL);
        for (int i = sys_top; i < n && i < sys_top + SYS_LIST_ROWS; i++, y += SYS_ROW_H) {
            const v1_sys_mount_t *m = &sys_info.mounts[i];
            v1_sys_format_kb(m->free_kb, a, sizeof a);
            v1_sys_format_kb(m->total_kb, b, sizeof b);
            snprintf(v, sizeof v, m->total_kb ? "%s free of %s" : "Takes no room", a, b);
            draw_row2(y, 0, m->mount, v, C_MUTED, m->readonly ? "READ-ONLY" : m->fstype, C_DIM);
            if (m->total_kb > 0) {
                unsigned long long used = m->total_kb > m->free_kb ? m->total_kb - m->free_kb : 0;
                gfx_rect(12, y + ROW_H - 2, (int)(used * 216ULL / m->total_kb), 2, C_BLUE);
            }
        }
    } else if (sys_view == SYS_POWER) {
        draw_info("POWER, AS THE CHIP REPORTS IT", C_MUTED, "3 / 3", C_DIM);
        if (n == 0)
            draw_none(LIST_Y, "No power figures", "This machine does not report them");
        for (int i = sys_top; i < n && i < sys_top + SYS_POWER_ROWS; i++, y += 70) {
            const v1_sys_supply_t *sp = &sys_info.supplies[i];
            char st[48], ms[64];
            v1_sys_supply_lines(sp, st, sizeof st, ms, sizeof ms);
            int rx = text_mid_right(&font_g7, 228, y + 4, 16, sp->type, C_DIM);
            text_mid(&font_g11, 12, y + 4, 16, sp->name, C_FG, rx - 24);
            text_mid(&font_g9, 12, y + 24, 14, st, C_FG, 216);
            text_mid(&font_g9, 12, y + 42, 14, ms, C_MUTED, 216);
            gfx_rect(12, y + 64, 216, 1, C_HAIR);
        }
    } else {
        snprintf(v, sizeof v, "%d RUNNING, BIGGEST FIRST", sys_info.n_procs_total);
        draw_info(v, C_MUTED, "", C_DIM);
        if (n == 0)
            draw_none(LIST_Y, "No programs to show", NULL);
        for (int i = sys_top; i < n && i < sys_top + SYS_LIST_ROWS; i++, y += SYS_ROW_H) {
            const v1_sys_proc_t *pr = &sys_info.procs[i];
            v1_sys_format_kb(pr->rss_kb, a, sizeof a);
            snprintf(v, sizeof v, "Number %d, %s", pr->pid,
                     pr->state == 'R' ? "working" : pr->state == 'Z' ? "ended" : pr->state == 'T' ? "stopped"
                     : pr->state == 'D' ? "waiting for the disk" : "asleep");
            draw_row2(y, 0, pr->name, v, C_MUTED, pr->rss_kb ? a : "-", C_DIM);
        }
    }
    if (n)
        draw_scroll(LIST_Y, HELP_Y - LIST_Y, sys_top, page_n, n);
    draw_help(sys_view >= SYS_MACHINE ? "PREV / NEXT: PAGE · PLAY: REFRESH" : n > page_n ? "PREV / NEXT: MOVE · PLAY: REFRESH" : "PLAY: REFRESH");
}

static const char *stor_work_name(void)
{
    switch (stor_work_kind) {
    case SW_COPY: return "COPY";
    case SW_MOVE: return "MOVE";
    case SW_TRASH: return "MOVE TO TRASH";
    case SW_RESTORE: return "RESTORE";
    case SW_RENAME: return "BATCH RENAME";
    }
    return "FILE OPERATION";
}

static void stor_key_text(int key, char out[24])
{
    if (key == 0) snprintf(out, 24, "Save name");
    else if (key == 1) snprintf(out, 24, "Erase character");
    else if (key == 2) snprintf(out, 24, "Clear name");
    else if (stor_letters[key - 3] == ' ') snprintf(out, 24, "Space");
    else snprintf(out, 24, "Character: %c", stor_letters[key - 3]);
}

static void draw_storage_overlay(void)
{
    char v[96];
    gfx_clear(C_BG);
    if (stor_view == SV_MENU) {
        draw_header("CARD ACTIONS");
        snprintf(v, sizeof v, "%d MARKED · %d IN CLIPBOARD", stor_mark_n, stor_clip_n);
        draw_info("FILES AND FOLDERS", C_DIM, v, C_MUTED);
        char selected[LIB_PATH] = "";
        (void)stor_selected(selected);
        for (int k = 0; k < 7 && stor_menu_top + k < stor_menu_n; k++) {
            int i = stor_menu_top + k, id = stor_menu_ids[i];
            const char *value = id == SM_MARK && selected[0] && stor_mark_index(selected) >= 0
                                ? "Marked" : "";
            draw_row1(LIST_Y + k * ROW1_H, i == stor_menu_sel, stor_menu_names[id], value, 1);
        }
        draw_scroll(LIST_Y, 7 * ROW1_H, stor_menu_top, 7, stor_menu_n);
        draw_help("PLAY: SELECT");
    } else if (stor_view == SV_EDIT) {
        draw_header(stor_edit_new == 2 ? "RENAME MARKED" : stor_edit_new ? "NEW FOLDER" : "RENAME");
        draw_info("CHOOSE CHARACTERS", C_DIM, "", C_MUTED);
        draw_card(62, 64);
        text_mid(&font_g9, 22, 70, 18, stor_edit_text[0] ? stor_edit_text : "(empty)", C_FG, 196);
        text_mid(&font_g7, 22, 96, 15, "Play adds · hold Play saves", C_MUTED, 196);
        for (int k = -2; k <= 2; k++) {
            int i = (stor_edit_key + k + STOR_KEYS) % STOR_KEYS;
            char label[24];
            stor_key_text(i, label);
            draw_row1(TOOL_Y + (k + 2) * ROW1_H, k == 0, label, "", 1);
        }
        draw_help("HOLD PLAY: SAVE · BACK: CANCEL");
    } else if (stor_view == SV_CONFIRM) {
        draw_header("CONFIRM");
        snprintf(v, sizeof v, "%d ITEM%s", stor_work_n, stor_work_n == 1 ? "" : "S");
        draw_info(stor_work_name(), C_ACCENT, v, C_MUTED);
        draw_card(68, 68);
        text_mid(&font_g9, 22, 73, 18, base_name(stor_work_src[0]), C_FG, 196);
        if (stor_work_kind == SW_RENAME) {
            snprintf(v, sizeof v, "%.70s_001...", stor_target);
            text_mid(&font_g7, 22, 99, 15, v, C_MUTED, 196);
        } else text_mid(&font_g7, 22, 99, 15, stor_work_kind == SW_COPY || stor_work_kind == SW_MOVE ?
                        base_name(stor_target) : "Original folder layout", C_MUTED, 196);
        text_mid(&font_g7, 22, 114, 12, "Existing names are not replaced", C_MUTED, 196);
        if (stor_work_kind == SW_MOVE || stor_work_kind == SW_RENAME)
            text_mid(&font_g7, 22, 128, 12, "Saved playlist paths may change", C_MUTED, 196);
        draw_row1(154, !stor_yes, "Cancel", "", 1);
        draw_row1(154 + ROW1_H, stor_yes, "Continue", "", 1);
        draw_help("PREV / NEXT: CHOOSE · PLAY: OK");
    } else if (stor_view == SV_RECOVER) {
        char src[LIB_PATH] = "", dst[LIB_PATH] = "";
        (void)fo_recovery_paths(src, dst);
        draw_header("COPY RECOVERY");
        draw_info(fo_recovery_is_rollback() ? "ROLLBACK WAS INTERRUPTED" : "COPY WAS INTERRUPTED",
                  C_ACCENT, "A staged copy is waiting", C_MUTED);
        text_mid(&font_g9, 12, 72, 22, base_name(src), C_FG, 216);
        snprintf(v, sizeof v, "Destination: %.70s", base_name(dst));
        text_mid(&font_g7, 12, 100, 18, v, C_MUTED, 216);
        draw_row1(144, !stor_yes, fo_recovery_is_rollback() ? "Leave rollback pending" : "Resume copy", "", 1);
        draw_row1(144 + ROW1_H, stor_yes, fo_recovery_is_rollback() ? "Finish rollback" : "Roll back staged copy", "", 1);
        draw_help("PREV / NEXT: CHOOSE · PLAY: OK");
    } else if (stor_view == SV_JOB) {
        draw_header(stor_work_name());
        snprintf(v, sizeof v, "%d / %d", stor_work_i + 1, stor_work_n);
        draw_info(stor_recovery_rollback ? "ROLLING BACK" : stor_recovery_job ? "RESUMING COPY" : "WORKING",
                  C_DIM, v, C_MUTED);
        if (stor_work_i < stor_work_n)
            text_mid(&font_g9, 12, 70, 22, base_name(stor_work_src[stor_work_i]), C_FG, 216);
        if (stor_copy_running && !stor_recovery_rollback) {
            fo_progress_t p = fo_progress();
            snprintf(v, sizeof v, "%llu / %llu KB", (unsigned long long)(p.file_bytes / 1024),
                     (unsigned long long)(p.file_size / 1024));
            (void)draw_meter(108, "Current file", v, p.file_bytes, p.file_size);
            snprintf(v, sizeof v, "%u files copied", p.files);
            text_mid(&font_g9, 12, 155, 20, v, C_MUTED, 216);
        }
        draw_help("BACK: CANCEL");
    } else if (stor_view == SV_RESULT) {
        draw_header("FILE RESULTS");
        draw_info(stor_cancelled ? "CANCELLED" : "FINISHED", C_DIM, stor_work_name(), C_MUTED);
        snprintf(v, sizeof v, "%d completed · %d failed · %d skipped", stor_ok, stor_failed,
                 stor_work_n - stor_ok - stor_failed);
        text_mid(&font_g9, 12, 76, 22, v, C_FG, 216);
        if (stor_failed) {
            snprintf(v, sizeof v, "Last error: %.48s", strerror(stor_error));
            text_mid(&font_g7, 12, 108, 18, v, C_GOLD, 216);
        }
        if (stor_cancelled)
            text_mid(&font_g7, 12, 133, 18, fo_recovery_pending() ? "Copy saved for recovery" :
                     "Completed copies are kept", C_MUTED, 216);
        draw_help("PLAY / BACK: RETURN");
    }
}

static void draw_storage(void)
{
    if (stor_view != SV_LIST) { draw_storage_overlay(); return; }
    gfx_clear(C_BG);
    int top = strcmp(stor_path, stor_root) == 0;
    draw_header(top ? "CARD" : base_name(stor_path));
    char a[24], b[24], v[64] = "";
    if (stor_n)
        snprintf(v, sizeof v, "%d / %d", stor_sel + 1, stor_n);
    char where[LIB_PATH + 8] = "ALL FILES", up[LIB_PATH];
    if (!top) {                                /* the title is the folder; this is the one over it */
        snprintf(up, sizeof up, "%s", stor_path);
        char *slash = strrchr(up, '/');
        if (slash)
            *slash = '\0';
        snprintf(where, sizeof where, "IN %s", strcmp(up, stor_root) == 0 ? "CARD" : base_name(up));
    }
    if (stor_mark_n || stor_clip_n)
        snprintf(where, sizeof where, "%d MARKED · %d IN CLIPBOARD", stor_mark_n, stor_clip_n);
    if (top)
        draw_info(where, C_DIM, v, C_MUTED);
    else
        draw_info_name(where, v, C_MUTED);

    int y = LIST_Y;
    unsigned long long used = stor_total_kb > stor_free_kb ? stor_total_kb - stor_free_kb : 0;
    v1_sys_format_kb(stor_free_kb, a, sizeof a);
    v1_sys_format_kb(stor_total_kb, b, sizeof b);
    snprintf(v, sizeof v, "%s of %s", a, b);
    (void)draw_meter(y, "Free", stor_total_kb ? v : "Unknown", used, stor_total_kb);
    y += ROW_H - 1;
    gfx_rect(12, y, 216, 1, C_HAIR);
    y++;
    if (stor_err)
        draw_none(y, "Cannot read this folder", NULL);
    else if (stor_n == 0)
        draw_none(y, "This folder is empty", NULL);
    int y0 = y;
    for (int i = stor_top; i < stor_n && i < stor_top + STOR_ROWS; i++, y += ROW1_H) {
        v1_sys_entry_t *e = &stor_ents[i];
        if (e->is_dir)
            snprintf(a, sizeof a, "›");
        else if (!v1_sys_entry_size(stor_path, e))
            snprintf(a, sizeof a, "< 1 KB");
        else
            v1_sys_format_kb(e->size_kb, a, sizeof a);
        char full[LIB_PATH], marked[LIB_NAME + 4];
        const char *name = e->name;
        if (!lib_join(full, sizeof full, stor_path, e->name) && stor_mark_index(full) >= 0) {
            snprintf(marked, sizeof marked, "* %s", e->name);
            name = marked;
        }
        draw_row1(y, i == stor_sel, name, a, 1);
    }
    draw_scroll(y0, STOR_ROWS * ROW1_H, stor_top, STOR_ROWS, stor_n);
    draw_help("PLAY: OPEN · HOLD: FILE ACTIONS");
}

static void draw_iso(void)
{
    gfx_clear(C_BG);
    draw_header("RESCUE ISO");
    int mounted = (usb_iso_active && (usb_state == USB_ON || usb_state == USB_STARTING));
    char v[64];
    snprintf(v, sizeof v, "%d IMAGE%s", iso_n, iso_n == 1 ? "" : "S");
    draw_info("START A COMPUTER FROM AN IMAGE", C_DIM, v, C_MUTED);

    int y = LIST_Y + 6;
    draw_card(y, 44);
    text_mid(&font_g9, 22, y + 6, 16, mounted ? usb_iso_name : "Not on the computer", C_FG, 196);
    text_mid(&font_g7, 22, y + 24, 14, !mounted ? "It goes there read-only"
             : usb_iso_cdrom ? "On the computer as a CD, read-only" : "On the computer as a disk, read-only",
             mounted ? C_GOLD : C_MUTED, 196);
    y += 50;

    if (iso_n == 0)
        draw_none(y, "No images on the card", "Put .iso or .img files in /iso");
    for (int k = 0; k < ISO_ROWS && iso_top + k < iso_n; k++) {
        int i = iso_top + k;
        const v1_iso_entry_t *e = &iso_entries[i];
        char sz[24];
        fmt_iso_size(e->size_bytes, sz, sizeof sz);
        int live = mounted && strcmp(e->name, usb_iso_name) == 0;
        draw_row2(y + k * ROW_H, i == iso_idx, e->name, sz, C_MUTED,
                  live ? "IN USE" : e->is_iso ? "CD" : "DISK", live ? C_GOLD : C_DIM);
    }
    draw_scroll(y, ISO_ROWS * ROW_H, iso_top, ISO_ROWS, iso_n);
    draw_help(mounted ? "PLAY: EJECT" : iso_n ? "PLAY: CONNECT · HOLD: LOOK" : "PLAY: LOOK AGAIN");
}

static void draw_serial(void)
{
    serial_ensure_init();
    gfx_clear(C_BG);
    draw_header("USB SERIAL");
    char v[32];
    snprintf(v, sizeof v, "%d BAUD", ser_con.baud);
    draw_info(v, C_DIM, ser_con.frozen ? "HELD" : "LISTENING", ser_con.frozen ? C_GOLD : C_MUTED);

    if (ser_con.count == 0) {
        draw_none(LIST_Y, "Nothing received yet", "Text from the computer shows here");
    } else {
        int vis = 13, end = ser_con.count - ser_con.scroll;
        if (end < 0)
            end = 0;
        int start = end > vis ? end - vis : 0;
        for (int row = 0; row < vis && start + row < end; row++) {
            const char *ln = v1_serial_get_line(&ser_con, start + row);
            if (!ln)
                continue;
            text_mid(&font_g7, 12, LIST_Y + 6 + row * 17, 17, ln,
                     strstr(ln, "WARN") || strstr(ln, "ERR") ? C_WARN
                     : strncmp(ln, "[TX]", 4) == 0 || strncmp(ln, "TX>", 3) == 0 ? C_MUTED : C_FG, 212);
        }
        draw_scroll(LIST_Y, HELP_Y - LIST_Y, start, vis, ser_con.count);
    }
    draw_help("PLAY: SEND A TEST · HOLD: SPEED");
}

/* USB DAC's page, for a phone. */
static void draw_btdac(void)
{
    bt_ensure_init();
    const btdac_t *b = &bt_dac;
    const int on = b->state == BTD_READY, phone = on && b->connected;
    char v[64], rate[20];
    gfx_clear(C_BG);
    draw_header("BT DAC");
    draw_info("SOUND FROM A PHONE", C_DIM, phone ? "CONNECTED" : on ? "READY" : caps(btdac_state_text(b)),
              phone || b->state == BTD_FAILED ? C_GOLD : C_MUTED);

    int end = phone ? FACTS_Y(1 + !!b->codec[0] + !!b->rate) : on ? FACTS_Y(2) : HELP_Y, y = end;
    const char *help = "";
    if (phone) {
        gfx_rect(0, LIST_Y, SCREEN_W, DAC_PANEL, C_SURFHI);
        icon_draw("btdac", (SCREEN_W - ICON_PX * 4) / 2, LIST_Y + (DAC_PANEL - ICON_PX * 4) / 2, 4, C_ON_ACC);
        dac_title(end, b->name[0] ? b->name : "A phone", "The phone plays here");
        draw_fact(y, "Volume", "On the phone", C_FG);
        if (b->codec[0])
            draw_fact(y += FACT_H, "Codec", b->codec, C_FG);
        if (b->rate) {
            dac_rate_text(b->rate, rate, sizeof rate);
            draw_fact(y + FACT_H, "Sound", rate, C_FG);
        }
        help = "PLAY: STOP";
    } else if (on) {
        draw_state(LIST_Y, end, "btdac", C_FG, "Play something there",
                   "New phone? Pick \"TempoTec V1\" in its Bluetooth list");
        snprintf(v, sizeof v, "%d", b->paired);
        draw_fact(y, "Phones it knows", b->paired ? v : "None yet", C_FG);
        draw_fact(y + FACT_H, "New phones", "Any may join now", C_FG);
        help = "PLAY: STOP";
    } else if (b->state == BTD_FAILED) {
        draw_state(LIST_Y, end, "btdac", C_ACCENT, "It did not start", b->msg);
        help = "PLAY: TRY AGAIN";
    } else if (b->state == BTD_OFF) {
        draw_state(LIST_Y, end, "btdac", C_BORDER, "The phone plays, V1 sounds", "Play stops your music and starts it");
        help = "PLAY: START";
    } else {
        draw_state(LIST_Y, end, "btdac", C_BORDER, btdac_state_text(b), "It takes a few seconds");
    }
    draw_help2(help, C_MUTED, on ? "BACK: STOP" : "BACK", C_FG);
}

#ifndef PLAYER_DEVICE
void ui_btdac_sim(const btdac_t *b)          /* tests: its page in this state */
{
    bt_ensure_init();
    bt_dac = *b;
    mode = MODE_BTDAC;
    dirty = 1;
}
#endif

static void draw_battery(void)
{
    const battlog_t *b = &batt_log;
    char v[48], t[24];
    gfx_clear(C_BG);
    draw_header("BATTERY");

    int left = battlog_left_min(b);
    if (b->seen) {
        battlog_time(b->use_s / 60, t, sizeof t);
        snprintf(v, sizeof v, b->live ? "%s on battery" : "Last run %s", t);
    } else {
        snprintf(v, sizeof v, "Since the cable came out");
    }
    draw_info(v, C_MUTED, !batt_charging ? "" : batt_pct >= 100 ? "FULL" : "CHARGING", C_GOLD);

    /* How much, and how long that lasts */
    if (batt_pct >= 0)
        snprintf(v, sizeof v, "%d%%", batt_pct);
    else
        snprintf(v, sizeof v, "--");
    gfx_text_scaled(&font_g11, 12, 86, v, batt_pct <= 15 ? C_GOLD : C_FG, 2);
    if (batt_charging) {
        snprintf(v, sizeof v, batt_pct >= 100 ? "Full" : "On the cable");
    } else if (left >= 0) {
        battlog_time(left >= 120 ? (left + 30) / 60 * 60 : left / 10 * 10, t, sizeof t);
        snprintf(v, sizeof v, "About %s left", t);
    } else {
        snprintf(v, sizeof v, batt_pct < 0 ? "No reading" : "Learning your use");
    }
    text_mid_right(&font_g11, 228, 66, 20, v, C_SOFT);

    /* The fall since the cable came out: an ink line over a light fill, with
     * the quarters of the battery behind it */
    int gx = 12, gy = 98, gw = 216, gh = 142;
    gfx_rect(gx, gy, gw, gh, C_WELL);
    int have = b->n && b->use_s >= 60;
    if (have) {
        for (int x = 0, i = 0, y0 = -1; x < gw; x++) {
            long at = (long)((long long)b->use_s * x / (gw - 1));
            while (i + 1 < b->n && b->t[i + 1] <= at)
                i++;
            int y = gy + (gh - 2) - (gh - 2) * b->pct[i] / 100;
            gfx_rect(gx + x, y, 1, gy + gh - y, C_TRACK);
            if (y0 < 0)
                y0 = y;
            gfx_rect(gx + x, y0 < y ? y0 : y, 1, (y0 < y ? y - y0 : y0 - y) + 2, b->live ? C_CYAN : C_MUTED);
            y0 = y;
        }
    }
    for (int q = 1; q < 4; q++)
        for (int x = 0; x < gw; x += 4)
            gfx_rect(gx + x, gy + gh * q / 4, 2, 1, C_BG);
    gfx_rect(gx, gy + gh, gw, 1, C_BORDER);
    if (!have)
        text_mid_center(&font_g9, gx, gw, gy, gh, "Starts when you unplug it", C_MUTED);

    /* What was on meanwhile */
    static const char *const what[] = {"PLAYING", "SCREEN", "WI-FI"};
    const long sec[] = {b->play_s, b->screen_s, b->wifi_s};
    for (int i = 0; i < 3; i++) {
        int x = gx + i * 74;
        text_mid(&font_g7, x, 250, 12, what[i], C_DIM, 68);
        battlog_time(sec[i] / 60, t, sizeof t);
        text_mid(&font_g9, x, 265, 14, b->seen ? t : "-", C_SOFT, 72);
    }
    draw_help("");
}

static void draw_bthp(void)
{
    int idx[BTHP_MAX], n = hp_rows(idx), total = n + 2, vis = 6;
    if (hp_cursor >= total)
        hp_cursor = total - 1;
    if (hp_cursor < hp_top)
        hp_top = hp_cursor;
    if (hp_cursor >= hp_top + vis)
        hp_top = hp_cursor - vis + 1;
    if (hp_top > total - vis)
        hp_top = total > vis ? total - vis : 0;

    gfx_clear(C_BG);
    draw_header("HEADPHONES");
    char v[48];
    snprintf(v, sizeof v, n ? "%d FOUND" : "NONE FOUND YET", n);
    draw_info(v, C_DIM, caps(bthp_state_text(&hp)), hp.state == HP_ON ? C_GOLD : C_MUTED);

    for (int k = 0; k < vis && hp_top + k < total; k++) {
        int i = hp_top + k, sel = i == hp_cursor, y = LIST_Y + k * ROW1_H;
        const bthp_dev_t *d = i < n ? &hp.dev[idx[i]] : NULL;
        if (!d) {
            const char *t = i > n ? "Turn Bluetooth off" : hp.searching ? "Searching…" : "Search";
            draw_row1(y, sel, t, "", 1);
            continue;
        }
        draw_row1(y, sel, d->name[0] ? d->name : d->mac,
                  strcmp(d->mac, hp.mac) == 0 ? bthp_state_text(&hp) : d->paired ? "Paired" : "New", 1);
    }
    draw_scroll(LIST_Y, vis * ROW1_H, hp_top, vis, total);

    const char *l1, *l2;
    if (hp.state == HP_ON) {
        snprintf(v, sizeof v, "%s%s%u.%u kHz, %u bit", hp.codec, hp.codec[0] ? ", " : "",
                 hp.rate / 1000, hp.rate % 1000 / 100, hp.bits);
        l1 = hp_name(hp.mac);
        l2 = v;
    } else if (hp.msg[0]) {
        l1 = hp.msg;
        l2 = hp.state == HP_OFF ? "Search tries again" : "Turn them on, then press Play";
    } else {
        l1 = n ? "Pick your headphones" : "New headphones?";
        l2 = n ? "The music stops if they go" : "Put them in pairing mode";
    }
    draw_state(LIST_Y + (total < vis ? total : vis) * ROW1_H, HELP_Y, "phones", hp.state == HP_ON ? C_ACCENT : C_BORDER,
               l1, l2);

    /* What Play does on this row now: while it looks, or plays to one, it does not search. */
    const char *hint = hp_cursor > n ? "PLAY: TURN OFF"
                     : hp.state == HP_OFF || (hp.state == HP_READY && !hp.searching) ? "PLAY: SEARCH" : "";
    if (hp_cursor < n)
        hint = strcmp(hp.dev[idx[hp_cursor]].mac, hp.mac) == 0 ? "PLAY: DISCONNECT · HOLD: FORGET"
             : hp.dev[idx[hp_cursor]].paired ? "PLAY: CONNECT · HOLD: FORGET" : "PLAY: PAIR";
    draw_help(hint);
}

static void draw_duck(void)
{
    int running_now, rc;
    pthread_mutex_lock(&duck_mu);
    running_now = duck_running;
    rc = duck_run_ok;
    pthread_mutex_unlock(&duck_mu);

    gfx_clear(C_BG);
    draw_header("SCRIPTS");
    char v[64];
    draw_info_name(duck_labels[duck_idx], "", C_MUTED);

    /* The script: can it run, how long it takes, how it went */
    draw_card(62, 64);
    const char *state = running_now ? "Typing…" : rc == 0 ? "Done" : rc == -1 ? "It failed"
                      : rc > 0 ? "You stopped it" : duck_sum_ok ? "Ready" : "It has a mistake";
    text_mid(&font_g11, 22, 68, 16, state,
             running_now || rc == 0 ? C_GOLD : rc == -1 || !duck_sum_ok ? C_WARN : C_FG, 196);
    if (duck_sum_ok) {
        snprintf(v, sizeof v, "%u line%s, %u key press%s", duck_sum.commands, duck_sum.commands == 1 ? "" : "s",
                 duck_sum.chords, duck_sum.chords == 1 ? "" : "es");
        text_mid(&font_g9, 22, 87, 14, v, C_MUTED, 196);
        if (duck_sum.total_ms < 1000)
            snprintf(v, sizeof v, "Takes less than a second");
        else
            snprintf(v, sizeof v, "Takes about %u.%u s", duck_sum.total_ms / 1000, (duck_sum.total_ms % 1000) / 100);
        text_mid(&font_g9, 22, 105, 14, v, C_MUTED, 196);
    } else {
        snprintf(v, sizeof v, "Line %d", duck_sum.status.line);
        text_mid(&font_g9, 22, 87, 14, v, C_MUTED, 196);
        text_mid(&font_g9, 22, 105, 14, duck_sum.status.msg, C_MUTED, 196);
    }

    draw_state(TOOL_Y, HELP_Y, "keyboard", running_now ? C_ACCENT : C_BORDER, "Types into the open window",
               "Click there on the computer first");
    draw_help2(running_now ? "PLAY: STOP" : "PLAY: TYPE IT", C_MUTED, running_now ? "BACK: STOP" : "BACK", C_FG);
}

static void smart_row(int i, row_t *r)
{
    const char *path = smart_get_path(i);
    memset(r, 0, sizeof *r);
    if (!path[0])
        return;
    path_row(path, r);
    int n = smart_kind == SMART_TOP_25 ? ui_plays_of(path) : 0;
    if (n) {
        char who[400];
        snprintf(who, sizeof who, "%.399s", r->l2);
        snprintf(r->l2, sizeof r->l2, "%d play%s · %s", n, n == 1 ? "" : "s", who);
    }
    if (smart_kind == SMART_RATED) {
        char who[400];
        snprintf(who, sizeof who, "%.399s", r->l2);
        snprintf(r->l2, sizeof r->l2, "%d/5 · %.390s", rating_get(path), who);
    }
    r->number = 0;
}

static void draw_smart(void)
{
    static const char *const head[] = {"NEW SONGS", "UNPLAYED", "TOP 25", "RATED SONGS"};
    static const char *const what[] = {"NEWEST FIRST", "MIXED", "MOST PLAYS FIRST", "HIGHEST RATING FIRST"};
    static const char *const none[] = {"No music on the card", "You have played everything",
                                       "Nothing counted yet\nPlay a few, then look again",
                                       "No rated songs yet\nHold Play on a song to rate it"};
    char info[64];
    snprintf(info, sizeof info, "%d SONG%s · %s", smart_n, smart_n == 1 ? "" : "S", what[smart_kind]);
    draw_list(head[smart_kind], info, "PLAY: START · HOLD: OPTIONS", smart_n, smart_cursor, &smart_top,
              smart_row, index_get()->n ? none[smart_kind] : lib_empty("No music on the card"));
}

static void draw_usb(void)
{
    int on = usb_state == USB_ON;
    gfx_clear(C_BG);
    draw_header(usb_iso_active ? "RESCUE ISO" : "USB STORAGE");
    draw_info(usb_iso_active ? (usb_iso_cdrom ? "AS A CD, READ-ONLY" : "AS A DISK, READ-ONLY")
              : usb_ro ? "READ-ONLY" : "READ AND WRITE", C_DIM, on ? "CONNECTED" : "", C_GOLD);

    int y = on ? 226 - (usb_iso_active ? FACT_H : 0) : HELP_Y;
    draw_state(LIST_Y, y, usb_iso_active ? "cdrom" : "usb", on ? C_ACCENT : C_BORDER, !on ? "One moment"
               : usb_iso_active ? "The image is on the computer" : "The card is on the computer", usb_msg);
    if (on) {
        if (usb_iso_active)
            draw_fact(y, "Image", usb_iso_name, C_FG);
        char io[48];
        io_text(io, sizeof io);
        draw_fact(226, "Written to the card", io, io_kbs ? C_GOLD : C_FG);
        text_mid(&font_g9, 12, 254, 14, "The player comes back by itself.", C_MUTED, 216);
        text_mid(&font_g9, 12, 270, 14, "Not ejected? Press Back twice.", C_MUTED, 216);
    }
    draw_help2("", C_MUTED, on ? "BACK: END NOW" : "BACK", C_FG);
}

/* The plug screen: what is on the other end of the cable, ADB, the card,
 * and the USB mode to pick. */
static void draw_plug(void)
{
    int y = SCREEN_H - PLUG_H + panel_offset(plug_at, PLUG_H);
    char v[48];
    panel_head(y, "USB");
    if (batt_pct >= 0) {
        snprintf(v, sizeof v, "%d%%", batt_pct);
        text_mid_right(&font_g11, 228, y, 28, v, C_FG);
    }

    /* Who is there, and what goes on. */
    int hy = y + 29;
    static const char *const who[] = {[UP_HOST_UNKNOWN] = "The cable is in", [UP_HOST_NONE] = "No computer",
                                      [UP_HOST_ENUM] = "Connecting…", [UP_HOST_CONFIGURED] = "Computer connected",
                                      [UP_HOST_SUSPENDED] = "Computer asleep"};
    icon_draw("plug", 12, hy + (PLUG_HEAD_H - ICON_PX * ICON_K) / 2, ICON_K, C_ACCENT);
    int tx = 23 + ICON_PX * ICON_K;
    text_mid(&font_g11, tx, hy + 7, 17, who[io_s.host], C_FG, 228 - tx);
    if (io_kbs) {
        char rate[16];
        usbplug_fmt_rate(io_kbs, rate, sizeof rate);
        snprintf(v, sizeof v, "Writing to the card, %s", rate);
    } else {
        snprintf(v, sizeof v, "%s%s", batt_charging ? "Charging" : "Not charging",
                 io_s.adb_shells ? " · ADB shell open" : io_s.adbd_pid && io_s.gadget_bound ? " · ADB on" : "");
    }
    text_mid(&font_g9, tx, hy + 25, 14, v, io_kbs ? C_GOLD : C_MUTED, 228 - tx);
    gfx_rect(0, hy + PLUG_HEAD_H - 1, SCREEN_W, 1, C_FG);

    const char *vals[N_PLUG_ROWS] = {
        [PLUG_CHARGE] = "",
        [PLUG_DAC] = plug_confirm && plug_cursor == PLUG_DAC ? "Stop the music?"
                     : engine_state() == ENG_PLAYING ? "Stops the music" : "Sound card",
        [PLUG_STORAGE] = plug_confirm && plug_cursor == PLUG_STORAGE ? "Stop the music?"
                         : engine_state() == ENG_PLAYING ? "Stops the music"
                         : usb_ro ? "Read-only" : "Read and write",
        [PLUG_DETAILS] = "›"};
    for (int i = 0; i < N_PLUG_ROWS; i++)
        draw_row1(hy + PLUG_HEAD_H + i * ROW1_H, i == plug_cursor, plug_labels[i], vals[i], 1);
    if (y + PLUG_H <= SCREEN_H)
        draw_help2(plug_confirm ? "PLAY AGAIN: STOP AND CONNECT" : "PLAY: CHOOSE", plug_confirm ? C_GOLD : C_MUTED,
                   "BACK", C_FG);
}

#define USBI_ROW_H 59
/* One entry of a tab of the inspector: what it is over what it says. */
static void usbi_entry(int row, const char *head, uint32_t hc, const char *text)
{
    int y = LIST_Y + row * USBI_ROW_H;
    text_mid(&font_g7, 12, y + 6, 14, head, hc, 212);
    text_mid(&font_g9, 12, y + 24, 18, text, C_FG, 212);
    gfx_rect(12, y + USBI_ROW_H - 1, 216, 1, C_HAIR);
}

static void draw_usb_inspect(void)
{
    static const char *const tab_names[N_USBI_TABS] = {"DEVICE", "SUMMARY", "PARTS", "NOTES"};
    static const char *const diag_tabs[N_USBI_TABS] = {"LAPTOP", "SUMMARY", "DATA", "NOTES"};
    static const char *const gadget_tabs[N_USBI_TABS] = {"LINK", "SUMMARY", "PORT", "NOTES"};
    const usbi_profile_t *p = &usbi_mon.profile;
    const int is_diag = p->is_host_diag, is_gadget = p->is_gadget;
    const int is_text_iface = is_diag || is_gadget;
    const int has_diag_rows = is_diag && p->n_diag_rows > 0;
    char v[64];
    int n = 0;                                /* entries of the list tabs */
    gfx_clear(C_BG);
    draw_header(is_diag ? "LAPTOP DIAG" : (is_gadget ? "CABLE" : "USB INSPECTOR"));
    draw_tabs(is_diag ? diag_tabs : is_gadget ? gadget_tabs : tab_names, N_USBI_TABS, usbi_tab);

    int warn_cnt = 0;
    for (int i = 0; i < p->n_notes; i++)
        warn_cnt += p->notes[i].severity == USBI_NOTE_WARN;

    int y = LIST_Y;
    if (usbi_tab == USBI_TAB_ID) {
        static const char *const k_usb[] = {"Maker", "Product", "Serial", "Kind", "USB", "Speed", "Power", "Revision"};
        static const char *const k_diag[] = {"Name", "System", "Chip type", "Processor", "Battery", "Kernel"};
        static const char *const k_gadget[] = {"Port", "State", "Works as", "Speed", "Battery", "Fastest", "ADB", "Written"};
        const char *const *k = is_diag ? k_diag : is_gadget ? k_gadget : k_usb;
        char f[8][48];
        int nf = is_diag ? 6 : 8;
        snprintf(f[0], sizeof f[0], "%s", p->manufacturer);
        snprintf(f[1], sizeof f[1], "%s", p->product);
        snprintf(f[2], sizeof f[2], "%s", p->serial);
        if (is_text_iface) {
            snprintf(f[3], sizeof f[3], "%s", p->speed);
            snprintf(f[4], sizeof f[4], "%s", p->max_power);
            snprintf(f[5], sizeof f[5], "%s", p->usb_version);
            if (!io_s.adbd_pid)
                snprintf(f[6], sizeof f[6], "Off");
            else if (io_s.gadget_bound == 0)
                snprintf(f[6], sizeof f[6], "On, not on the cable");
            else if (io_s.adb_shells)
                snprintf(f[6], sizeof f[6], "On, %d shell%s open", io_s.adb_shells, io_s.adb_shells == 1 ? "" : "s");
            else
                snprintf(f[6], sizeof f[6], "On");
            io_text(f[7], sizeof f[7]);
        } else {
            snprintf(f[3], sizeof f[3], "%s %02X/%02X/%02X", usbi_class_short(p->dev_class),
                     p->dev_class, p->dev_subclass, p->dev_protocol);
            snprintf(f[4], sizeof f[4], "%04X:%04X, USB %s", (unsigned)p->vid, (unsigned)p->pid,
                     p->usb_version[0] ? p->usb_version : "?");
            snprintf(f[5], sizeof f[5], "%s%s", p->speed, p->speed[0] ? " Mbit/s" : "");
            snprintf(f[6], sizeof f[6], "%s", p->max_power);
            snprintf(f[7], sizeof f[7], "%04X", (unsigned)p->bcd_device);
        }
        if (is_gadget) {                  /* the kernel's words, in ours */
            snprintf(f[1], sizeof f[1], "%s", !strcmp(p->product, "configured") ? "Connected"
                     : !strcmp(p->product, "suspended") ? "The computer sleeps" : p->product);
            if (strstr(p->serial, "gadget"))
                snprintf(f[2], sizeof f[2], "A USB device");
        }
        int shown = 0;                    /* only what is known */
        for (int i = 0; i < nf; i++)
            if (f[i][0] && strcmp(f[i], "?") != 0)
                draw_fact(y + shown++ * FACT_H, k[i], f[i], C_FG);
        if (!shown)
            draw_none(LIST_Y, "It says nothing about itself", "");
    } else if (usbi_tab == USBI_TAB_CAPS) {
        draw_card(y + 6, 40);
        text_mid(&font_g11, 22, y + 6, 40, p->caps_text[0] ? p->caps_text : "Unknown", C_FG, 196);
        y += 52;
        if (has_diag_rows) {
            draw_fact(y, "How deep", p->diag_level[0] ? p->diag_level : "Old report", C_FG);
            draw_fact(y + FACT_H, "Covers", p->diag_cats[0] ? p->diag_cats : "Everything", C_FG);
            snprintf(v, sizeof v, "%d", p->n_diag_rows);
            draw_fact(y + 2 * FACT_H, "Figures", v, C_FG);
            draw_fact(y + 3 * FACT_H, "Private parts", p->diag_redacted ? "Left out" : "Included", C_FG);
            y += 4 * FACT_H;
        } else {
            if (!is_text_iface) {
                snprintf(v, sizeof v, "%d, device %d", p->busnum, p->devnum);
                draw_fact(y, "Bus", v, C_FG);
                y += FACT_H;
                snprintf(v, sizeof v, "%u", (unsigned)p->num_configs);
                draw_fact(y, "Setups", v, C_FG);
                y += FACT_H;
            }
            snprintf(v, sizeof v, "%d", p->n_ifaces);
            draw_fact(y, is_text_iface ? "Figures" : "Parts", v, C_FG);
            y += FACT_H;
        }
        if (warn_cnt)
            snprintf(v, sizeof v, "%d, look at %d", p->n_notes, warn_cnt);
        else
            snprintf(v, sizeof v, "%d", p->n_notes);
        draw_fact(y, "Notes", p->n_notes ? v : "Nothing unusual", warn_cnt ? C_GOLD : C_FG);
    } else if (usbi_tab == USBI_TAB_IFACE && has_diag_rows) {
        n = p->n_diag_rows;
        for (int row = 0; row < 4 && usbi_scroll + row < n; row++) {
            const usbi_diag_row_t *dr = &p->diag_rows[usbi_scroll + row];
            snprintf(v, sizeof v, "%s · %s", dr->cat, dr->label);
            usbi_entry(row, v, C_MUTED, dr->value);
        }
    } else if (usbi_tab == USBI_TAB_IFACE) {
        n = p->n_ifaces;
        if (n == 0)
            draw_none(LIST_Y, "Nothing to read here", NULL);
        for (int row = 0; row < 4 && usbi_scroll + row < n; row++) {
            const usbi_iface_t *ifc = &p->ifaces[usbi_scroll + row];
            if (is_text_iface) {
                draw_row1(LIST_Y + row * ROW1_H, 0, ifc->name, "", 1);
                continue;
            }
            char l1[64];
            snprintf(l1, sizeof l1, "PART %u.%u · %02X/%02X/%02X", (unsigned)ifc->number,
                     (unsigned)ifc->alt_setting, ifc->iface_class, ifc->subclass, ifc->protocol);
            if (ifc->n_eps > 0) {
                const usbi_endpoint_t *ep = &ifc->eps[0];
                snprintf(v, sizeof v, "%s, %s %s %u B", usbi_class_short(ifc->iface_class),
                         usbi_transfer_name(ep->transfer_type), ep->is_in ? "in" : "out",
                         (unsigned)ep->max_packet_size);
            } else {
                snprintf(v, sizeof v, "%s", usbi_class_short(ifc->iface_class));
            }
            usbi_entry(row, l1, C_MUTED, v);
        }
    } else {
        n = p->n_notes;
        if (n == 0)
            draw_none(LIST_Y, "Nothing unusual", NULL);
        for (int row = 0; row < 4 && usbi_scroll + row < n; row++) {
            const usbi_note_t *nt = &p->notes[usbi_scroll + row];
            int warn = nt->severity == USBI_NOTE_WARN, ny = LIST_Y + row * USBI_ROW_H;
            snprintf(v, sizeof v, "%s · %s", warn ? "LOOK AT THIS" : "NOTE", nt->code);
            text_mid(&font_g7, 12, ny + 6, 14, v, warn ? C_GOLD : C_MUTED, 212);
            char l1[sizeof nt->text];
            size_t cut = gfx_text_fit(&font_g7, nt->text, 212);
            while (nt->text[cut] && cut > 0 && nt->text[cut] != ' ')
                cut--;
            if (cut == 0)
                cut = gfx_text_fit(&font_g7, nt->text, 212);
            snprintf(l1, sizeof l1, "%.*s", (int)cut, nt->text);
            text_mid(&font_g7, 12, ny + 22, 13, l1, C_FG, 212);
            const char *rest = nt->text + cut;
            while (*rest == ' ')
                rest++;
            text_mid(&font_g7, 12, ny + 35, 13, rest, C_FG, 212);
            gfx_rect(12, ny + USBI_ROW_H - 1, 216, 1, C_HAIR);
        }
    }

    draw_scroll(LIST_Y, 4 * USBI_ROW_H, usbi_scroll, 4, n);
    if (usbi_tab == USBI_TAB_IFACE && has_diag_rows && n > 4) {
        int last = usbi_scroll + 4 > n ? n : usbi_scroll + 4;
        snprintf(v, sizeof v, "%d TO %d OF %d · NEXT: MORE", usbi_scroll + 1, last, n);
        draw_help2(v, C_MUTED, "BACK: CLOSE", C_FG);
    } else {
        draw_help2("PREV / NEXT: TAB", C_MUTED, "BACK: CLOSE", C_FG);
    }
}

static void draw_poweroff(void)
{
    gfx_clear(C_BG);
    int cy = SCREEN_H / 2;
    ui_slant_bar((SCREEN_W - 56) / 2, cy - 22, 44, 4, C_BLUE);
    ui_slant_bar((SCREEN_W - 56) / 2 + 46, cy - 22, 10, 4, C_CYAN);
    text_mid_center(&font_g11, 0, SCREEN_W, cy - 8, 22, "Powering off", C_FG);
}

/* How far a screen is from Home: a deeper one comes in from the right, the way
 * back from the left. */
static int depth_now(void)
{
    return usbi_on ? 4 : mode == MODE_HOME ? 0 : mode == MODE_GROUP ? 1 + (home_group >= 0 && grp_from[home_group].item > 0)
         : mode == MODE_NOW ? 5 : mode == MODE_TRACKS || mode == MODE_PLTRACKS || mode == MODE_HEX ? 4 : 3;
}

#define TRANS_PX 36
#define TRANS_SLOW_MS 50               /* a frame that takes this long: no more of it */
static long trans_at;

void ui_set_motion(int on) { motion = on; }

int ui_trans_shift(void)
{
    long t = now_cache - trans_at;
    if (!trans_dir || t < 0 || t >= SLIDE_MS)
        return trans_dir = 0;
    float k = 1.0f - (float)t / SLIDE_MS;
    return (int)(trans_dir * TRANS_PX * k * k);
}

static void trans_note(void)
{
    static int was_mode = -1, was_group = -1, was_depth;
    int m = usbi_on ? -2 : (int)mode, d = depth_now();
    if (motion && was_mode != -1 && (m != was_mode || home_group != was_group) && key_repeats == 0 &&
        now_cache - last_key_ms < 400) {
        trans_dir = d >= was_depth ? 1 : -1;
        trans_at = now_cache;
    }
    was_mode = m;
    was_group = home_group;
    was_depth = d;
}

static long mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

/* The marked row (or card) goes to its new place instead of jumping there. The page
 * is drawn as it will be; then the colours of that row are taken back and put on
 * where the mark is on its way. So it works on every page that marks a row. */
#define GLIDE_MS 120
#define GLIDE_FAR 200                  /* from the last row to the first: it jumps */
static int glide[5], glide_to[5];      /* x, y, w, h, kind of what was marked */
static long glide_at;

int ui_glide(void) { return glide_on; }

static void glide_step(void)
{
    static int was_where = -1;
    int m[5], where = (int)mode * 64 + (menu_on ? 1 : 0) + (quick_on ? 2 : 0) + (plug_on ? 4 : 0) + (usbi_on ? 8 : 0) + (home_group + 1) * 4096;
    int have = gfx_marked(m);
    if (!have || !motion || trans_dir || slide_from || where != was_where || key_repeats > 0) {
        glide_on = 0;
        was_where = have ? where : -1;
        if (have)
            memcpy(glide_to, m, sizeof m);
        return;
    }
    if (memcmp(m, glide_to, sizeof m) != 0) {
        int far = abs(m[1] - glide_to[1]) + abs(m[0] - glide_to[0]);
        if (!glide_on)
            memcpy(glide, glide_to, sizeof glide);
        glide_on = far <= GLIDE_FAR && m[4] == glide_to[4] && now_cache - last_key_ms < 300;
        glide_at = now_cache;
        memcpy(glide_to, m, sizeof m);
    }
    long t = now_cache - glide_at;
    if (!glide_on || t < 0 || t >= GLIDE_MS) {
        glide_on = 0;
        return;
    }
    float k = 1.0f - (float)t / GLIDE_MS;
    int r[4];
    k = k * k * k;
    for (int i = 0; i < 4; i++)
        r[i] = m[i] + (int)((float)(glide[i] - m[i]) * k);
    if (t == 0)
        memcpy(r, glide, sizeof r);
    gfx_recolour(m[0], m[1], m[2], m[3], C_SURFHI, C_ON, m[4] ? C_CARD : C_BG, C_FG);
    if (m[4]) {
        gfx_rect(m[0] + m[2], m[1] + 3, 3, m[3], C_BG);
        gfx_rect(m[0] + 3, m[1] + m[3], m[2], 3, C_BG);
        ui_outline(m[0], m[1], m[2], m[3], C_BORDER);
    } else {
        gfx_rect(m[0], m[1], 4, m[3], C_BG);
    }
    gfx_recolour(r[0], r[1], r[2], r[3], C_BG, C_FG, C_SURFHI, C_ON);
    if (!m[4])
        gfx_rect(r[0], r[1], 4, r[3], C_ACCENT);
}

void ui_draw(void)
{
    if (!screen_on)
        return;
    trans_note();
    gfx_mark_clear();
    static int menu_was;
    static char said[sizeof toast];
    if (menu_on && !menu_was)
        menu_at = now_cache;
    menu_was = menu_on;
    if (strcmp(said, toast) != 0) {      /* a count-down only changes its words */
        if (!said[0])
            toast_at = now_cache;
        snprintf(said, sizeof said, "%s", toast);
    }
    const long t0 = trans_dir || glide_on ? mono_ms() : 0;
    marq_moving = 0;
    marq_wake = 0;
    if (usbi_on)
        draw_usb_inspect();
    else switch (mode) {
    case MODE_HOME: draw_home(); break;
    case MODE_GROUP: draw_group(); break;
    case MODE_BROWSE: draw_browse(); break;
    case MODE_NOW: if (resume_screen) draw_resume(); else draw_now(); break;
    case MODE_FAVS: draw_favs(); break;
    case MODE_QUEUE: draw_queue(); break;
    case MODE_ARTISTS: draw_artists(); break;
    case MODE_ALBUMS: draw_albums(); break;
    case MODE_TRACKS: draw_tracks(); break;
    case MODE_SEARCH: draw_search(); break;
    case MODE_RECENT: draw_recent(); break;
    case MODE_TOP: draw_top(); break;
    case MODE_USB: draw_usb(); break;
    case MODE_WIFI: wifi_draw(); break;
    case MODE_DAC: draw_dac(); break;
    case MODE_GENRES: draw_genres(); break;
    case MODE_PLAYLISTS: draw_playlists(); break;
    case MODE_PLTRACKS: draw_pltracks(); break;
    case MODE_MODEM: draw_modem(); break;
    case MODE_IR: draw_ir(); break;
    case MODE_SIGGEN: draw_siggen(); break;
    case MODE_VAULT: draw_vault(); break;
    case MODE_PASSKEY: passkey_draw(); break;
    case MODE_LAB: labui_draw(); break;
    case MODE_AIR: airui_draw(); break;
    case MODE_SNOOP: snoopui_draw(now_cache); break;
    case MODE_HEX: draw_hex(); break;
    case MODE_CUE: draw_cue(); break;
    case MODE_NETDIAG: draw_netdiag(); break;
    case MODE_SYSINFO: draw_sysinfo(); break;
    case MODE_STORAGE: draw_storage(); break;
    case MODE_PROF: profui_draw(); break;
    case MODE_TAGS: tagui_draw(); break;
    case MODE_THROW: throwui_draw(); break;
    case MODE_WAKE: wakeui_draw(); break;
    case MODE_SCRIPTS: scriptui_draw(); break;
    case MODE_RECOVER: recui_draw(); break;
    case MODE_ISO: draw_iso(); break;
    case MODE_SERIAL: draw_serial(); break;
    case MODE_BTDAC: draw_btdac(); break;
    case MODE_BTHP: draw_bthp(); break;
    case MODE_BATTERY: draw_battery(); break;
    case MODE_DUCKY: draw_duck(); break;
    case MODE_SMART: draw_smart(); break;
    default: draw_settings(); break;
    }
    int dx = ui_trans_shift();
    if (dx)
        gfx_shift(HDR_H, HELP_Y, dx, C_BG);     /* the title and the bottom bar stand still */
    int letter = jump_until_ms && now_cache < jump_until_ms ? jump_letter() : 0;
    if (letter && !menu_on && !plug_on && !usbi_on)
        draw_jump(letter);
    if (quick_on && mode == MODE_NOW && !plug_on && !usbi_on)
        draw_quick();
    if (menu_on)
        draw_menu();
    if (plug_on && !usbi_on)
        draw_plug();
    glide_step();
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
    static int slow, late;
    if (t0 && mono_ms() - t0 > TRANS_SLOW_MS && ++slow >= 3)
        motion = trans_dir = glide_on = 0;               /* a jump is better than a stutter */
    if (t0 && mono_ms() - t0 > 16 && ++late >= 6)
        frame_ms = 33;
}

/* ---- Remote control (remote.h): commands from `player --ctl` over the FIFO ----
 * Unlike the keys, a command means the same thing on every screen, and it
 * neither wakes the screen nor switches it, except `now` and `screen on`. */

/* The cover of `track` to RC_ART_PATH: the embedded picture first (what a
 * tagger set for this file), else the folder's cover file. 0, or -1 when
 * there is none or it is larger than RC_ART_MAX. */
static int remote_write_art(const char *track)
{
    unsigned char *data = NULL;
    unsigned size = 0;
    int rc = -1;
    if (tags_cover(track, &data, &size) == 1 && data && size > 0 && size <= RC_ART_MAX) {
        rc = rc_write_bytes(RC_ART_PATH, data, size);
        free(data);
        return rc;
    }
    free(data);
    char file[LIB_PATH];
    if (!cover_find(track, file, sizeof file))
        return -1;
    FILE *f = fopen(file, "rb");
    if (!f)
        return -1;
    struct stat sb;
    if (fstat(fileno(f), &sb) == 0 && sb.st_size > 0 && (unsigned long long)sb.st_size <= RC_ART_MAX) {
        size_t n = (size_t)sb.st_size;
        unsigned char *buf = malloc(n);
        if (buf && fread(buf, 1, n, f) == n)
            rc = rc_write_bytes(RC_ART_PATH, buf, n);
        free(buf);
    }
    fclose(f);
    return rc;
}

int ui_remote(const rc_cmd_t *c, char *err, size_t ecap)
{
#define RC_FAIL(msg) do { snprintf(err, ecap, "%s", msg); return -1; } while (0)
    if (err && ecap)
        err[0] = '\0';
    if (powering_off)
        RC_FAIL("powering off");
    int playback = c->verb == RC_TOGGLE || c->verb == RC_PLAY || c->verb == RC_PAUSE ||
                   c->verb == RC_NEXT || c->verb == RC_PREV || c->verb == RC_SEEK ||
                   c->verb == RC_ART;
    if (playback && usb_state != USB_OFF)
        RC_FAIL("card is on USB");
    if (playback && usbdac_active())
        RC_FAIL("USB DAC mode");

    switch (c->verb) {
    case RC_TOGGLE:
    case RC_PLAY:
    case RC_PAUSE: {
        if (!cur_path[0])
            RC_FAIL("nothing loaded");
        eng_state_t s = engine_state();
        if (c->verb == RC_PAUSE) {
            if (s == ENG_PLAYING) {
                engine_toggle_pause();
                save_position();
            }
            break;
        }
        if (c->verb == RC_PLAY && s == ENG_PLAYING)
            break;
        if (s == ENG_STOPPED) {
            if (from_queue || pidx < 0)
                start_track(cur_path, 0);
            else
                play_pos_show(pidx, 0);
        } else {
            engine_toggle_pause();
        }
        if (engine_state() == ENG_PAUSED)
            save_position();
        break;
    }
    case RC_NEXT:
    case RC_PREV:
        if (!cur_path[0])
            RC_FAIL("nothing loaded");
        skip_pending = 0;
        if (!do_skip_show(c->verb == RC_NEXT ? 1 : -1, 0))
            RC_FAIL("end of the list");
        break;
    case RC_VOL_UP:
    case RC_VOL_DOWN:
            set_volume(c->verb == RC_VOL_UP ? 1 : -1);
        break;
    case RC_VOL_SET: {
        int v = c->arg > vol_cap() ? vol_cap() : c->arg;
        set_volume(v - engine_volume());
        break;
    }
    case RC_EQ_OFF:
        (void)ui_autoeq_apply(-1);
        break;
    case RC_EQ_SET:
        if (ui_autoeq_apply(c->arg) != 0)
            RC_FAIL("no such EQ profile");
        break;
    case RC_XF_SET:
        if (c->arg < 0 || c->arg >= XF_LEVELS)
            RC_FAIL("bad crossfeed level");
        opt_xfeed = c->arg;
        settings_save_int("crossfeed", opt_xfeed);
        engine_set_crossfeed(opt_xfeed);
        dirty = 1;
        break;
    case RC_RG_SET:
        if (ui_replaygain_set(c->arg) != 0)
            RC_FAIL("bad ReplayGain mode");
        break;
    case RC_SCREEN_ON:
    case RC_SCREEN_OFF:
    case RC_SCREEN_TOGGLE: {
        int on = c->verb == RC_SCREEN_ON ? 1 : c->verb == RC_SCREEN_OFF ? 0 : !screen_on;
        screen_on = on;
        backlight_set(on);
        if (on)
            last_key_ms = now_cache;   /* the screen timeout counts from now */
        dirty = 1;
        break;
    }
    case RC_SHOW_NOW:
        if (!screen_on) {
            screen_on = 1;
            backlight_set(1);
        }
        last_key_ms = now_cache;
        if (mode == MODE_USB)
            RC_FAIL("card is on USB");
        plug_close();
        open_now();
        if (!cur_path[0])
            RC_FAIL("nothing loaded");
        break;
    case RC_SEEK: {
        if (!cur_path[0] || engine_state() == ENG_STOPPED)
            RC_FAIL("nothing playing");
        unsigned long long to = (unsigned long long)c->arg * 1000ull, len = engine_length_ms();
        if (len && to + 1000 >= len)
            to = len > 1000 ? len - 1000 : 0;
        engine_seek(to);
        if (engine_state() == ENG_PAUSED)
            save_position();
        dirty = 1;
        break;
    }
    case RC_ART:
        if (!cur_path[0])
            RC_FAIL("nothing loaded");
        if (remote_write_art(cur_path) != 0)
            RC_FAIL("no cover");
        break;
    case RC_RESCAN:
        if (usb_state != USB_OFF)
            RC_FAIL("card is on USB");
        card_reread();
        break;
    case RC_REREAD:
        if (usb_state != USB_OFF)
            RC_FAIL("card is on USB");
        card_reread();
        index_reread(root);
        break;
    case RC_CAST_ON:
    case RC_CAST_OFF:
    case RC_CAST_TOGGLE: {
        int on = c->verb == RC_CAST_ON ? 1 : c->verb == RC_CAST_OFF ? 0 : !cast_enabled();
        if (cast_set_enabled(on) != 0)
            RC_FAIL("cannot open the port");
        settings_save_int("cast", on);
        break;
    }
    case RC_STATUS:
        break;
    default:
        RC_FAIL("unknown command");
    }
    return 0;
#undef RC_FAIL
}

void ui_remote_state(rc_state_t *s)
{
    eng_state_t es = engine_state();
    s->state = !cur_path[0] || es == ENG_STOPPED ? "stopped" : es == ENG_PAUSED ? "paused" : "playing";
    s->vol = engine_volume();
    s->vol_max = vol_cap();
    {   /* a path too long keeps its end, so the file name survives */
        const char *t = cur_path;
        size_t n = strlen(t);
        if (n >= sizeof s->track) {
            t += n - (sizeof s->track - 1);
            while ((unsigned char)*t >= 0x80 && (unsigned char)*t < 0xC0) t++;   /* no split UTF-8 */
        }
        snprintf(s->track, sizeof s->track, "%s", t);
    }
    s->eq_on = eq_cfg.on ? 1 : 0;
    {   /* cut like aeq_name() cuts the list entries, so the two still match */
        const char *e = aeq_has_cur ? aeq_cur_name : "";
        size_t n = strlen(e);
        if (n >= sizeof s->eq_name) {
            n = sizeof s->eq_name - 1;
            while (n > 0 && ((unsigned char)e[n] & 0xC0) == 0x80)
                n--;
        }
        memcpy(s->eq_name, e, n);
        s->eq_name[n] = '\0';
    }
    s->xf = opt_xfeed;
    s->rg = opt_rg;
    if (cast_enabled() && cast_url(s->cast, sizeof s->cast) != 0)
        snprintf(s->cast, sizeof s->cast, "on");
    s->screen = screen_on;
    s->usb = usb_state != USB_OFF ? "storage" : usbdac_active() ? "dac" : "off";
    if (cur_path[0] && es != ENG_STOPPED) {
        unsigned long long el = engine_elapsed_ms(), len = engine_length_ms();
        s->pos_ms = el > 0x7fffffffull ? 0x7fffffff : (int)el;
        s->len_ms = len > 0x7fffffffull ? 0x7fffffff : (int)len;
        s->rate = (int)engine_rate();
    }
    if (cur_path[0]) {
        snprintf(s->title, sizeof s->title, "%s", cur_tags.title);
        snprintf(s->artist, sizeof s->artist, "%s", cur_tags.artist);
        snprintf(s->album, sizeof s->album, "%s", cur_tags.album);
        snprintf(s->codec, sizeof s->codec, "%s", cur_codec);
    }
    s->cue = cue_playing ? 1 : 0;
    s->qn = nq;
    s->eq_count = ui_autoeq_count();
    s->eq_listed = 0;
    for (int i = 0; i < s->eq_count && i < RC_EQ_LIST_MAX; i++) {
        if (ui_autoeq_profile_name(i, s->eq_list[i], sizeof s->eq_list[i]) != 0)
            break;
        s->eq_listed = i + 1;
    }
}
