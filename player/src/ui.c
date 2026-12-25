#include "ui.h"

#include <math.h>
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
#include "autoeq.h"
#include "crossfeed.h"
#include "eq.h"
#include "gfx.h"
#include "index.h"
#include "jpeg.h"
#include "png.h"
#include "cast.h"
#include "library.h"
#include "lyrics.h"
#include "playlist.h"
#include "settings.h"
#include "tags.h"
#include "ui_theme.h"
#include "usb_inspector.h"
#include "ble_ui.h"
#include "ui_parts.h"
#include "v1_dac.h"
#include "vis.h"
#include "wifi_ui.h"
#include <dirent.h>
#include "audio.h"
#include "bookmark.h"
#include "cue.h"
#include "modem.h"
#include "netdiag.h"
#include "sysinfo.h"
#include "serial_ui.h"
#include "btdac.h"
#include "battlog.h"
#include "bthp.h"
#include "ducky.h"
#include "hidkbd.h"
#include "smartpl.h"
#include "toolbox.h"
#include "usbplug.h"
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
               MODE_SYSINFO, MODE_STORAGE, MODE_BTHP, MODE_BATTERY, MODE_BLE } mode_t_;
#define TOOL_Y 132   /* the rows of a tool with a panel above them */
#define TOOL_ROWS 5

/* The settings pages: the topics that are plain rows (in set_topics[]
 * order), the list of topics, and the two EQ pages under Volume. */
typedef enum { PAGE_PLAYING, PAGE_VOLUME, PAGE_SCREEN, PAGE_BUTTONS, PAGE_THISV1,
               PAGE_TOPICS, PAGE_EQ, PAGE_AUTOEQ } page_t;

#define HDR_H 36     /* the title block and its line */
#define BAR_H 20     /* count bar under header */
#define LIST_Y (HDR_H + BAR_H)
#define ROW_H 46     /* two-line rows */
#define MINI_H 36    /* mini Now Playing bar at the bottom of lists */
#define ROW1_H 28    /* one-line rows, the same on every screen */
#define HELP_H 26    /* the help bar at the bottom of every screen */
#define HELP_Y (SCREEN_H - HELP_H)
#define QUICK_H 224  /* the quick panel */
#define VOL_SHOW_MS 1500
#define TOAST_MS 1600
#define BATT_POLL_MS 30000
#define POS_SAVE_MS 30000   /* how often the resume position is written */
#define SKIP_WAIT_MS 420    /* Next/Prev in Now Playing: a hold seeks instead */
#define FAV_MAX 256
#define Q_MAX 512
#define N_TILES 35  /* numbers of the screens in the groups (open_tile): 1-35, some unused */
#define N_HOME 5    /* Home: Now Playing (0), 2x2 cards (1-4), Tools card (5) */
#define HOME_AUDIOLAB 3
#define HOME_SETTINGS 4
#define HOME_TOOLS 5

/* Home cards 1, 2, 3 and 5 open a scrollable list (a group) of screens; card
 * 4 is Settings, a list of its own. Each screen has one place. */
typedef struct { const char *name; int n; int tiles[14]; } hgroup_t;
enum { GRP_LIBRARY, GRP_LISTS, GRP_TOOLS, GRP_AUDIOLAB };
static const hgroup_t hgroups[] = {
    {"LIBRARY", 5, {1, 2, 3, 14, 4}},                     /* Folders, Artists, Albums, Genres, Search */
    {"LISTS", 9, {25, 26, 27, 8, 15, 7, 5, 6, 28}},       /* Recently Added, Unplayed, Top 25, Favourites, Playlists, Queue, Recent, Top plays, Shuffle all */
    {"TOOLS", 13, {12, 24, 31, 22,                        /* USB: storage, Serial, Ducky Script, Rescue ISO */
                   23, 21,                                /* Network: Wi-Fi Radar, Net Diag */
                   35, 16, 17,                                /* Signals: Bluetooth Radar, Modem, IR Blaster */
                   19, 20, 32, 33}},                      /* Files & system: Vault, Hex/SHA, System Info, Storage */
    {"AUDIO LAB", 5, {34, 29, 11, 30, 18}},               /* BT Headphones, AutoEQ Profiles, USB DAC, Bluetooth DAC, Signal Gen */
};
/* The names of the screens, by number (hgroups[], open_tile). */
static const char *const tile_names[N_TILES + 1] = {
    [1] = "Folders", [2] = "Artists", [3] = "Albums", [4] = "Search", [5] = "Recent",
    [6] = "Top plays", [7] = "Queue", [8] = "Favourites", [11] = "USB DAC", [12] = "USB storage",
    [14] = "Genres", [15] = "Playlists", [16] = "Modem", [17] = "IR Blaster", [18] = "Signal Gen",
    [19] = "2FA Vault", [20] = "Hex / SHA-256", [21] = "Net Diag", [22] = "Rescue ISO",
    [23] = "Wi-Fi Radar", [24] = "USB Serial", [25] = "Recently Added", [26] = "Unplayed",
    [27] = "Top 25", [28] = "Shuffle all", [29] = "AutoEQ Profiles", [30] = "Bluetooth DAC",
    [31] = "Ducky Script", [32] = "System Info", [33] = "Storage", [34] = "BT Headphones", [35] = "Bluetooth Radar",
};
static int home_group = -1;           /* the group open (or left for a screen), -1 none */
static int grp_cursor;
static int grp_top;
static mode_t_ wifi_back = MODE_SETTINGS;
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

/* The play queue: tracks to play before the list goes on. "Play next"
 * puts one at the front, "Add to queue" at the end. */
static char uq[Q_MAX][LIB_PATH];
static int nq, q_cursor, q_top;
static int from_queue;               /* the loaded track came from the queue */
static int q_dirty;                  /* changed since it was last saved */
static mode_t_ q_back = MODE_HOME;   /* where Back leaves the queue to */
enum { NX_NONE, NX_SAME, NX_QUEUE, NX_LIST, NX_FOLDER };
static int next_kind;                /* what the engine will move to next */
static char next_ui_path[LIB_PATH];

/* Play hold opens a small menu of what can be done with the entry. */
typedef enum { M_PLAY_NEXT, M_ADD_QUEUE, M_FAV, M_ADD_FOLDER, M_SHOW_QUEUE,
               M_PLAY_NOW, M_MOVE_TOP, M_REMOVE, M_CLEAR, M_ADD_ALL,
               M_SHUFFLE, M_DELETE, M_DEL_YES, M_DEL_NO, M_AB, M_VIEW } mitem_t;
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
static int home_cursor, set_cursor, set_top;
static int set_direct;                /* the EQ pages were opened from Audio Lab: Back goes there */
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
static int bat_cursor;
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
#define SPEC_FRAME_MS 110  /* spectrum and meters redraw, ~9 Hz */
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
#define SLIDE_MS 110
static int slide_from;               /* pixels the rows start off by */
static long slide_at;
static char toast[64];
static long toast_until;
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
static int smart_ids[SMART_PL_MAX];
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
static int opt_fade;
static const char *const fade_names[] = {"Off", "0.3 s", "0.6 s", "1 s", "2 s"};
static const int fade_ms_of[] = {0, 300, 600, 1000, 2000};
#define N_FADE 5

/* Now Playing shows the lyrics (an .lrc beside the track, or the tags) in
 * place of the spectrum. */
/* What the Now Playing stage shows. */
enum { VIEW_SPECTRUM, VIEW_LYRICS, VIEW_COVER, VIEW_WAVE, N_VIEWS };
static int opt_view;
#define COVER_BOX 122                /* the stage is 124 high with its outline */
static char cov_dir[LIB_PATH];      /* folder whose cover was asked for */
static int cov_wait;                 /* asked, no answer yet */
static lyrics_t lyr;
static char lyr_for[LIB_PATH];       /* the track lyr was read for */
static int drawn_lyr = -2;           /* the lyric line last drawn */

/* Balance, half-dB (engine_set_balance). Play on its row edits it with
 * Next and Prev; Play or Back keeps it. */
static int bal_edit;

/* Equalizer (Settings > Volume > Equalizer). eq_cfg is what plays; eq_custom keeps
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

/* Crossfeed level (Settings > Volume > Crossfeed), XF_LEVELS values, Off by default. */
static int opt_xfeed;
static const char *const xfeed_names[XF_LEVELS] = {"Off", "Low", "Medium", "High"};

/* Volume at power on: 0 keeps the last one, else a fixed volume step. */
static int opt_bootvol;
static const char *const bootvol_names[] = {"Last used", "-12 dB", "-18 dB",
                                            "-24 dB", "-30 dB", "-36 dB"};
static const int bootvol_step[] = {0, 16, 14, 12, 10, 8};
#define N_BOOTVOL 6

/* Buttons: in Now Playing each of the five keys can do another key's job.
 * key_map[physical] = job, both in key_acts order. Menus and lists keep the
 * printed keys, so a bad mapping can always be undone. */
#define N_KEYS 5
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
    "THUNDERCOCK", "WALKMAN V1", "SEES-03", "MIDNIGHT"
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
static const char *const autooff_names[] = {"Off", "10 min", "20 min", "30 min", "60 min"};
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
static const char *const playidle_names[] = {"Off", "1 h", "2 h", "3 h", "4 h"};
#define N_PLAYIDLE 5

/* USB storage: the card goes to the computer over the cable (v1-usbdisk adds
 * a disk to the ADB gadget), and comes back when the computer ejects it. */
enum { USB_OFF, USB_STARTING, USB_ON, USB_ENDING };
static int usb_state;
static int usb_ro;                  /* 0=RW (lun.0/ro=0), 1=RO (lun.0/ro=1) */
static char usb_msg[64];
static long usb_force_until;        /* a second Back before then ends it anyway */
static long usb_poll_at;

/* Card writes (and reads) over a window, from /sys/block/mmcblk0/stat: the
 * USB storage screen and the plug screen show the rate and the total. The
 * V1 cannot know a file's size, so there is no percentage. */
static usbplug_sample_t io_s;       /* last sample (also the cable and ADB) */
static unsigned long long io_base_wr, io_prev_wr;
static long io_prev_ms, io_last_write_ms;
static unsigned io_kbs;

/* Plug screen: drawn over the current screen when a cable goes in (the
 * battery goes from discharging to Charging/Full). Back or Charge only
 * closes it and leaves the screen and the music as they were. */
#define N_PLUG_ROWS 4
enum { PLUG_CHARGE, PLUG_STORAGE, PLUG_DAC, PLUG_HOME };
#define PLUG_POLL_MS 2000           /* the charging status, to see the cable go in */
#define PLUG_SAMPLE_MS 1000         /* the plug screen's figures */
static int plug_on, plug_cursor, plug_confirm;
static int plug_prev = -1;          /* last charging reading; -1: none yet (boot) */
static long plug_poll_ms, plug_sample_ms;
static void io_reset(long now_ms);
static int io_update(long now_ms);

/* Automatic USB Inspector overlay (auto-opens on device connect, closes on disconnect). */
#define USBI_POLL_MS 1000
enum { USBI_TAB_ID = 0, USBI_TAB_CAPS, USBI_TAB_IFACE, USBI_TAB_NOTES, N_USBI_TABS };
static usbi_monitor_t usbi_mon;
static int usbi_inited, usbi_on, usbi_tab, usbi_scroll;
static long usbi_poll_ms;
static long usbi_quiet_until;   /* what is plugged in at start does not open the screen */

/* Configurable device name (default: THUNDERCOCK; on-device rename UI in backlog). */
#define V1_DEFAULT_DEVICE_NAME "THUNDERCOCK"
static char opt_device_name[32] = V1_DEFAULT_DEVICE_NAME;

/* USB DAC (UAC2 Async + Dual CS43131 hardware passthrough volume) state. */
#define N_DAC_ROWS 4
static v1_uac2_state_t uac2;
static int dac_cursor;
static v1_dac_probe_t dac_probe;
static int dac_probed;
static long last_uac2_tick_ms;
static long last_uac2_draw_ms;

static int uac2_active(void)
{
    return uac2.mode == V1_UAC2_STREAMING || uac2.mode == V1_UAC2_MUTED;
}

static const char *dac_filter_name(int f)
{
    return f == V1_DAC_FILT_NOS ? "NOS" : f == V1_DAC_FILT_SLOW ? "Slow" : "Fast";
}

static void uac2_rate_short(uint32_t hz, char *out, unsigned size)
{
    if (hz % 1000u == 0)
        snprintf(out, size, "%uk", (unsigned)(hz / 1000u));
    else
        snprintf(out, size, "%u.%uk", (unsigned)(hz / 1000u), (unsigned)((hz % 1000u) / 100u));
}

static void uac2_rate_khz(uint32_t hz, char *out, unsigned size)
{
    if (hz % 1000u == 0)
        snprintf(out, size, "%u kHz", (unsigned)(hz / 1000u));
    else
        snprintf(out, size, "%u.%u kHz", (unsigned)(hz / 1000u), (unsigned)((hz % 1000u) / 100u));
}

static void uac2_vol_text(uint8_t steps, char *out, unsigned size)
{
    if (steps >= V1_UAC2_VOL_MAX_STEPS) {
        snprintf(out, size, "MUTE");
        return;
    }
    int db10 = v1_uac2_volume_db_x10(steps);
    int mag = db10 < 0 ? -db10 : db10;
    if (mag == 0)
        snprintf(out, size, "0.0 dB");
    else
        snprintf(out, size, "-%d.%d dB", mag / 10, mag % 10);
}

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

const char *ui_toast_text(void) { return toast; }
static char now_lines[2][LIB_PATH];  /* Now Playing's title as drawn */

const char *ui_now_title_line(int i)
{
    return now_lines[i == 1];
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
    return cur_path[0] && engine_state() != ENG_STOPPED;
}

static int rows(void)
{
    return (HELP_Y - LIST_Y - (mini_on() ? MINI_H : 0)) / ROW_H;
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

static unsigned plays_gen;   /* bumped on every change of plays[] */

static void build_top(void)
{
    static int ids[PLAYS_MAX];
    plays_gen++;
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

/* Path of list entry i (not a play position). */
static int item_path(int i, char *out, unsigned size)
{
    if (psrc == SRC_PATHS) {
        snprintf(out, size, "%s", ppaths[i]);
        return 0;
    }
    return lib_join(out, size, pdir, plist[i].name);
}

static int play_count(const char *path)
{
    for (int i = 0; i < nplays; i++)
        if (strcmp(plays[i].path, path) == 0)
            return plays[i].n;
    return 0;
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
static char taken[LIB_MAX];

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
    for (int i = 0; i < nplist; i++)
        order[i] = i;
    *pos_out = first;
    if (!opt_shuffle || nplist < 2)
        return;
    char p[LIB_PATH];
    for (int i = 0; i < nplist; i++) {
        int w = 1;
        fold[i] = (unsigned)i;
        if (item_path(i, p, sizeof p) == 0) {
            int c = play_count(p);
            w = 1 + (c < 10 ? c : 10);
            fold[i] = folder_hash(p);
        }
        double u = (rand() + 1.0) / (RAND_MAX + 2.0);
        okeys[i].key = -log(u) / w;
        okeys[i].idx = i;
        taken[i] = 0;
    }
    qsort(okeys, (size_t)nplist, sizeof okeys[0], cmp_okey);
    taken[first] = 1;
    order[0] = first;
    unsigned prev = fold[first];
    int start = 0;
    for (int pos = 1; pos < nplist; pos++) {
        while (start < nplist && taken[okeys[start].idx])
            start++;
        int pick = -1, seen = 0;
        for (int k = start; k < nplist && seen < 24; k++) {
            int c = okeys[k].idx;
            if (taken[c])
                continue;
            seen++;
            if (fold[c] != prev) {
                pick = c;
                break;
            }
            if (pick < 0)
                pick = c;   /* fallback: the first one in order */
        }
        order[pos] = pick;
        taken[pick] = 1;
        prev = fold[pick];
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
            if (!chain_ents[i].is_dir) {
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
        if (chain_ents[i].is_dir)
            continue;
        if (strcmp(chain_ents[i].name, first) == 0)
            at = nplist;
        plist[nplist++] = chain_ents[i];
    }
    snprintf(pdir, sizeof pdir, "%s", folder);
    build_order(at, &pidx);
    from_queue = 0;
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

static int cue_playing = 0;
static int cue_track_idx = -1;
static char cue_audio_path[LIB_PATH];
static void cue_sync_live(void);
static int cue_jump_track(int track_idx, int show_msg);
static int cue_skip(int dir);
static void siggen_stop(void);

/* Loads and plays `path`; show: switch to Now Playing. */
static void start_track(const char *path, int show)
{
    siggen_stop();
    if (bleui_on()) {
        bleui_close();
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

/* Plays list entry pos; show: switch to Now Playing. */
static void play_pos_show(int pos, int show)
{
    char path[LIB_PATH];
    if (pl_path(pos, path, sizeof path) != 0)
        return;
    pidx = pos;
    from_queue = 0;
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
static char f_aa[TAG_MAX];           /* the album's album artist, when f_aa_on */
static int f_aa_on;
static char f_genre[TAG_MAX];        /* Genres: the tracks of this genre; "" = none */
static int art_cursor, art_top, alb_cursor, alb_top, trk_cursor, trk_top;
static mode_t_ alb_back = MODE_HOME, trk_back = MODE_ALBUMS;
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
    int c = strcasecmp(x->album, y->album);
    if (!c)
        c = strcasecmp(x->albumartist, y->albumartist);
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
    sel_t s = {f_artist, f_album, f_aa_on ? f_aa : NULL, f_genre};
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
        /* An artist's albums start with "All tracks". */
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
    int c = strcasecmp(genre_of(x), genre_of(y));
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
    search_run(1);
    build_artists();
    build_genres();
    int n = select_ids("", "", v_ids);
    n_albums_all = group_albums(n);
    build_albums();
    build_tracks();
    clamp_cursor(&gen_cursor, &gen_top, ngen);
    clamp_cursor(&art_cursor, &art_top, nart);
    clamp_cursor(&alb_cursor, &alb_top, nalb);
    clamp_cursor(&trk_cursor, &trk_top, ntrk);
    dirty = 1;
}

static void open_albums(const char *artist, mode_t_ back)
{
    snprintf(f_artist, sizeof f_artist, "%s", artist);
    f_album[0] = f_genre[0] = '\0';
    f_aa_on = 0;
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
    case MODE_GENRES:
        return ngen ? genre_of(ix(gen[i].rep)) : NULL;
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
        f_genre[0] = '\0';
        if (alb[alb_cursor].rep < 0) {
            f_album[0] = '\0';
            f_aa_on = 0;
        } else {
            const idx_track_t *r = ix(alb[alb_cursor].rep);
            snprintf(f_album, sizeof f_album, "%s", r->album);
            snprintf(f_aa, sizeof f_aa, "%s", r->albumartist);
            f_aa_on = 1;
        }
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
                snprintf(msg, sizeof msg, "None of its %d tracks are on the card", plm.missing);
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
    long long step = key_repeats < 15 ? 3000 : key_repeats < 40 ? 8000 : 20000;
    long long to = (long long)el + dir_sign * step;
    if (to < 0)
        to = 0;
    if (len && (unsigned long long)to >= len)
        to = (long long)len - 1000;
    engine_seek((unsigned long long)to);
    dirty = 1;
}

/* Next (d > 0) or previous track. show: a previous track opens Now Playing
 * (the keys do; a remote command keeps the screen as it is). Returns 0 when
 * there was no next track. */
static int do_skip_show(int d, int show)
{
    if (cue_playing)
        return cue_skip(d) == 0;
    if (d > 0) {
        char path[LIB_PATH];
        int pos, kind = decide_next(0, path, sizeof path, &pos);
        if (!play_next_of(kind, path, pos)) {
            show_toast("End of the list");
            return 0;
        }
    } else {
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

static void now_action(action_t a)
{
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
        dirty = 1;
        break;
    default:
        break;
    }
}

static void open_dac(void)
{
    if (!dac_probed) {
        v1_dac_probe_dual(&dac_probe);
        dac_probed = 1;
    }
    dac_cursor = 0;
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

int ui_dac_set_streaming(int on)
{
    if (on)
        siggen_stop();
    if (!dac_probed) {
        v1_dac_probe_dual(&dac_probe);
        dac_probed = 1;
    }
    /* Single UDC exclusivity: detach USB mass storage before claiming UAC2 */
    if (on && usb_state != USB_OFF) {
        (void)run_tool(env_or("PLAYER_USBDISK", "/usr/data/bin/v1-usbdisk"), "off --detached");
        usb_state = USB_OFF;
    }
    int rc = v1_uac2_set_mode(&uac2, on ? 1 : 0, 0);
    if (rc == 0) {
        if (on && engine_state() == ENG_PLAYING)
            engine_toggle_pause();
        last_uac2_tick_ms = now_cache;
        last_uac2_draw_ms = now_cache;
        dirty = 1;
    }
    return rc;
}

int ui_dac_set_rate(uint32_t hz)
{
    int rc = v1_uac2_set_sample_rate(&uac2, hz, 0);
    if (rc == 0) {
        settings_save_int("dac_rate", (int)hz);
        dirty = 1;
    }
    return rc;
}

int ui_dac_set_hw_vol(int steps)
{
    if (steps < 0)
        steps = 0;
    if (steps > (int)V1_UAC2_VOL_MAX_STEPS)
        steps = (int)V1_UAC2_VOL_MAX_STEPS;
    int rc = v1_uac2_set_hw_volume(&uac2, (uint8_t)steps, 0);
    if (rc == 0) {
        settings_save_int("dac_hw_vol", steps);
        vol_shown = 1;
        vol_until_ms = now_cache + 1600;
        dirty = 1;
    }
    return rc;
}

int ui_dac_set_filter(int filter)
{
    if (filter < 0 || filter > 2)
        return -1;
    int rc = v1_uac2_set_filter(&uac2, (v1_dac_filter_t)filter, 0);
    if (rc == 0) {
        settings_save_int("dac_filter", filter);
        dirty = 1;
    }
    return rc;
}

int ui_dac_set_gain(int high_gain)
{
    int rc = v1_uac2_set_gain(&uac2, high_gain ? 1 : 0, 0);
    if (rc == 0) {
        settings_save_int("dac_gain", high_gain ? 1 : 0);
        dirty = 1;
    }
    return rc;
}

void ui_dac_get_state(v1_uac2_state_t *out)
{
    if (out)
        *out = uac2;
}

void ui_dac_get_probe(v1_dac_probe_t *out)
{
    if (!dac_probed) {
        v1_dac_probe_dual(&dac_probe);
        dac_probed = 1;
    }
    if (out)
        *out = dac_probe;
}

static void dac_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
        dac_cursor = (dac_cursor + 1) % N_DAC_ROWS;
        dirty = 1;
        break;
    case ACT_PREV:
        dac_cursor = (dac_cursor + N_DAC_ROWS - 1) % N_DAC_ROWS;
        dirty = 1;
        break;
    case ACT_PLAYPAUSE:
        if (dac_cursor == 0) {
            int next_on = !uac2_active();
            if (ui_dac_set_streaming(next_on) == 0) {
                char rbuf[16], msg[64];
                uac2_rate_khz(uac2.sample_rate_hz, rbuf, sizeof rbuf);
                if (next_on) {
                    if (uac2.simulated)
                        snprintf(msg, sizeof msg, "USB DAC: simulated (no uac_sa)");
                    else
                        snprintf(msg, sizeof msg, "UAC2 async live · %s", rbuf);
                } else {
                    snprintf(msg, sizeof msg, "USB DAC standby");
                }
                show_toast(msg);
            }
        } else if (dac_cursor == 1) {
            uint32_t next_hz = v1_uac2_next_sample_rate(uac2.sample_rate_hz, 1);
            if (ui_dac_set_rate(next_hz) == 0) {
                char rbuf[16], msg[64];
                uac2_rate_khz(uac2.sample_rate_hz, rbuf, sizeof rbuf);
                snprintf(msg, sizeof msg, uac2.hw_i2c_applied
                         ? "PCM sample rate: %s"
                         : "Staged rate: %s (dry-run)", rbuf);
                show_toast(msg);
            }
        } else if (dac_cursor == 2) {
            int nf = ((int)uac2.filter + 1) % 3;
            if (ui_dac_set_filter(nf) == 0) {
                char msg[56];
                snprintf(msg, sizeof msg, uac2.hw_i2c_applied
                         ? "CS43131 filter: %s"
                         : "Staged filter: %s (dry-run)", dac_filter_name(nf));
                show_toast(msg);
            }
        } else {
            int ng = !uac2.gain_high;
            if (ui_dac_set_gain(ng) == 0) {
                if (uac2.hw_i2c_applied)
                    show_toast(ng ? "CS43131 gain: High (2.0 Vrms)"
                                  : "CS43131 gain: Low (1.0 Vrms)");
                else
                    show_toast(ng ? "Staged gain: High (dry-run)"
                                  : "Staged gain: Low (dry-run)");
            }
        }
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

static int modem_tx(void)
{
    siggen_stop();
    if (modem_n <= 0)
        modem_load_messages();
    if (engine_state() != ENG_STOPPED) {
        show_toast("Stop playback first");
        return -1;
    }
    const modem_msg_t *m = &modem_msgs[modem_idx];
    unsigned len = (unsigned)strlen(m->text);
    if (len == 0 || len > MODEM_MAX_PAYLOAD) {
        show_toast("Empty modem payload");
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
        show_toast("Modem TX failed");
        return -1;
    }
    modem_tx_count++;
    modem_last_frames = written;
    {
        char msg[48];
        snprintf(msg, sizeof msg, "FSK sent: %.24s (%uB)", m->label, len);
        show_toast(msg);
    }
    dirty = 1;
    return 0;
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

static int ir_total_rows(void) { return 3 + ir_count_in_cat_all(ir_cat); }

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
        if (show_msg) show_toast("Invalid IR carrier rate");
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
        if (show_msg) show_toast("IR encode failed");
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
        snprintf(msg, sizeof msg, "IR sent: %s (%u kHz)", p->name, p->optical_hz / 1000u);
        show_toast(msg);
    }
    return 0;
}

static int ir_tx(void)
{
    if (engine_state() != ENG_STOPPED) {
        show_toast("Stop playback first");
        return -1;
    }
    v1_ir_preset_t p;
    if (!ir_get_preset_any(ir_preset_idx, &p))
        return -1;
    int rc = ir_tx_one(&p, ir_preset_idx, 1);
    dirty = 1;
    return rc;
}

static int ir_sweep_tx(v1_ir_cat_t cat)
{
    if (engine_state() != ENG_STOPPED) {
        show_toast("Stop playback first");
        return -1;
    }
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
        show_toast("No IR power codes in scope");
        return -1;
    }
    ir_last_frames = total_frames;
    {
        char msg[48];
        snprintf(msg, sizeof msg, "IR sweep: %d %s power codes",
                 sent, cat == V1_IR_CAT_TV ? "TV" : cat == V1_IR_CAT_PROJ ? "Proj" : "TV+Proj");
        show_toast(msg);
    }
    dirty = 1;
    return sent;
}

static void ir_action(action_t a)
{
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
                snprintf(msg, sizeof msg, "IR library: %s (%d)",
                         v1_ir_cat_name(ir_cat), ir_count_in_cat_all(ir_cat));
                show_toast(msg);
            }
            dirty = 1;
        } else if (ir_cursor == 1) {
            ir_rate = (ir_rate == 48000u) ? 96000u : 48000u;
            show_toast(ir_rate == 96000u ? "IR carrier PCM: 96 kHz" : "IR carrier PCM: 48 kHz");
            dirty = 1;
        } else if (ir_cursor == 2) {
            (void)ir_sweep_tx(ir_cat);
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
static const char *const sig_level_names[] = { "-12 dBFS", "-6 dBFS", "-3 dBFS" };
static const char *const sig_wave_names[] = { "Sine", "Square", "Pink Noise", "20-20k Sweep" };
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
    dirty = 1;
}

static int siggen_start(void)
{
    if (sig_thread_alive) {
        pthread_mutex_lock(&sig_mu);
        int alive = sig_running;
        pthread_mutex_unlock(&sig_mu);
        if (alive)
            return 0;
        siggen_stop();
    }
    if (engine_state() != ENG_STOPPED) {
        show_toast("Stop playback first");
        return -1;
    }
    if (audio_open(48000u, 2) != 0) {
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
        show_toast("SigGen thread failed");
        return -1;
    }
    sig_thread_alive = 1;
    sig_last_draw_ms = now_cache;
    {
        static const char *const ch_short[4] = { "L=R", "L=-R", "L-Only", "R-Only" };
        char msg[48];
        snprintf(msg, sizeof msg, "SigGen LIVE: %s %s",
                 sig_wave_names[sig_wave], ch_short[sig_invert_r & 3]);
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

static int siggen_emit_burst(void)
{
    siggen_stop();
    if (engine_state() != ENG_STOPPED) {
        show_toast("Stop playback first");
        return -1;
    }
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
        static const char *const ch_short[4] = { "L=R", "L=-R", "L-Only", "R-Only" };
        char msg[48];
        snprintf(msg, sizeof msg, "SigGen: %s %s",
                 sig_wave_names[sig_wave], ch_short[sig_invert_r & 3]);
        show_toast(msg);
    }
    dirty = 1;
    return 0;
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
                "Channel: In-Phase (L=R)",
                "Channel: Inverted (L=-R)",
                "Channel: Left Driver Only",
                "Channel: Right Driver Only"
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
                show_toast("SigGen stopped");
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
    { "GitHub Ops",   "Demo · RFC 6238", "JBSWY3DPEHPK3PXP",
      "Lab Wi-Fi QR", "WIFI:T:WPA;S:V1-AudioLab;P:CS43131-V1;;" },
    { "Lab SSH Root", "Demo · RFC 6238", "GEZDGNBVGY3TQOJQ",
      "V1 SSH Key QR", "ssh-ed25519 V1-THUNDERCOCK@10.66.0.1" },
    { "HomeLab VPN",  "Demo · RFC 6238", "MFRGGZDFMZTWQ2LK",
      "TOTP Provision", "otpauth://totp/V1:Ops?secret=JBSWY3DPEHPK3PXP" },
};
#define N_VAULT_DEMO ((int)(sizeof vault_demo_entries / sizeof vault_demo_entries[0]))

static v1_vault_entry_t vault_entries[V1_VAULT_MAX_ENTRIES];
static int vault_n = 0;
static int vault_from_card = 0;
static int vault_idx = 0;
static int vault_qr = 0;
static int64_t vault_drawn_sec = 0;
static int vault_clock_override_on = 0;
static int64_t vault_clock_override_sec = 0;

static void vault_load_entries(void)
{
    int loaded = root[0] ? v1_vault_load_card(root, vault_entries, V1_VAULT_MAX_ENTRIES) : -1;
    if (loaded > 0) {
        vault_n = loaded;
        vault_from_card = 1;
    } else {
        for (int i = 0; i < N_VAULT_DEMO; i++)
            vault_entries[i] = vault_demo_entries[i];
        vault_n = N_VAULT_DEMO;
        vault_from_card = 0;
    }
    if (vault_idx < 0 || vault_idx >= vault_n)
        vault_idx = 0;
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
    vault_load_entries();
    mode = MODE_VAULT;
    dirty = 1;
}

static void vault_action(action_t a)
{
    if (vault_n <= 0)
        vault_load_entries();
    switch (a) {
    case ACT_NEXT:
        vault_idx = (vault_idx + 1) % vault_n;
        dirty = 1;
        break;
    case ACT_PREV:
        vault_idx = (vault_idx + vault_n - 1) % vault_n;
        dirty = 1;
        break;
    case ACT_PLAYPAUSE:
        vault_qr = !vault_qr;
        show_toast(vault_qr ? "QR display active" : "TOTP token view");
        dirty = 1;
        break;
    case ACT_BACK:
        mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        dirty = 1;
        break;
    default:
        break;
    }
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

/* ---- MicroSD Hex Viewer & FIPS 180-4 SHA-256 Verifier (Tools > Hex / SHA-256) ---- */
#define HEX_FILES_MAX 32
#define HEX_PAGE_BYTES 48u
static char hex_paths[HEX_FILES_MAX][LIB_PATH];
static char hex_labels[HEX_FILES_MAX][48];
static int hex_n = 0;
static int hex_idx = 0;
static unsigned hex_offset = 0;
static unsigned hex_file_size = 0;
static uint8_t hex_buf[HEX_PAGE_BYTES];
static size_t hex_buf_len = 0;
static char hex_sha256[65] = "";

static void hex_add_dir(const char *sub)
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
    while ((de = readdir(d)) != NULL && hex_n < HEX_FILES_MAX) {
        if (de->d_name[0] == '.')
            continue;
        char full[LIB_PATH];
        if (lib_join(full, sizeof full, dpath, de->d_name) != 0)
            continue;
        struct stat st;
        if (stat(full, &st) != 0 || !S_ISREG(st.st_mode))
            continue;
        snprintf(hex_paths[hex_n], sizeof hex_paths[hex_n], "%s", full);
        {
            char a[17], b[47];
            gfx_utf8_prefix(b, sizeof b, de->d_name, sub && *sub ? 28 : 46);
            if (sub && *sub)
                snprintf(hex_labels[hex_n], sizeof hex_labels[hex_n], "%s/%s",
                         gfx_utf8_prefix(a, sizeof a, sub, 16), b);
            else
                snprintf(hex_labels[hex_n], sizeof hex_labels[hex_n], "%s", b);
        }
        hex_n++;
    }
    closedir(d);
}

static void hex_scan_card(void)
{
    hex_n = 0;
    hex_add_dir("");
    hex_add_dir("ir");
    hex_add_dir("AutoEQ");
    /* Also include first-level music album folders */
    DIR *d = opendir(root);
    if (d) {
        struct dirent *de;
        while ((de = readdir(d)) != NULL && hex_n < HEX_FILES_MAX) {
            if (de->d_name[0] == '.') continue;
            if (strcmp(de->d_name, "ir") == 0 || strcmp(de->d_name, "AutoEQ") == 0)
                continue;
            char sub[LIB_PATH];
            if (lib_join(sub, sizeof sub, root, de->d_name) != 0)
                continue;
            struct stat st;
            if (stat(sub, &st) == 0 && S_ISDIR(st.st_mode))
                hex_add_dir(de->d_name);
        }
        closedir(d);
    }
    if (hex_idx >= hex_n)
        hex_idx = 0;
}

static void hex_load_page(void)
{
    hex_buf_len = 0;
    hex_file_size = 0;
    if (hex_n == 0 || hex_idx < 0 || hex_idx >= hex_n)
        return;
    struct stat st;
    if (stat(hex_paths[hex_idx], &st) == 0)
        hex_file_size = (unsigned)st.st_size;
    if (hex_offset >= hex_file_size && hex_file_size > 0)
        hex_offset = 0;
    FILE *f = fopen(hex_paths[hex_idx], "rb");
    if (!f)
        return;
    if (hex_offset > 0)
        (void)fseek(f, (long)hex_offset, SEEK_SET);
    hex_buf_len = fread(hex_buf, 1, sizeof hex_buf, f);
    fclose(f);
}

int ui_hex_hash(void)
{
    hex_sha256[0] = '\0';
    if (hex_n == 0 || hex_idx < 0 || hex_idx >= hex_n)
        return -1;
    if (v1_sha256_file_hex(hex_paths[hex_idx], hex_sha256) != 0)
        return -1;
    dirty = 1;
    return 0;
}

static void open_hex(void)
{
    hex_scan_card();
    hex_offset = 0;
    hex_load_page();
    (void)ui_hex_hash();
    mode = MODE_HEX;
    dirty = 1;
}

static void hex_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
        if (hex_n > 0) {
            hex_idx = (hex_idx + 1) % hex_n;
            hex_offset = 0;
            hex_load_page();
            (void)ui_hex_hash();
            dirty = 1;
        }
        break;
    case ACT_PREV:
        if (hex_n > 0) {
            hex_idx = (hex_idx + hex_n - 1) % hex_n;
            hex_offset = 0;
            hex_load_page();
            (void)ui_hex_hash();
            dirty = 1;
        }
        break;
    case ACT_PLAYPAUSE:
        if (hex_file_size > HEX_PAGE_BYTES) {
            hex_offset += HEX_PAGE_BYTES;
            if (hex_offset >= hex_file_size)
                hex_offset = 0;
            hex_load_page();
        } else {
            (void)ui_hex_hash();
            show_toast("SHA-256 verified");
        }
        dirty = 1;
        break;
    case ACT_BACK:
        mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        dirty = 1;
        break;
    default:
        break;
    }
}

void ui_hex_open(void) { home_group = -1; open_hex(); }

int ui_hex_select(int idx)
{
    if (hex_n == 0)
        hex_scan_card();
    if (idx < 0 || idx >= hex_n)
        return -1;
    hex_idx = idx;
    hex_offset = 0;
    hex_load_page();
    (void)ui_hex_hash();
    dirty = 1;
    return 0;
}

int ui_hex_set_offset(unsigned offset)
{
    hex_offset = offset;
    hex_load_page();
    dirty = 1;
    return 0;
}

void ui_hex_status(int *idx, int *count, unsigned *offset, unsigned *file_size,
                   char *name, size_t ncap, char *sha256, size_t scap)
{
    if (hex_n == 0)
        hex_scan_card();
    if (idx) *idx = hex_idx;
    if (count) *count = hex_n;
    if (offset) *offset = hex_offset;
    if (file_size) *file_size = hex_file_size;
    if (name && ncap)
        snprintf(name, ncap, "%s", (hex_n > 0 && hex_idx < hex_n) ? hex_labels[hex_idx] : "");
    if (sha256 && scap)
        snprintf(sha256, scap, "%s", hex_sha256);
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
        show_toast("Saved /card/netdiag.txt");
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
            show_toast("Refreshed net state");
        }
        break;
    case ACT_VOL_UP:
        if (net_view == 2) {
            net_target_idx = (net_target_idx + 1) % 4;
            dirty = 1;
        } else {
            (void)ui_netdiag_export();
        }
        break;
    case ACT_VOL_DOWN:
        if (net_view == 2) {
            net_port_idx = (net_port_idx + 1) % 6;
            dirty = 1;
        } else {
            (void)ui_netdiag_export();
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

/* ---- System Inspector (Tools > System Info): kernel, memory, mounts, processes ---- */
#define SYS_LIST_ROWS 7
static v1_sysinfo_t sys_info;
static int sys_view;   /* 0 summary, 1 mounts, 2 processes, 3 power */
static int sys_top;    /* first visible row of the mounts, processes or power list */
#define SYS_VIEWS 4
#define SYS_POWER_ROWS 3

static void sysinfo_refresh(void)
{
    v1_sysinfo_refresh(&sys_info);
    sys_top = 0;
}

static void open_sysinfo(void)
{
    sys_view = 0;
    sysinfo_refresh();
    mode = MODE_SYSINFO;
    dirty = 1;
}

static int sysinfo_rows(void)
{
    return sys_view == 1 ? sys_info.n_mounts : sys_view == 3 ? sys_info.n_supplies : sys_info.n_procs;
}

static int sysinfo_page(void)
{
    return sys_view == 3 ? SYS_POWER_ROWS : SYS_LIST_ROWS;
}

static void sysinfo_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
        sys_view = (sys_view + 1) % SYS_VIEWS;
        sys_top = 0;
        dirty = 1;
        break;
    case ACT_PREV:
        sys_view = (sys_view + SYS_VIEWS - 1) % SYS_VIEWS;
        sys_top = 0;
        dirty = 1;
        break;
    case ACT_PLAYPAUSE:
        sysinfo_refresh();
        show_toast("Refreshed system info");
        dirty = 1;
        break;
    case ACT_VOL_UP:
        if (sys_top > 0) {
            sys_top--;
            dirty = 1;
        }
        break;
    case ACT_VOL_DOWN:
        if (sys_top + sysinfo_page() < sysinfo_rows()) {
            sys_top++;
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

/* ---- Storage explorer (Tools > Storage): read-only folder browse ---- */
#define STOR_ROWS 6
static char stor_root[LIB_PATH];   /* where the explorer opened; BACK stops here */
static char stor_path[LIB_PATH];   /* folder being listed */
static v1_sys_entry_t stor_ents[V1_SYS_MAX_ENTRIES];
static int stor_n;
static int stor_sel;
static int stor_top;
static int stor_err;               /* folder could not be read */
static unsigned long long stor_total_kb, stor_free_kb;

static void stor_fix_top(void)
{
    if (stor_sel < stor_top)
        stor_top = stor_sel;
    if (stor_sel >= stor_top + STOR_ROWS)
        stor_top = stor_sel - STOR_ROWS + 1;
}

static void stor_reload(void)
{
    int n = v1_sys_list_dir(stor_path, stor_ents, V1_SYS_MAX_ENTRIES);
    stor_err = n < 0;
    stor_n = n < 0 ? 0 : n;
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
    snprintf(stor_root, sizeof stor_root, "%s", root);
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

static void storage_action(action_t a)
{
    switch (a) {
    case ACT_NEXT:
    case ACT_VOL_DOWN:
        if (stor_sel + 1 < stor_n) {
            stor_sel++;
            stor_fix_top();
            dirty = 1;
        }
        break;
    case ACT_PREV:
    case ACT_VOL_UP:
        if (stor_sel > 0) {
            stor_sel--;
            stor_fix_top();
            dirty = 1;
        }
        break;
    case ACT_PLAYPAUSE:
        if (stor_n > 0) {
            const v1_sys_entry_t *e = &stor_ents[stor_sel];
            if (e->is_dir) {
                stor_enter(e->name);
            } else {
                char sz[24], msg[80];
                v1_sys_format_kb(e->size_kb, sz, sizeof sz);
                snprintf(msg, sizeof msg, "%s · %s", e->name, sz);
                show_toast(msg);
            }
            dirty = 1;
        }
        break;
    case ACT_BACK:
        if (!stor_up())
            mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        dirty = 1;
        break;
    default:
        break;
    }
}

/* ---- Read-Only Rescue ISO / .img USB Mount (Tools > Rescue ISO) ---- */
static v1_iso_entry_t iso_entries[V1_ISO_MAX_ENTRIES];
static int iso_n = 0;
static int iso_idx = 0;
#define ISO_ROWS 3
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
        show_toast("No ISO image selected");
        return -1;
    }
    if (usb_state != USB_OFF) {
        show_toast("Eject USB/ISO first");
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
            show_toast("Place .iso in /card/iso/");
        }
        break;
    case ACT_VOL_UP:
        iso_scan();
        show_toast("Scanned /card/iso/");
        dirty = 1;
        break;
    case ACT_BACK:
        if (usb_iso_active && usb_state == USB_ON) {
            usb_end();
        } else {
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
    snprintf(msg, sizeof msg, "UART %d 8N1", ser_con.baud);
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
        show_toast("Serial beacon TX");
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
    case ACT_VOL_UP:
        (void)v1_serial_cycle_baud(&ser_con);
        {
            char msg[32];
            snprintf(msg, sizeof msg, "Baud %d 8N1", ser_con.baud);
            show_toast(msg);
        }
        dirty = 1;
        break;
    case ACT_VOL_DOWN:
        v1_serial_toggle_freeze(&ser_con);
        show_toast(ser_con.frozen ? "Console frozen" : "Console live");
        dirty = 1;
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

static void smart_rebuild(smart_pl_kind_t kind)
{
    if (index_poll())
        index_refresh();
    const idx_t *idx = index_get();
    smart_kind = kind;
    smart_n = smart_pl_build(idx, kind, smart_playcount_cb, NULL, smart_ids, SMART_PL_MAX);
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
        show_toast("Smart list empty");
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
        int cap = n < SMART_PL_MAX ? n : SMART_PL_MAX;
        int unplayed = 0;
        for (int i = 0; i < n && unplayed < SMART_PL_MAX; i++)
            if (ui_plays_of(idx->t[i].path) == 0)
                unplayed++;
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
        if (smart_n > 0) {
            smart_cursor = (smart_cursor + 1) % smart_n;
            if (smart_cursor < smart_top) smart_top = smart_cursor;
            if (smart_cursor >= smart_top + 5) smart_top = smart_cursor - 4;
            dirty = 1;
        }
        break;
    case ACT_PREV:
        if (smart_n > 0) {
            smart_cursor = (smart_cursor + smart_n - 1) % smart_n;
            if (smart_cursor < smart_top) smart_top = smart_cursor;
            if (smart_cursor >= smart_top + 5) smart_top = smart_cursor - 4;
            dirty = 1;
        }
        break;
    case ACT_PLAYPAUSE:
        if (smart_n > 0) {
            play_paths(smart_get_path, smart_n, smart_cursor);
            dirty = 1;
        }
        break;
    case ACT_VOL_UP:
        smart_cursor = smart_top = 0;
        smart_rebuild((smart_pl_kind_t)((smart_kind + 1) % SMART_KIND_COUNT));
        dirty = 1;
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
    show_toast("Loop A set");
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
    show_toast("A-B loop active");
    dirty = 1;
    return 0;
}

int ui_ab_clear(void)
{
    ab_a = ab_b = -1;
    show_toast("A-B loop cleared");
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
    settings_save_int("view", opt_view);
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
        show_toast("Sleep: end of track");
    } else {
        sleep_until = now_cache + (long)m * 60000L;
        opt_sleep = (m == 15) ? 1 : (m == 30) ? 2 : 4;
        char msg[32];
        snprintf(msg, sizeof msg, "Sleep fade %dm", m);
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
        snprintf(out, size, "%s", sleep_mode_val == -1 ? "End of track" : "Off");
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
static int cue_loaded = 0;
static int cue_cursor = 0;
static int cue_top = 0;

int ui_cue_open_path(const char *cue_path)
{
    if (!cue_path || !*cue_path)
        return -1;
    FILE *f = fopen(cue_path, "rb");
    if (!f) {
        show_toast("Cannot read CUE sheet");
        return -1;
    }
    char *buf = malloc(65536u);
    if (!buf) {
        fclose(f);
        return -1;
    }
    size_t rd = fread(buf, 1, 65535u, f);
    buf[rd] = '\0';
    fclose(f);
    int rc = cue_parse(buf, 0, &active_cue);
    free(buf);
    if (rc != 0 || active_cue.ntracks <= 0) {
        show_toast("Invalid CUE sheet");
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
        show_toast("No .cue sheet on card");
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
    cue_track_t *last = &active_cue.tracks[active_cue.ntracks - 1];
    if (total > last->start_ms && last->end_ms == 0)
        last->end_ms = total;

    unsigned long long el = engine_elapsed_ms();
    if (opt_repeat == REP_ONE && cue_track_idx >= 0 && cue_track_idx < active_cue.ntracks) {
        const cue_track_t *cur = &active_cue.tracks[cue_track_idx];
        if (cur->end_ms > cur->start_ms && el >= cur->end_ms) {
            engine_seek((unsigned long long)cur->start_ms);
            dirty = 1;
            return;
        }
    }
    int live_idx = cue_track_at_ms(&active_cue, el);
    if (live_idx >= 0 && live_idx != cue_track_idx) {
        cue_apply_track_tags(live_idx);
        dirty = 1;
    }
}

static int cue_jump_track(int track_idx, int show_msg)
{
    if (!cue_loaded || track_idx < 0 || track_idx >= active_cue.ntracks)
        return -1;
    const cue_track_t *tr = &active_cue.tracks[track_idx];
    char audio_path[LIB_PATH];
    if (lib_join(audio_path, sizeof audio_path, active_cue_dir, active_cue.file) != 0)
        return -1;

    int same_live = cue_playing && cur_path[0] &&
                    strcmp(cur_path, audio_path) == 0 &&
                    engine_state() != ENG_STOPPED;
    if (same_live) {
        engine_seek((unsigned long long)tr->start_ms);
    } else {
        siggen_stop();
        if (engine_play_at(audio_path, (unsigned long long)tr->start_ms) != 0) {
            show_toast("CUE backing file missing");
            return -1;
        }
        track_info(audio_path);
        pidx = -1;
        from_queue = 0;
        engine_set_next(NULL);
        pos_save_at = now_cache + POS_SAVE_MS;
    }
    cue_playing = 1;
    snprintf(cue_audio_path, sizeof cue_audio_path, "%s", audio_path);
    cue_apply_track_tags(track_idx);
    if (show_msg) {
        char msg[48];
        snprintf(msg, sizeof msg, "CUE #%02d: %.32s", tr->number, tr->title);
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
        show_toast("End of CUE sheet");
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

void ui_wifi_radar_open(void)
{
    wifi_back = MODE_HOME;
    wifi_open_radar();
    mode = MODE_WIFI;
    dirty = 1;
}

void ui_wifi_radar_scan(void)
{
    wifi_trigger_scan();
    dirty = 1;
}

int ui_wifi_radar_export_csv(void)
{
    errno = 0;
    int n = wifi_export_bssid_csv(NULL, 0);
    if (n >= 0)
        show_toast("BSSID CSV logged to microSD");
    else
        fail_toast("CSV write failed", errno, "");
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
    show_toast("Resumed folder bookmark");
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
static void order_name(char *out, unsigned size);
static void aeq_open(void);
static void aeq_pick(int i);

void ui_autoeq_open(void)
{
    mode = MODE_SETTINGS;
    aeq_open();
    dirty = 1;
}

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
        show_toast("AutoEQ bypassed");
        dirty = 1;
        return 0;
    }
    if (aeq_n == 0)
        (void)ui_autoeq_count();
    if (idx >= aeq_n)
        return -1;
    aeq_pick(idx);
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

enum { BAT_WIFI, BAT_OFF, N_BAT_ROWS };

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
    return mode == MODE_WIFI || mode == MODE_NETDIAG || cast_listening() || wifi_bg_active();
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
    switch (a) {
    case ACT_NEXT:
        bat_cursor = (bat_cursor + 1) % N_BAT_ROWS;
        break;
    case ACT_PREV:
        bat_cursor = (bat_cursor + N_BAT_ROWS - 1) % N_BAT_ROWS;
        break;
    case ACT_PLAYPAUSE:
        if (bat_cursor == BAT_WIFI) {
            opt_wifisave = !opt_wifisave;
            settings_save_int("wifisave", opt_wifisave);
            power_next = 0;
        } else {
            opt_autooff = (opt_autooff + 1) % N_AUTOOFF;
            settings_save_int("autooff", opt_autooff);
        }
        break;
    case ACT_BACK:
        mode = MODE_SETTINGS;   /* the topics, on Battery */
        break;
    default:
        return;
    }
    dirty = 1;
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
    if (uac2_active()) {
        show_toast("Stop USB DAC first");
        return;
    }
    save_position();
    if (hp.state != HP_OFF) {            /* one radio, one use at a time */
        if (hp_music)
            hp_to_jack("Headphones off");
        bthp_quit(&hp);
    }
    engine_halt();
    audio_close();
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

static void duck_scan_card(void)
{
    duck_n = 0;
    duck_add_dir("ducky-examples");
    if (duck_idx >= duck_n)
        duck_idx = 0;
    duck_run_ok = -2;
    duck_validate_current();
}

static void open_ducky(void)
{
    duck_scan_card();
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
        snprintf(st.msg, sizeof st.msg, "HID gadget not available");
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
        show_toast("Can't read script");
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
        show_toast("Couldn't start thread");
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
                show_toast(st.msg[0] ? st.msg : "Script error");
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
    case ACT_NEXT:
        if (duck_n > 0 && !running_now) {
            duck_idx = (duck_idx + 1) % duck_n;
            duck_run_ok = -2;
            duck_validate_current();
            dirty = 1;
        }
        break;
    case ACT_PREV:
        if (duck_n > 0 && !running_now) {
            duck_idx = (duck_idx + duck_n - 1) % duck_n;
            duck_run_ok = -2;
            duck_validate_current();
            dirty = 1;
        }
        break;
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
            mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
            dirty = 1;
        }
        break;
    default:
        break;
    }
}

static void shuffle_play(void);

/* The Settings card: its list of topics. */
static void open_settings(void)
{
    mode = MODE_SETTINGS;
    page = PAGE_TOPICS;
    set_cursor = set_top = bal_edit = eq_edit = set_direct = 0;
    dirty = 1;
}

/* Open one of the screens in the groups on Home. */
/* Bluetooth Radar (ble_ui.c). The music stops: the clicks need the jack, and
 * the radio does one thing at a time. */
static void open_radar(void)
{
    if (uac2_active()) {
        show_toast("Stop USB DAC first");
        return;
    }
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
    }
    engine_halt();
    audio_close();
    if (bleui_open(now_cache) != 0) {
        show_toast(blehw_error());
        return;
    }
    mode = MODE_BLE;
    dirty = 1;
}

static void open_tile(int t)
{
    switch (t) {
    case 1: mode = MODE_BROWSE; break;
    case 2: mode = MODE_ARTISTS; break;
    case 3: open_albums("", MODE_HOME); break;
    case 4: mode = MODE_SEARCH; s_focus = 0; break;
    case 14: mode = MODE_GENRES; break;
    case 15: open_playlists(); break;
    case 5: mode = MODE_RECENT; rec_cursor = rec_top = 0; break;
    case 6: mode = MODE_TOP; top_cursor = top_top = 0; break;
    case 7: mode = MODE_QUEUE; q_back = MODE_HOME; break;
    case 8: mode = MODE_FAVS; break;
    case 11: open_dac(); return;
    case 16: open_modem(); return;
    case 17: open_ir(); return;
    case 18: open_siggen(); return;
    case 19: open_vault(); return;
    case 20: open_hex(); return;
    case 21: open_netdiag(); return;
    case 22: open_iso(); return;
    case 12: usb_begin(); return;
    case 23:
        wifi_back = MODE_GROUP;
        wifi_open_radar();
        mode = MODE_WIFI;
        break;
    case 24: open_serial(); return;
    case 25: ui_smart_open(SMART_RECENT_ADDED); return;
    case 26: ui_smart_open(SMART_UNPLAYED); return;
    case 27: ui_smart_open(SMART_TOP_25); return;
    case 28:
        menu_mode = MODE_HOME;   /* the whole card, not the current folder */
        shuffle_play();
        return;
    case 29: ui_autoeq_open(); set_direct = 1; return;
    case 30: open_btdac(); return;
    case 31: open_ducky(); return;
    case 32: open_sysinfo(); return;
    case 33: open_storage(); return;
    case 34: open_bthp(); return;
    case 35: open_radar(); return;
    default: return;
    }
    dirty = 1;
}

/* Home card c (1-5) to its group in hgroups[]; -1: Settings, no group. */
static int card_group(int c)
{
    return c == 1 ? GRP_LIBRARY : c == 2 ? GRP_LISTS : c == HOME_AUDIOLAB ? GRP_AUDIOLAB : c == HOME_TOOLS ? GRP_TOOLS : -1;
}

/* A small heading stands above these screens in their group. */
static const struct { int tile; const char *text; } grp_heads[] = {
    {12, "USB"}, {23, "NETWORK"}, {35, "SIGNALS"}, {19, "FILES & SYSTEM"},
};
#define GRP_HEAD_H 16

static const char *grp_head(int tile)
{
    for (unsigned i = 0; i < sizeof grp_heads / sizeof grp_heads[0]; i++)
        if (grp_heads[i].tile == tile)
            return grp_heads[i].text;
    return NULL;
}

/* How many rows of the group fit in `h` pixels from row `from` on. */
static int grp_fit(const hgroup_t *g, int from, int h)
{
    int n = 0;
    for (int i = from; i < g->n; i++, n++) {
        h -= ROW1_H + (grp_head(g->tiles[i]) ? GRP_HEAD_H : 0);
        if (h < 0)
            break;
    }
    return n;
}

static void grp_scroll(const hgroup_t *g, int h)
{
    if (grp_cursor < grp_top)
        grp_top = grp_cursor;
    while (grp_cursor >= grp_top + grp_fit(g, grp_top, h))
        grp_top++;
    while (grp_top > 0 && grp_top - 1 + grp_fit(g, grp_top - 1, h) >= g->n)
        grp_top--;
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
            home_group = card_group(home_cursor);
            if (home_group < 0) {
                open_settings();
                break;
            }
            grp_cursor = 0;
            grp_top = 0;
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
        menu_add(M_VIEW);
        menu_add(M_AB);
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
        if (menu_mode == MODE_GENRES)
            return "Shuffle genre";
        if (menu_mode == MODE_PLTRACKS)
            return "Shuffle playlist";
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
    case M_AB:
        return ab_a < 0 ? "A-B repeat: set A" : ab_b < 0 ? "A-B repeat: set B" : "A-B repeat off";
    case M_VIEW:
        return opt_view == VIEW_SPECTRUM ? "Show lyrics"
               : opt_view == VIEW_LYRICS ? "Show cover"
               : opt_view == VIEW_COVER  ? "Show waves"
                                         : "Show spectrum";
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
    case M_VIEW:
        opt_view = (opt_view + 1) % N_VIEWS;
        settings_save_int("np_view", opt_view);
        break;
    case M_AB: {
        long long el = (long long)engine_elapsed_ms();
        if (ab_a < 0) {
            ab_a = el;
            show_toast("A set; Play hold again for B");
        } else if (ab_b < 0) {
            if (el < ab_a + AB_MIN_MS) {
                show_toast("B must be 1 s after A");
            } else {
                ab_b = el;
                engine_seek((unsigned long long)ab_a);
                show_toast("A-B repeat on");
            }
        } else {
            ab_a = ab_b = -1;
            show_toast("A-B repeat off");
        }
        break;
    }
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
        int n = select_menu(v_ids), added = 0;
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

/* Every setting, once. Saved values keep the names and numbers they had. */
typedef enum { R_SHUFFLE, R_REPEAT, R_CHAIN, R_RESUME, R_FADE, R_SPEED, R_SLEEP, R_SLEEPEND, R_PLAYIDLE,
               R_MAXVOL, R_BOOTVOL, R_BALANCE, R_RG, R_EQ, R_XFEED,
               R_TIMEOUT, R_BRIGHT,
               R_LOCK, R_KEY, R_KEYRESET = R_KEY + N_KEYS,
               R_DEVNAME, R_ACCENT, R_AALIST, R_USBRO, R_CARD, R_BUILD } setrow_t;
typedef struct { const char *name, *head; int n; signed char rows[9]; } set_topic_t;
static const set_topic_t set_topics[] = {
    [PAGE_PLAYING] = {"Playing", "PLAYING", 9,
                      {R_SHUFFLE, R_REPEAT, R_CHAIN, R_RESUME, R_FADE, R_SPEED, R_SLEEP, R_SLEEPEND, R_PLAYIDLE}},
    [PAGE_VOLUME] = {"Volume", "VOLUME", 6, {R_MAXVOL, R_BOOTVOL, R_BALANCE, R_RG, R_EQ, R_XFEED}},
    [PAGE_SCREEN] = {"Screen", "SCREEN", 2, {R_TIMEOUT, R_BRIGHT}},
    [PAGE_BUTTONS] = {"Buttons", "BUTTONS", 7,
                      {R_LOCK, R_KEY, R_KEY + 1, R_KEY + 2, R_KEY + 3, R_KEY + 4, R_KEYRESET}},
    [PAGE_THISV1] = {"This V1", "THIS V1", 6, {R_DEVNAME, R_ACCENT, R_AALIST, R_USBRO, R_CARD, R_BUILD}},
};
/* The list of topics. Battery and Wi-Fi are screens of their own. */
enum { TOPIC_BATTERY = -1, TOPIC_WIFI = -2 };
#define N_TOPICS 7
static const signed char topic_rows[N_TOPICS] = {PAGE_PLAYING, PAGE_VOLUME, PAGE_SCREEN, TOPIC_BATTERY,
                                                 PAGE_BUTTONS, TOPIC_WIFI, PAGE_THISV1};

static int set_count(void)
{
    return page == PAGE_TOPICS   ? N_TOPICS
           : page == PAGE_EQ     ? N_EQ_ROWS
           : page == PAGE_AUTOEQ ? (aeq_n ? aeq_n : 1)
                                 : set_topics[page].n;
}

/* Back to page p, the cursor on the row that led here. */
static void set_goto(page_t p, int cursor)
{
    page = p;
    set_cursor = cursor;
    set_top = 0;
    dirty = 1;
}

static int topic_index(page_t p)
{
    for (int i = 0; i < N_TOPICS; i++)
        if (topic_rows[i] == (int)p)
            return i;
    return 0;
}

static int set_index(page_t p, setrow_t r)
{
    for (int i = 0; i < set_topics[p].n; i++)
        if (set_topics[p].rows[i] == (int)r)
            return i;
    return 0;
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

/* Play on the Preset row: the next preset, then the owner's Custom bands
 * (when there are any), then Flat again. Picking one turns the EQ on. */
static void eq_next_preset(void)
{
    int cur = eq_preset_of(&eq_cfg);
    if (cur >= 0 && cur + 1 < EQ_N_PRESETS) {
        eq_apply_preset(&eq_cfg, cur + 1);
    } else if (cur >= 0 && eq_has_custom) {
        eq_cfg = eq_custom;
    } else {
        eq_apply_preset(&eq_cfg, 0);
    }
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

/* Play on a profile: read, fit onto the bands, play and save them. */
static void aeq_pick(int i)
{
    static aeq_profile_t prof;   /* 1.5 KB; static, not on the stack */
    eq_params_t p;
    aeq_report_t r;
    if (i < 0 || i >= aeq_n)
        return;
    int rc = aeq_load(aeq_files[i], &prof);
    if (rc == -2) {
        show_toast("Profile too big (16 KB max)");
        return;
    }
    if (rc != 0 || aeq_fit(&prof, &p, &r) != 0) {
        show_toast("No EQ filters in that file");
        return;
    }
    eq_cfg = p;
    eq_cfg.on = 1;
    eq_changed(1);
    aeq_cur = eq_cfg;
    aeq_name(aeq_files[i], aeq_cur_name, sizeof aeq_cur_name);
    aeq_has_cur = 1;
    aeq_save_cur();
    char msg[64];
    int skipped = prof.unsupported + prof.bad + prof.dropped;
    int n;
    if (r.folded)
        n = snprintf(msg, sizeof msg, "%d filters in 5 bands, %.1f dB rms", prof.n, r.rms_db);
    else
        n = snprintf(msg, sizeof msg, "Loaded: %d filter%s", r.used, r.used == 1 ? "" : "s");
    if (r.clamped && n > 0 && (unsigned)n < sizeof msg)
        n += snprintf(msg + n, sizeof msg - (unsigned)n, ", clamped");
    if (skipped && n > 0 && (unsigned)n < sizeof msg)
        snprintf(msg + n, sizeof msg - (unsigned)n, " (%d skipped)", skipped);
    show_toast(msg);
    page = PAGE_EQ;
    set_cursor = EQ_ROW_AUTOEQ;
    set_top = 0;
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

static void xfeed_step(int d)
{
    opt_xfeed = (opt_xfeed + d + XF_LEVELS) % XF_LEVELS;
    settings_save_int("crossfeed", opt_xfeed);
    engine_set_crossfeed(opt_xfeed);
}

/* Play on a row of a topic: the next value, saved at once. */
static void row_change(int r)
{
    switch (r) {
    case R_SHUFFLE: order_apply(!opt_shuffle, opt_repeat); break;
    case R_REPEAT: order_apply(opt_shuffle, (opt_repeat + 1) % 3); break;
    case R_CHAIN:
        opt_chain = !opt_chain;
        settings_save_int("chain", opt_chain);
        queue_next();
        break;
    case R_RESUME:
        opt_resume = !opt_resume;
        settings_save_int("resume", opt_resume);
        break;
    case R_FADE:
        opt_fade = (opt_fade + 1) % N_FADE;
        settings_save_int("fade", opt_fade);
        engine_set_fade(fade_ms_of[opt_fade]);
        break;
    case R_SPEED: speed_step(1); break;
    case R_SLEEP: sleep_step(1); break;
    case R_SLEEPEND:
        opt_sleepoff = !opt_sleepoff;
        settings_save_int("sleepoff", opt_sleepoff);
        break;
    case R_PLAYIDLE:
        opt_playidle = (opt_playidle + 1) % N_PLAYIDLE;
        settings_save_int("playidle", opt_playidle);
        break;
    case R_MAXVOL:
        opt_maxvol = (opt_maxvol + 1) % N_MAXVOL;
        settings_save_int("maxvol", opt_maxvol);
        if (engine_volume() > vol_cap()) {
            engine_set_volume(vol_cap());
            settings_save_volume(vol_cap());
        }
        break;
    case R_BOOTVOL:
        opt_bootvol = (opt_bootvol + 1) % N_BOOTVOL;
        settings_save_int("bootvol", opt_bootvol);
        break;
    case R_BALANCE:
        bal_edit = !bal_edit;
        if (!bal_edit)
            settings_save_int("balance", engine_balance());
        break;
    case R_RG:
        opt_rg = (opt_rg + 1) % 3;
        settings_save_int("replaygain", opt_rg);
        engine_set_replaygain(opt_rg);
        break;
    case R_EQ:
        eq_edit = 0;
        set_goto(PAGE_EQ, EQ_ROW_ON);
        break;
    case R_XFEED: xfeed_step(1); break;
    case R_TIMEOUT:
        opt_timeout = (opt_timeout + 1) % N_TIMEOUT;
        settings_save_int("timeout", opt_timeout);
        break;
    case R_BRIGHT:
        opt_bright = (opt_bright + 1) % N_BRIGHT;
        settings_save_int("brightness", opt_bright);
        backlight_level(bright_values[opt_bright]);
        break;
    case R_LOCK:
        opt_lock = !opt_lock;
        settings_save_int("keylock", opt_lock);
        break;
    case R_KEYRESET:
        for (int i = 0; i < N_KEYS; i++) {
            key_map[i] = i;
            settings_save_int(key_setting[i], i);
        }
        show_toast("Keys back to default");
        break;
    case R_DEVNAME: {
        int next = 0;
        for (int k = 0; k < N_PRESET_NAMES; k++) {
            if (strcmp(opt_device_name, preset_device_names[k]) == 0) {
                next = (k + 1) % N_PRESET_NAMES;
                break;
            }
        }
        (void)ui_set_device_name(preset_device_names[next]);
        break;
    }
    case R_ACCENT: (void)ui_set_accent((ui_theme_accent + 1) % UI_ACCENT_COUNT); break;
    case R_AALIST:
        opt_aa_list = !opt_aa_list;
        settings_save_int("aa_list", opt_aa_list);
        art_cursor = art_top = 0;
        index_refresh();
        break;
    case R_USBRO: (void)ui_usb_set_ro(!usb_ro); break;
    case R_CARD:
    case R_BUILD: break;
    default: {                                /* one of the five keys */
        int k = r - R_KEY;
        key_map[k] = (key_map[k] + 1) % N_KEYS;
        settings_save_int(key_setting[k], key_map[k]);
        break;
    }
    }
}

static void topic_open(int t)
{
    if (t == TOPIC_BATTERY) {
        mode = MODE_BATTERY;
        bat_cursor = 0;
    } else if (t == TOPIC_WIFI) {
        wifi_back = MODE_SETTINGS;
        wifi_open();
        mode = MODE_WIFI;
    } else {
        set_goto((page_t)t, 0);
    }
}

/* Play on a settings row. */
static void set_change(void)
{
    if (page == PAGE_TOPICS) {
        topic_open(topic_rows[set_cursor]);
    } else if (page == PAGE_EQ) {
        if (set_cursor == EQ_ROW_ON) {
            eq_cfg.on = !eq_cfg.on;
            eq_changed(1);
        } else if (set_cursor == EQ_ROW_PRESET) {
            eq_next_preset();
        } else if (set_cursor == EQ_ROW_AUTOEQ) {
            aeq_open();
        } else {
            eq_edit = set_cursor;
            eq_field = EQF_GAIN;
        }
    } else if (page == PAGE_AUTOEQ) {
        aeq_pick(set_cursor);
    } else {
        row_change(set_topics[page].rows[set_cursor]);
    }
    dirty = 1;
}

/* Balance edit: Next moves the sound right (the left goes down), Prev left. */
static void balance_step(int d)
{
    int b = engine_balance() + d;
    engine_set_balance(b);
    dirty = 1;
}

static void settings_action(action_t a)
{
    int n = set_count();
    if (page == PAGE_EQ && eq_edit) {
        eq_edit_action(a);
        return;
    }
    if (bal_edit) {
        if (a == ACT_NEXT || a == ACT_PREV) {
            balance_step(a == ACT_NEXT ? 1 : -1);
        } else if (a == ACT_PLAYPAUSE || a == ACT_BACK) {
            bal_edit = 0;
            settings_save_int("balance", engine_balance());
            dirty = 1;
        }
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
        if (page == PAGE_TOPICS || (set_direct && (page == PAGE_EQ || page == PAGE_AUTOEQ)))
            mode = MODE_HOME;                 /* ui_action: the group, when it came from one */
        else if (page == PAGE_EQ)
            set_goto(PAGE_VOLUME, set_index(PAGE_VOLUME, R_EQ));
        else if (page == PAGE_AUTOEQ)
            set_goto(PAGE_EQ, EQ_ROW_AUTOEQ);
        else
            set_goto(PAGE_TOPICS, topic_index(page));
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
    if (access(env_or("PLAYER_USBDISK", "/usr/data/bin/v1-usbdisk"), X_OK) != 0) {
        show_toast("v1-usbdisk is not installed");
        return;
    }
    /* Single UDC exclusivity: release UAC2 audio streaming before exporting card or ISO */
    siggen_stop();
    if (uac2_active())
        (void)v1_uac2_set_mode(&uac2, 0, 0);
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
    if (q_dirty)
        q_save();
    if (cur_path[0]) {
        snprintf(resume_path, sizeof resume_path, "%s", cur_path);
        resume_ms = engine_state() != ENG_STOPPED ? engine_elapsed_ms() : 0;
    }
    engine_halt();
    cur_path[0] = '\0';
    pidx = -1;
    if (!is_iso)
        mode = MODE_USB;
    else
        mode = MODE_ISO;
    usb_state = USB_STARTING;
    usb_poll_at = now_cache + 150;   /* draw "Connecting" first */
    snprintf(usb_msg, sizeof usb_msg, is_iso ? "Mounting read-only ISO..." : "Connecting...");
    dirty = 1;
}

static void usb_begin(void)
{
    usb_begin_common(0, NULL);
}

static void usb_begin_iso(const v1_iso_entry_t *entry)
{
    if (!entry || !v1_iso_validate_name(entry->name)) {
        show_toast("Invalid ISO filename");
        return;
    }
    usb_begin_common(1, entry);
}

static void usb_end(void)
{
    usb_state = USB_ENDING;
    usb_poll_at = now_cache + 150;
    snprintf(usb_msg, sizeof usb_msg, "Taking the card back...");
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
        show_toast("Eject USB first");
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
                         usb_iso_active ? "ISO read-only LUN active" : "Eject it there when done");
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
                    show_toast(usb_iso_active ? "Rescue ISO mount failed" : "USB storage failed");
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
            run_tool(tool, "off --detached");
            usb_state = USB_OFF;
            usb_iso_active = 0;
            usb_iso_cdrom = 0;
            usb_iso_name[0] = '\0';
            usb_iso_path[0] = '\0';
            if (was_iso && mode == MODE_ISO) {
                iso_scan();
                dirty = 1;
                break;
            }
            mode = MODE_HOME;
            home_group = -1;
        }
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
        chain_from[0] = '\0';  /* the computer may have changed the folders */
        index_start(root);     /* read what changed */
        home_cursor = resume_path[0] ? 0 : 1;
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
        snprintf(out, cap, "NO CARD STATS");
        return;
    }
    char rate[16], total[16];
    usbplug_fmt_size(io_s.sect_written - io_base_wr, total, sizeof total);
    if (io_kbs) {
        usbplug_fmt_rate(io_kbs, rate, sizeof rate);
        snprintf(out, cap, "%s · %s", rate, total);
    } else {
        snprintf(out, cap, "IDLE · %s", total);
    }
}

static const char *const plug_labels[N_PLUG_ROWS] = {
    "Charge only", "USB storage", "USB DAC", "Home"
};

static void plug_open(long now_ms)
{
    if (plug_on || mode == MODE_USB || powering_off)
        return;
    menu_on = 0;
    plug_on = 1;
    plug_cursor = PLUG_CHARGE;
    plug_confirm = 0;
    io_reset(now_ms);
    plug_sample_ms = now_ms + PLUG_SAMPLE_MS;
    if (!screen_on) {
        screen_on = 1;
        backlight_set(1);
    }
    last_key_ms = now_ms;   /* the screen timeout counts from the plug */
    dirty = 1;
}

static void plug_close(void)
{
    plug_on = 0;
    plug_confirm = 0;
    dirty = 1;
}

/* A charging reading. A rise opens the plug screen, a fall (the cable out)
 * closes it. The first reading after start only sets the baseline, so a
 * cable already in at boot does not open it. */
static void plug_note(int chg, long now_ms)
{
    chg = chg ? 1 : 0;
    if (plug_prev >= 0) {
        if (chg && !plug_prev)
            plug_open(now_ms);
        else if (!chg && plug_prev && plug_on)
            plug_close();
    }
    plug_prev = chg;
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
        case PLUG_STORAGE:
            /* The card has to leave the V1, so the music stops: ask once. */
            if (engine_state() == ENG_PLAYING && !plug_confirm) {
                plug_confirm = 1;
                break;
            }
            plug_close();
            usb_begin();
            return;
        case PLUG_DAC:
            plug_close();
            home_group = -1;
            open_dac();
            return;
        default:
            plug_close();
            home_group = -1;
            mode = MODE_HOME;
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
        /* It takes the keys and lights the screen, so not at start and never
           over music: a charger must not steal Play. */
        if (!usbi_on && (usbi_now_ms() < usbi_quiet_until || engine_state() == ENG_PLAYING))
            return 0;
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
    snprintf(toast, sizeof toast, "%s in %ld s - any key", what, (left + 999) / 1000);
    toast_until = now_ms + 1100;
    dirty = 1;
    return 1;
}

static void poweroff_now(long now_ms);

static void autooff_tick(long now_ms)
{
    if (engine_state() == ENG_PLAYING || batt_charging || usb_state != USB_OFF ||
        !opt_autooff || (bt_inited && bt_dac.state != BTD_OFF)) {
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
    if (q_dirty)
        q_save();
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

void ui_init(const char *r)
{
    usbi_ensure_init();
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
    v1_uac2_init(&uac2);
    {
        int saved_rate = settings_load_int("dac_rate", (int)V1_UAC2_DEFAULT_RATE_HZ);
        if (saved_rate > 0 && v1_uac2_rate_valid((uint32_t)saved_rate))
            (void)v1_uac2_set_sample_rate(&uac2, (uint32_t)saved_rate, 0);
        int saved_filt = settings_load_int("dac_filter", V1_DAC_FILT_FAST);
        if (saved_filt >= 0 && saved_filt <= 2)
            (void)v1_uac2_set_filter(&uac2, (v1_dac_filter_t)saved_filt, 0);
        int saved_gain = settings_load_int("dac_gain", 0) != 0;
        (void)v1_uac2_set_gain(&uac2, saved_gain, 0);
        int saved_vol = settings_load_int("dac_hw_vol", (int)V1_UAC2_VOL_DEFAULT_STEPS);
        if (saved_vol < 0)
            saved_vol = 0;
        if (saved_vol > (int)V1_UAC2_VOL_MAX_STEPS)
            saved_vol = (int)V1_UAC2_VOL_MAX_STEPS;
        (void)v1_uac2_set_hw_volume(&uac2, (uint8_t)saved_vol, 0);
    }
    dac_cursor = 0;
    dac_probed = 0;
    last_uac2_tick_ms = 0;
    last_uac2_draw_ms = 0;
    usb_ro = settings_load_int("usb_ro", 0) != 0;
    usb_apply_ro_sysfs(usb_ro);
    vault_load_entries();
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
        if (slash >= last + rl) {          /* == : right in the card's root */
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
    bleui_close();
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
    if (q_dirty)
        q_save();
}

const char *ui_dir(void)
{
    return dir;
}

const char *ui_cursor_name(void)
{
    static const char *const dac_rows[N_DAC_ROWS] = {
        "USB DAC Stream", "PCM Rate", "DAC Filter", "HW Vol · Gain"
    };
    switch (mode) {
    case MODE_GROUP:
        return home_group >= 0 ? tile_names[hgroups[home_group].tiles[grp_cursor]] : "";
    case MODE_ARTISTS:
        return nart ? cname(art[art_cursor].rep) : "";
    case MODE_ALBUMS:
        return !nalb ? "" : alb[alb_cursor].rep < 0 ? "All tracks" : ix(alb[alb_cursor].rep)->album;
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
    case MODE_DAC:
        return dac_cursor >= 0 && dac_cursor < N_DAC_ROWS ? dac_rows[dac_cursor] : "";
    case MODE_MODEM:
        return (modem_n > 0 && modem_idx >= 0 && modem_idx < modem_n)
                   ? modem_msgs[modem_idx].label : "";
    case MODE_IR: {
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
    case MODE_BLE:
        return bleui_cursor_name();
    case MODE_SIGGEN: {
        static const char *const sr[5] = { "Waveform", "Frequency", "L/R Phase", "Output Level", "Emit Burst" };
        return sig_cursor >= 0 && sig_cursor < 5 ? sr[sig_cursor] : "";
    }
    case MODE_VAULT:
        return (vault_n > 0 && vault_idx < vault_n) ? vault_entries[vault_idx].label : "";
    case MODE_HEX:
        return (hex_n > 0 && hex_idx < hex_n) ? hex_labels[hex_idx] : "";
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
                                        "storage", "bthp", "battery", "radar"};
    return (int)mode < (int)(sizeof names / sizeof names[0]) ? names[mode] : "?";
}

const char *ui_now_path(void)
{
    return cur_path;
}

static void strip_ext(char *out, unsigned size, const char *name);

const char *ui_now_title(void)
{
    static char buf[LIB_PATH];
    if (cue_playing)
        cue_sync_live();
    if (cur_tags.title[0])
        snprintf(buf, sizeof buf, "%s", cur_tags.title);
    else if (cur_path[0])
        strip_ext(buf, sizeof buf, base_name(cur_path));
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

/* ---- the quick panel ----
 * Hold Play in Now Playing: the settings wanted while a song plays, heard as
 * they change. Vol+ and Vol- move, Next and Prev change the value. */

/* What the Sound row steps through: Off, the EQ presets (Flat is Off), then
 * the owner's own bands when there are any. */
static void sound_step(int d)
{
    int p = eq_preset_of(&eq_cfg);
    int n = EQ_N_PRESETS + (eq_has_custom || p < 0);
    int i = !eq_cfg.on ? 0 : p < 0 ? EQ_N_PRESETS : p;
    i = (i + d + n) % n;
    if (i > 0 && i < EQ_N_PRESETS)
        eq_apply_preset(&eq_cfg, i);
    else if (i == EQ_N_PRESETS && eq_has_custom)
        eq_cfg = eq_custom;
    eq_cfg.on = i > 0;
    eq_changed(1);
}

static const char *sound_name(void)
{
    return eq_cfg.on && aeq_in_use() ? aeq_cur_name : eq_name();
}

/* Shuffle and repeat as one choice. */
static const char *const order_names[] = {"In order", "Shuffle", "Repeat all", "Shuffle + repeat", "Repeat one"};
#define N_ORDER 5

static int order_index(void)
{
    return opt_repeat == REP_ONE ? 4 : (opt_repeat == REP_ALL ? 2 : 0) + (opt_shuffle ? 1 : 0);
}

static void order_name(char *out, unsigned size)
{
    snprintf(out, size, "%s", order_names[order_index()]);
}

static void order_step(int d)
{
    int i = (order_index() + d + N_ORDER) % N_ORDER;
    if (i == 4)
        order_apply(opt_shuffle, REP_ONE);
    else
        order_apply(i & 1, i & 2 ? REP_ALL : REP_OFF);
}

enum { QP_SOUND, QP_XFEED, QP_SPEED, QP_ORDER, QP_SLEEP, QP_SONG, N_QP };
static int quick_cur;
static long quick_at;                 /* when it opened; it slides in from there */

static void quick_open(void)
{
    quick_on = 1;
    quick_cur = QP_SOUND;
    quick_at = now_cache;
    skip_pending = 0;
    dirty = 1;
}

static const char *quick_text(int row, char *val, unsigned size)
{
    static const char *const l[N_QP] = {"Sound", "Crossfeed", "Speed", "Order", "Sleep timer", "Song options"};
    switch (row) {
    case QP_SOUND: snprintf(val, size, "%s", sound_name()); break;
    case QP_XFEED: snprintf(val, size, "%s", xfeed_names[opt_xfeed]); break;
    case QP_SPEED: snprintf(val, size, "%s", speed_name()); break;
    case QP_ORDER: order_name(val, size); break;
    case QP_SLEEP: sleep_text(val, size); break;
    default: snprintf(val, size, "›"); break;
    }
    return l[row];
}

static void quick_action(action_t a)
{
    int d = a == ACT_PREV ? -1 : 1;
    switch (a) {
    case ACT_VOL_UP: quick_cur = (quick_cur + N_QP - 1) % N_QP; break;
    case ACT_VOL_DOWN: quick_cur = (quick_cur + 1) % N_QP; break;
    case ACT_NEXT:
    case ACT_PREV:
    case ACT_PLAYPAUSE:
        if (key_repeats > 0)
            break;                            /* one press, one value */
        switch (quick_cur) {
        case QP_SOUND: sound_step(d); break;
        case QP_XFEED: xfeed_step(d); break;
        case QP_SPEED: speed_step(d); break;
        case QP_ORDER: order_step(d); break;
        case QP_SLEEP: sleep_step(d); break;
        default:
            if (a != ACT_PREV && menu_open())
                quick_on = 0;
            break;
        }
        break;
    case ACT_BACK:
    case ACT_PLAY_HOLD: quick_on = 0; break;
    default: break;
    }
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
    mode = MODE_HOME;
    home_group = -1;
    menu_on = quick_on = 0;
    home_cursor = tile == 10 ? HOME_SETTINGS : 0;
    for (int g = 0; tile > 0 && g < (int)(sizeof hgroups / sizeof hgroups[0]); g++)
        for (int i = 0; i < hgroups[g].n; i++)
            if (hgroups[g].tiles[i] == tile) {
                mode = MODE_GROUP;
                home_group = g;
                grp_cursor = i;
                grp_top = 0;
                home_cursor = g == GRP_LIBRARY ? 1 : g == GRP_LISTS ? 2 : g == GRP_AUDIOLAB ? HOME_AUDIOLAB : HOME_TOOLS;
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
    if (quick_on && !plug_on && !usbi_on) {
        quick_action(a);
        return;
    }
    if (mode == MODE_NOW && !menu_on && !plug_on && !usbi_on) {
        a = remap_key(a);
        if (a == ACT_NONE)
            return;
    }
    /* Volume works on every screen; in USB DAC mode routes directly to dual
     * CS43131 lockstep hardware passthrough attenuation (2.0 dB / 4-step detent). */
    if (a == ACT_VOL_UP || a == ACT_VOL_DOWN) {
        if (mode == MODE_DAC || uac2_active()) {
            int delta = (a == ACT_VOL_UP) ? -4 : 4;
            (void)ui_dac_set_hw_vol((int)uac2.hw_vol_steps + delta);
        } else {
            set_volume(a == ACT_VOL_UP ? 1 : -1);
        }
        return;
    }
    if (menu_on) {
        menu_action(a);
        return;
    }
    if (a == ACT_PLAY_HOLD && mode == MODE_NOW) {
        quick_open();
        return;
    }
    if (a == ACT_PLAY_HOLD && mode != MODE_BTHP && !(mode == MODE_SEARCH && !s_focus)) {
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
    case MODE_BLE:
        if (bleui_action(a, now_cache))
            mode = home_group >= 0 ? MODE_GROUP : MODE_HOME;
        dirty = 1;
        break;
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
        from_queue = 1;
        break;
    case NX_LIST:
        pidx = queued;
        from_queue = 0;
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
    if (cue_playing && cue_loaded && active_cue.ntracks > 0) {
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

/* The panel's way still to go up, in pixels. */
static int quick_offset(void)
{
    long t = now_cache - quick_at;
    if (t < 0 || t >= SLIDE_MS)
        return 0;
    float k = 1.0f - (float)t / SLIDE_MS;
    return (int)(QUICK_H * k * k);
}

static int animating(void)
{
    return screen_on && (marq_moving || slide_from || (quick_on && mode == MODE_NOW && quick_offset()));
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
    if (spec_active() && w > SPEC_FRAME_MS)
        w = SPEC_FRAME_MS;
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
    if (bleui_on() && w > bleui_wait_ms())
        w = bleui_wait_ms();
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

void ui_tick(long now_ms)
{
    now_cache = now_ms;
    if (uac2_active()) {
        if (last_uac2_tick_ms > 0 && now_ms > last_uac2_tick_ms)
            v1_uac2_tick(&uac2, (uint32_t)(now_ms - last_uac2_tick_ms));
        last_uac2_tick_ms = now_ms;
        if (screen_on && (mode == MODE_DAC || mode == MODE_HOME) &&
            now_ms - last_uac2_draw_ms >= 250) {
            last_uac2_draw_ms = now_ms;
            dirty = 1;
        }
    }
    if (screen_on && mode == MODE_SIGGEN && ui_siggen_running()) {
        if (now_ms - sig_last_draw_ms >= 250) {
            sig_last_draw_ms = now_ms;
            dirty = 1;
        }
    }
    duck_poll(now_ms);
    if (bleui_on()) {                        /* also with the screen off */
        if (mode != MODE_BLE)
            bleui_close();                   /* left by another way than Back */
        else if (bleui_tick(now_ms) && screen_on)
            dirty = 1;
    }
    if (((screen_on && mode == MODE_WIFI) || wifi_bg_active()) && wifi_tick(now_ms)) {
        if (screen_on && (mode == MODE_WIFI || mode == MODE_GROUP || mode == MODE_SETTINGS))
            dirty = 1;
    }
    if (screen_on && mode == MODE_VAULT && !vault_qr) {
        int64_t sec = vault_now_sec();
        if (sec != vault_drawn_sec) {
            vault_drawn_sec = sec;
            dirty = 1;
        }
    }
    if (q_dirty)
        q_save();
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
    if (screen_on && tmo && now_ms - last_key_ms >= tmo) {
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
        /* The status every 2 s, to see a cable go in; the percentage every
         * 30 s, and at once when the status changes. */
        plug_poll_ms = now_ms + PLUG_POLL_MS;
        char st[32] = "";
        int st_ok = 0;
        FILE *f = fopen("/sys/class/power_supply/battery/status", "r");
        if (f) {
            st_ok = fgets(st, sizeof st, f) != NULL;
            fclose(f);
        }
        int chg = strncmp(st, "Charging", 8) == 0 || strncmp(st, "Full", 4) == 0;
        if (chg != batt_charging || now_ms >= batt_next_ms) {
            batt_next_ms = now_ms + BATT_POLL_MS;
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
    if (plug_on && now_ms >= plug_sample_ms) {
        plug_sample_ms = now_ms + PLUG_SAMPLE_MS;
        if (io_update(now_ms))
            dirty = 1;
    }
    if (usbi_inited && now_ms >= usbi_poll_ms) {
        usbi_poll_ms = now_ms + USBI_POLL_MS;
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
    if (plug_on)   /* repaints when a figure changes, and for the clock */
        return (long)(time(NULL) / 60) != drawn_min;
    if (animating() && now_cache - drawn_at >= ANIM_FRAME_MS)
        return 1;
    if (spec_active() && now_cache - drawn_at >= SPEC_FRAME_MS)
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

int text_mid_bold(const font_t *f, int x, int box_y, int box_h, const char *s, uint32_t c,
                         int max_w)
{
    if (f == &font_g11)
        return gfx_text(&font_g11b, x, ui_center_base(f, box_y, box_h), s, c, max_w);
    if (f == &font_g9)   /* no bold of its own: the bold face where it fits */
        return gfx_text(max_w <= 0 || gfx_text_width(&font_g11b, s) <= max_w ? &font_g11b : f, x,
                        ui_center_base(f, box_y, box_h) + 1, s, c, max_w);
    int by = ui_center_base(f, box_y, box_h);
    gfx_text(f, x, by, s, c, max_w);
    return gfx_text(f, x + 1, by, s, c, max_w);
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
    if (tw <= w || w <= 0) {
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

/* Crisp 1px horizontal double-strike bold marquee (uniform bold across Latin,
 * Vietnamese, Korean, and CJK in Galmuri11). */
static void marquee_mid_bold(int slot, const font_t *f, int x, int box_y, int box_h,
                             const char *s, uint32_t c, int w)
{
    if (f == &font_g11) {
        marquee_mid(slot, &font_g11b, x, box_y, box_h, s, c, w);
        return;
    }
    int by = ui_center_base(f, box_y, box_h);
    int tw = gfx_text_width(f, s) + 1;
    if (tw <= w || w <= 0) {
        gfx_text(f, x, by, s, c, 0);
        gfx_text(f, x + 1, by, s, c, 0);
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
        gfx_text(f, x, by, s, c, w - 1);
        gfx_text(f, x + 1, by, s, c, w - 1);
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
    gfx_text(f, x - off + 1, by, s, c, 0);
    gfx_text(f, x - off + cycle, by, s, c, 0);
    gfx_text(f, x - off + cycle + 1, by, s, c, 0);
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
    return lib_codec(name);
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

static void icon_folder(int x, int y, uint32_t c)
{
    gfx_rect(x, y, 5, 2, c);
    gfx_rect(x, y + 2, 12, 8, c);
}

/* Crisp 9x9 pixel 5-point star (surgical P4 gold when track is favourited). */
static void icon_star(int cx, int cy, int filled, uint32_t c)
{
    if (filled) {
        gfx_rect(cx+0, cy-4, 1, 1, c);
        gfx_rect(cx+0, cy-3, 1, 1, c);
        gfx_rect(cx-1, cy-2, 3, 1, c);
        gfx_rect(cx-4, cy-1, 9, 1, c);
        gfx_rect(cx-3, cy+0, 7, 1, c);
        gfx_rect(cx-2, cy+1, 5, 1, c);
        gfx_rect(cx-2, cy+2, 5, 1, c);
        gfx_rect(cx-3, cy+3, 3, 1, c);
        gfx_rect(cx+1, cy+3, 3, 1, c);
        gfx_rect(cx-3, cy+4, 1, 1, c);
        gfx_rect(cx+3, cy+4, 1, 1, c);
    } else {
        gfx_rect(cx,     cy - 4, 1, 2, c);
        gfx_rect(cx - 4, cy - 1, 3, 1, c);
        gfx_rect(cx + 2, cy - 1, 3, 1, c);
        gfx_rect(cx - 3, cy,     1, 1, c);
        gfx_rect(cx + 3, cy,     1, 1, c);
        gfx_rect(cx - 2, cy + 1, 1, 2, c);
        gfx_rect(cx + 2, cy + 1, 1, 2, c);
        gfx_rect(cx - 3, cy + 3, 2, 1, c);
        gfx_rect(cx + 2, cy + 3, 2, 1, c);
        gfx_rect(cx - 1, cy + 2, 3, 1, c);
    }
}

/* Crisp 11x9 Home command pixel icons (pure integer gfx_rect). */
static void icon_library(int x, int y, uint32_t c)
{
    gfx_rect(x, y,     11, 2, c);
    gfx_rect(x, y + 4, 9,  2, c);
    gfx_rect(x, y + 8, 7,  2, c);
}

static void icon_lists(int x, int y, uint32_t c)
{
    gfx_rect(x, y,     6,  2, c);
    gfx_rect(x, y + 4, 6,  2, c);
    gfx_rect(x, y + 8, 11, 2, c);
    gfx_rect(x + 8, y, 1, 5, c);
    gfx_rect(x + 9, y + 1, 1, 3, c);
    gfx_rect(x + 10, y + 2, 1, 1, c);
}

static void icon_audiolab(int x, int y, uint32_t c)
{
    /* Crisp 11x10 acoustic waveform / DSP lab glyph */
    gfx_rect(x,     y + 4, 2, 2, c);
    gfx_rect(x + 2, y + 2, 1, 6, c);
    gfx_rect(x + 4, y,     1, 10, c);
    gfx_rect(x + 6, y + 2, 1, 6, c);
    gfx_rect(x + 8, y + 1, 1, 8, c);
    gfx_rect(x + 10, y + 4, 1, 2, c);
}

static void icon_sliders(int x, int y, uint32_t c)
{
    gfx_rect(x + 1, y,     1, 10, c);
    gfx_rect(x,     y + 2, 3, 2,  c);
    gfx_rect(x + 5, y,     1, 10, c);
    gfx_rect(x + 4, y + 6, 3, 2,  c);
    gfx_rect(x + 9, y,     1, 10, c);
    gfx_rect(x + 8, y + 3, 3, 2,  c);
}

/* Crisp 12x12 Dual CS43131 DAC / USB-C hardware bridge glyph. */
static void icon_dac(int x, int y, uint32_t c)
{
    /* Top & bottom IC pins */
    gfx_rect(x + 3, y,      1, 2, c);
    gfx_rect(x + 6, y,      1, 2, c);
    gfx_rect(x + 9, y,      1, 2, c);
    gfx_rect(x + 3, y + 10, 1, 2, c);
    gfx_rect(x + 6, y + 10, 1, 2, c);
    gfx_rect(x + 9, y + 10, 1, 2, c);
    /* Left & right pins */
    gfx_rect(x,      y + 3, 2, 1, c);
    gfx_rect(x,      y + 7, 2, 1, c);
    gfx_rect(x + 11, y + 3, 2, 1, c);
    gfx_rect(x + 11, y + 7, 2, 1, c);
    /* Crisp hollow DAC package frame + dual-mono core bars */
    ui_outline(x + 2, y + 2, 9, 8, c);
    gfx_rect(x + 4, y + 4, 2, 4, c);
    gfx_rect(x + 7, y + 4, 2, 4, c);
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

static void spec_step(void)
{
    if (spec_at && now_cache - spec_at < 60 && now_cache >= spec_at)
        return;
    long dt = spec_at && now_cache > spec_at ? now_cache - spec_at : 0;
    spec_at = now_cache;
    vis_meter_t m;
    vis_meters(&m);                       /* always read, so it starts afresh */
    if (engine_state() != ENG_PLAYING) {
        for (int b = 0; b < SPEC_BANDS; b++)
            spec_cur[b] = spec_peak[b] = 0;
        for (int c = 0; c < 2; c++) {
            met_rms[c] = met_hold[c] = -1000;
            met_over_until[c] = 0;
        }
        return;
    }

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

/* Battery: crisp monochrome outline & fill; surgical P4 gold bolt + fill when charging. */
static void battery(int x, int y)
{
    if (batt_pct < 0)
        return;
    if (batt_charging) {
        int bx = x - 8;
        gfx_rect(bx + 3, y,     2, 2, C_GOLD);
        gfx_rect(bx + 2, y + 2, 2, 2, C_GOLD);
        gfx_rect(bx + 1, y + 4, 5, 1, C_GOLD);
        gfx_rect(bx + 3, y + 5, 2, 2, C_GOLD);
        gfx_rect(bx + 2, y + 7, 2, 2, C_GOLD);
    }
    uint32_t frame_c = batt_charging ? C_GOLD : C_MUTED;
    outline(x, y, 18, 9, frame_c);
    gfx_rect(x + 18, y + 3, 2, 3, frame_c);
    int fw = batt_pct * 14 / 100;
    if (fw < 1)
        fw = 1;
    uint32_t fill_c = (batt_charging || batt_pct <= 15) ? C_GOLD : C_FG;
    gfx_rect(x + 2, y + 2, fw, 5, fill_c);
}

/* ---- the parts every screen shares: one-line row, info bar, scroll bar,
 * help bar ---- */

/* A one-line row, ROW1_H high: the label left, its value right. `live`: Play
 * (or Next / Prev) does something with it. */
static void draw_row1(int y, int sel, const char *label, const char *val, int live)
{
    if (sel)
        ui_focus_bar(0, y, SCREEN_W, ROW1_H - 1);
    else
        gfx_rect(12, y + ROW1_H - 1, SCREEN_W - 24, 1, C_HAIR);
    int rx = 228;
    int room = rx - 12 - gfx_text_width(&font_g11b, label) - 12;
    if (room < 70)
        room = 70;                            /* a long label gives way to its value */
    int vw = gfx_text_width(&font_g9, val);
    if (vw > room)
        vw = room;
    text_mid(&font_g9, rx - vw, y, ROW1_H - 1, val,
             sel ? (live ? C_ON : C_ON_SOFT) : live ? C_MUTED : C_DIM, room);
    text_mid(live ? &font_g11b : &font_g11, 12, y, ROW1_H - 1, label,
             sel ? C_ON : live ? C_SOFT : C_MUTED, rx - vw - 10 - 12);
}

/* A two-line row, ROW_H high, for the tools: draw_list has its own, with a
 * number or a folder mark in front. */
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
    int rx = text_mid_right(&font_g7, 228, y + 6, 17, right, rc);
    text_mid(&font_g11b, 12, y + 6, 17, l1, sel ? C_ON : C_SOFT, rx - 22);
    text_mid(&font_g9, 12, y + 25, 14, l2, c2, 216);
}

/* The bar under the header: what the screen holds, and where the cursor is. */
void draw_info(const char *left, uint32_t lc, const char *right, uint32_t rc)
{
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_BG);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);
    int rx = right && right[0] ? text_mid_right(&font_g7, 228, HDR_H, BAR_H - 1, right, rc) : 228;
    text_mid(&font_g7, 12, HDR_H, BAR_H - 1, left, lc, rx - 22);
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
static void draw_help2(const char *left, uint32_t lc, const char *right, uint32_t rc)
{
    gfx_rect(0, HELP_Y, SCREEN_W, HELP_H, C_WELL);
    gfx_rect(0, HELP_Y, SCREEN_W, 1, C_HAIR);
    int rx = text_mid_right(&font_g7, 228, HELP_Y + 1, HELP_H - 1, right, rc);
    text_mid(&font_g7, 12, HELP_Y + 1, HELP_H - 1, left, lc, rx - 22);
}

void draw_help(const char *hint)
{
    draw_help2(hint, C_MUTED, "BACK", C_FG);
}

/* Where the rows of a list end: over the mini bar, or the help bar. */
static int list_bottom(void)
{
    return HELP_Y - (mini_on() ? MINI_H : 0);
}

/* The title block, as wide as the title, with the clock or volume at the right. */
void draw_header(const char *title)
{
    int tw = gfx_text_width(&font_g11b, title);
    int rw = tw + 24;
    if (rw > 156)
        rw = 156;
    ui_header_reload(SCREEN_W, HDR_H, rw);
    text_mid(&font_g11b, 12, 0, HDR_H - 1, title, C_INK_DARK, rw - 24);
    char right[32];
    if (vol_shown) {
        volume_text(right, sizeof right);
        text_mid_right(&font_g9, 228, 0, HDR_H - 1, right, C_GOLD);
        return;
    }
    clock_text(right, sizeof right);
    int cx = batt_pct >= 0 ? (batt_charging ? 194 : 202) : 228;
    text_mid_right(&font_g9, cx, 0, HDR_H - 1, right, C_MUTED);
    battery(208, (HDR_H - 1 - 9) / 2);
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
        int digits = 1;
        for (const char *p = lead; *p; p++)
            if (*p < '0' || *p > '9')
                digits = 0;
        snprintf(l1, s1, "%s", sep + 3);
        snprintf(l2, s2, "%s", digits ? "" : lead);
        return;
    }
    snprintf(l1, s1, "%s", base);
    l2[0] = '\0';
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
    int y = HELP_Y - MINI_H;
    gfx_rect(0, y, SCREEN_W, MINI_H, C_WELL);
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
    if (engine_state() == ENG_PLAYING)
        icon_pause(14, cy, 4, C_FG);
    else
        icon_play(13, cy, 4, C_FG);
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

static void draw_list(const char *title, const char *info, const char *hint, int n, int cur, int *tp,
                      void (*get)(int, row_t *), const char *empty)
{
    gfx_clear(C_BG);

    int nrows = rows();
    if (cur >= *tp + nrows)
        *tp = cur - nrows + 1;
    if (cur < *tp)
        *tp = cur;
    if (n == 0)
        text_mid(&font_g11, 12, LIST_Y + 12, 24, empty, C_MUTED, 212);
    int scroll = n > nrows;
    int right = SCREEN_W - (scroll ? 6 : 0);
    int off = slide_offset(now_cache);
    static row_t r;
    for (int k = off < 0 ? 0 : -1; k < nrows + (off < 0 ? 1 : 0); k++) {
        int i = *tp + k;
        if (i < 0 || i >= n)
            continue;
        get(i, &r);
        int y = LIST_Y + k * ROW_H + off;
        int sel = i == cur;
        if (sel)
            ui_focus_bar(0, y, right, ROW_H - 1);
        else
            gfx_rect(12, y + ROW_H - 1, right - 24, 1, C_HAIR);

        /* Left column: folder glyph, playing mark, or 2-digit index. */
        if (r.is_dir) {
            icon_folder(12, y + (ROW_H - 10) / 2, sel ? C_ON : C_MUTED);
        } else if (r.playing) {
            if (engine_state() == ENG_PLAYING)
                icon_play(15, y + ROW_H / 2, 4, sel ? C_ON_ACC : C_GOLD);
            else
                icon_pause(16, y + ROW_H / 2, 4, sel ? C_ON_ACC : C_GOLD);
        } else if (r.number > 0) {
            char num[12];
            snprintf(num, sizeof num, "%02d", r.number);
            text_mid(&font_g7, 12, y, ROW_H, num, sel ? C_ON : C_DIM, 0);
        }

        /* Right column: safely inset inside the slanted focus cut. */
        int rx = right - 12;
        int text_r;
        if (!r.right)
            text_r = text_mid_right(&font_g11, rx, y, ROW_H, "›", sel ? C_ON_SOFT : C_DIM);
        else
            text_r = text_mid_right(&font_g7, rx, y, ROW_H, r.right, sel ? C_ON_SOFT : C_DIM);

        uint32_t c1 = sel ? C_ON : C_SOFT;
        int text_w = text_r - 44;
        if (r.l2[0]) {
            if (sel) {
                if (!off)
                    marquee_mid_bold(MQ_ROW, &font_g11, 36, y + 6, 17, r.l1, c1, text_w);
                else
                    text_mid_bold(&font_g11, 36, y + 6, 17, r.l1, c1, text_w);
            } else {
                text_mid(&font_g11b, 36, y + 6, 17, r.l1, c1, text_w);
            }
            text_mid(&font_g9, 36, y + 25, 14, r.l2, sel ? C_ON_SOFT : C_MUTED, text_w);
        } else {
            if (sel) {
                if (!off)
                    marquee_mid_bold(MQ_ROW, &font_g11, 36, y, ROW_H, r.l1, c1, text_w);
                else
                    text_mid_bold(&font_g11, 36, y, ROW_H, r.l1, c1, text_w);
            } else {
                text_mid(&font_g11b, 36, y, ROW_H, r.l1, c1, text_w);
            }
        }
    }
    int list_end = LIST_Y + nrows * ROW_H;
    if (off)
        gfx_rect(0, list_end, SCREEN_W, SCREEN_H - list_end, C_BG);
    draw_header(title);
    char pos[32] = "";
    if (n)
        snprintf(pos, sizeof pos, "%d / %d", cur + 1, n);
    draw_info(info, C_DIM, pos, C_MUTED);
    draw_scroll(LIST_Y, nrows * ROW_H, *tp, nrows, n);
    if (mini_on())
        draw_mini();
    draw_help(n ? hint : "");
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
        snprintf(info, sizeof info, "%d FOLDERS · %d TRACKS", nd, nents - nd);
    else if (nd)
        snprintf(info, sizeof info, "%d FOLDERS", nd);
    else
        snprintf(info, sizeof info, "%d TRACKS", nents);
    draw_list(strcmp(dir, root) == 0 ? "LIBRARY" : base_name(dir), info,
              nents && ents[cursor].is_dir ? "PLAY: OPEN · HOLD: OPTIONS" : "PLAY: START · HOLD: OPTIONS", nents, cursor, &top,
              browse_row, strcmp(dir, root) == 0 && card_missing ? "No card found"
                                                                 : "No music in this folder");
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
        const idx_track_t *t = ix(g->rep);
        snprintf(r->l1, sizeof r->l1, "%s", t->album);
        if (f_artist[0])
            snprintf(r->l2, sizeof r->l2, "%d track%s", g->count, g->count == 1 ? "" : "s");
        else
            snprintf(r->l2, sizeof r->l2, "%s · %d",
                     t->albumartist[0] ? t->albumartist : g->sub ? "Various artists" : t->artist,
                     g->count);
    }
    r->right = NULL;
    r->is_dir = 0;
    r->playing = 0;
    r->number = f_artist[0] ? i : i + 1;
}

static void track_row(int i, row_t *r)
{
    const idx_track_t *t = ix(trk[i]);
    snprintf(r->l1, sizeof r->l1, "%s", t->title);
    snprintf(r->l2, sizeof r->l2, "%s", f_album[0] ? t->artist : t->album);
    r->right = file_codec(t->path);
    r->is_dir = 0;
    r->playing = is_current(t->path);
    r->number = i + 1;
}

static void genre_row(int i, row_t *r)
{
    const grp_t *g = &gen[i];
    snprintf(r->l1, sizeof r->l1, "%s", genre_of(ix(g->rep)));
    if (g->sub > 1)
        snprintf(r->l2, sizeof r->l2, "%d albums · %d tracks", g->sub, g->count);
    else
        snprintf(r->l2, sizeof r->l2, "%d track%s", g->count, g->count == 1 ? "" : "s");
    r->right = NULL;
    r->is_dir = 0;
    r->playing = 0;
    r->number = i + 1;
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
    r->number = i + 1;
}

static void path_row(const char *path, row_t *r);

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
    snprintf(info, sizeof info, "%d TRACK%s", ntrk, ntrk == 1 ? "" : "S");
    draw_list(f_genre[0] ? f_genre : f_album[0] ? f_album : f_artist[0] ? f_artist : "TRACKS", info,
              "PLAY: START · HOLD: OPTIONS", ntrk, trk_cursor, &trk_top, track_row, "No tracks");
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
              card_missing ? "No card found" : "No .m3u files on the card");
}

static void draw_pltracks(void)
{
    char info[64];
    if (plm.missing)
        snprintf(info, sizeof info, "%d TRACK%s · %d NOT FOUND", plm.n, plm.n == 1 ? "" : "S",
                 plm.missing);
    else
        snprintf(info, sizeof info, "%d TRACK%s", plm.n, plm.n == 1 ? "" : "S");
    draw_list(plm_name, info, "PLAY: START · HOLD: OPTIONS", plm.n, plm_cursor, &plm_top, pltrack_row, "No tracks");
}

static void draw_favs(void)
{
    char info[64];
    snprintf(info, sizeof info, "%d TRACK%s", nfav, nfav == 1 ? "" : "S");
    draw_list("FAVOURITES", info, "PLAY: START · HOLD: OPTIONS", nfav, fav_cursor, &fav_top, fav_row,
              "Hold Play on a track to add it");
}

/* ---- Home: the Now Playing card, four cards, Tools ---- */

static const char *repeat_name(void)
{
    return opt_repeat == REP_ONE ? "One" : opt_repeat == REP_ALL ? "All" : "Off";
}

static void draw_status_row(const char *centre, uint32_t centre_c)
{
    char clk[8];
    clock_text(clk, sizeof clk);
    text_mid(&font_g9, 12, 0, 28, clk, C_FG, 0);
    if (vol_shown) {
        char v[32];
        if (mode == MODE_DAC || uac2_active()) {
            char dv[16];
            uac2_vol_text(uac2.hw_vol_steps, dv, sizeof dv);
            snprintf(v, sizeof v, "HW %s", dv);
        } else {
            volume_text(v, sizeof v);
        }
        text_mid_center(&font_g9, 58, 124, 0, 28, v, C_GOLD);
    } else if (centre && centre[0]) {
        text_mid_center(&font_g7, 58, 124, 0, 28, centre, centre_c);
    }
    if (batt_pct >= 0) {
        char bp[12];
        snprintf(bp, sizeof bp, "%d%%", batt_pct);
        text_mid_right(&font_g7, batt_charging ? 196 : 204, 0, 28, bp,
                       batt_charging ? C_GOLD : C_MUTED);
    }
    battery(208, 9);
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
    {
        char rs[16];
        uac2_rate_short(uac2.sample_rate_hz, rs, sizeof rs);
        if (uac2.simulated) {
            snprintf(subs[10], sizeof subs[10], "%s · %s",
                     uac2.mode == V1_UAC2_STREAMING ? "Sim"
                     : uac2.mode == V1_UAC2_MUTED ? "Sim mute" : "Dry-run", rs);
        } else {
            snprintf(subs[10], sizeof subs[10], "%s · %s",
                     uac2.mode == V1_UAC2_STREAMING ? "Live"
                     : uac2.mode == V1_UAC2_MUTED ? "Muted" : "Standby", rs);
        }
    }
    snprintf(subs[11], sizeof subs[11], "%s · %s",
             usb_state == USB_ON ? "Mounted" : "Connect",
             usb_ro ? "RO" : "RW");
    if (ngen)
        snprintf(subs[13], sizeof subs[13], "%d genre%s", ngen, ngen == 1 ? "" : "s");
    else
        snprintf(subs[13], sizeof subs[13], "%s", index_busy() ? "Reading tags…" : "None");
    snprintf(subs[14], sizeof subs[14], ".m3u files");
    snprintf(subs[15], sizeof subs[15], "FSK over the jack");
    snprintf(subs[16], sizeof subs[16], "24+%d IR · sweep", ir_custom_n);
    {
        static const char *const sg_ch[4] = { "L=R", "L=-R", "L-Only", "R-Only" };
        if (ui_siggen_running())
            snprintf(subs[17], sizeof subs[17], "LIVE · %s", sig_wave_names[sig_wave]);
        else
            snprintf(subs[17], sizeof subs[17], "%s · %s",
                     sig_wave_names[sig_wave], sg_ch[sig_invert_r & 3]);
    }
    if (!ui_vault_clock_synced())
        snprintf(subs[18], sizeof subs[18], "Clock unsynced");
    else if (vault_qr)
        snprintf(subs[18], sizeof subs[18], "QR display");
    else if (vault_from_card)
        snprintf(subs[18], sizeof subs[18], "%d card keys", vault_n);
    else
        snprintf(subs[18], sizeof subs[18], "Demo 30s TOTP");
    snprintf(subs[19], sizeof subs[19], "8B hex · SHA-256");
    if (net_initialized && net_snap.primary_ip[0])
        snprintf(subs[20], sizeof subs[20], "%s", net_snap.primary_ip);
    else
        snprintf(subs[20], sizeof subs[20], "Ping · TCP · ARP");
    if (usb_iso_active && usb_state == USB_ON)
        snprintf(subs[21], sizeof subs[21], "RO · %s", usb_iso_name);
    else
        snprintf(subs[21], sizeof subs[21], "/card/iso · RO");
    snprintf(subs[22], sizeof subs[22], "%d APs · CSV #%d", wifi_ap_count(), wifi_csv_exports());
    serial_ensure_init();
    snprintf(subs[23], sizeof subs[23], "%d 8N1 · %s", ser_con.baud, ser_con.frozen ? "HOLD" : "LIVE");
    {
        int sc[3];
        ui_smart_counts(sc);
        snprintf(subs[24], sizeof subs[24], "%d newest", sc[SMART_RECENT_ADDED]);
        snprintf(subs[25], sizeof subs[25], "%d unplayed", sc[SMART_UNPLAYED]);
        snprintf(subs[26], sizeof subs[26], "%d top", sc[SMART_TOP_25]);
    }
    snprintf(subs[27], sizeof subs[27], "All songs");
    snprintf(subs[28], sizeof subs[28], "%s", aeq_has_cur ? aeq_cur_name : "Parametric EQ");
    snprintf(subs[29], sizeof subs[29], "%s", bt_inited ? btdac_state_text(&bt_dac) : "Phone to DAC");
    if (duck_n == 0)
        snprintf(subs[30], sizeof subs[30], "No scripts");
    else
        snprintf(subs[30], sizeof subs[30], "%d script%s", duck_n, duck_n == 1 ? "" : "s");
    snprintf(subs[31], sizeof subs[31], "Kernel · RAM · procs");
    snprintf(subs[32], sizeof subs[32], "Files on the card");
    snprintf(subs[34], sizeof subs[34], "Find things");
    snprintf(subs[33], sizeof subs[33], "%s", hp.state == HP_ON ? hp_name(hp.mac) : bthp_state_text(&hp));
}

static void draw_home(void)
{
    gfx_clear(C_BG);
    char top_label[40];
    if (uac2.mode == V1_UAC2_STREAMING) {
        char rs[16];
        uac2_rate_short(uac2.sample_rate_hz, rs, sizeof rs);
        snprintf(top_label, sizeof top_label, uac2.simulated ? "DAC SIM · %s" : "UAC2 · %s", rs);
        draw_status_row(top_label, C_GOLD);
    } else if (uac2.mode == V1_UAC2_MUTED) {
        draw_status_row(uac2.simulated ? "DAC SIM · MUTED" : "UAC2 · MUTED", C_GOLD);
    } else if (hp_music) {
        snprintf(top_label, sizeof top_label, "BT%s%s", hp.codec[0] ? " · " : "", hp.codec);
        draw_status_row(top_label, C_CYAN);
    } else {
        draw_status_row(opt_device_name, C_MUTED);
    }
    spec_step();

    /* Cursor 0: the Now Playing card, with a 5-bar mini spectrum. */
    eng_state_t st = engine_state();
    int dac_real_stream = (!uac2.simulated && uac2.mode == V1_UAC2_STREAMING);
    int live_audio = (st == ENG_PLAYING || dac_real_stream);
    unsigned long long len = engine_length_ms(), el = engine_elapsed_ms();
    int np_sel = (home_cursor == 0);
    int hx = 12, hy = 28, hw = 216, hh = 60;
    int split_w = 156;
    (void)split_w;
    ui_tile_card(hx, hy, hw, hh, np_sel);

    /* Right dark wing: live 5-bar mini spectrum visualizer */
    static const int mini_idx[5] = { 2, 6, 10, 14, 17 };
    static const int mini_rest[5] = { 9, 16, 24, 18, 12 };
    int eq_x = hx + hw - 43;
    int eq_base = hy + hh - 13;
    for (int b = 0; b < 5; b++) {
        int bh;
        if (live_audio) {
            int raw = st == ENG_PLAYING ? spec_cur[mini_idx[b]]
                                        : (int)(((uac2.packet_count / 32u + (uint32_t)b * 19u) % 64u) + 28u);
            bh = (raw * 28) / 100;
            if (bh < 5)
                bh = 5;
            if (bh > 28)
                bh = 28;
        } else {
            bh = mini_rest[b];
        }
        uint32_t bc = np_sel ? C_ON : C_FG;
        int bx = eq_x + b * 7;
        gfx_rect(bx, eq_base - bh, 5, bh, bc);
    }
    gfx_rect(eq_x, eq_base + 1, 33, 1, np_sel ? C_ON_SOFT : C_BORDER);

    const char *tag = "NOW PLAYING";
    char np_title[LIB_PATH];
    char np_sub[LIB_PATH] = "";
    if (cur_path[0] && st != ENG_STOPPED) {
        tag = st == ENG_PLAYING ? "NOW PLAYING" : "PAUSED";
        track_title(np_title, sizeof np_title);
        const char *ar = track_artist();
        if (ar[0])
            snprintf(np_sub, sizeof np_sub, "%s", ar);
        else
            mmss(np_sub, sizeof np_sub, el);
    } else if (resume_path[0]) {
        tag = "RESUME";
        strip_ext(np_title, sizeof np_title, base_name(resume_path));
        mmss(np_sub, sizeof np_sub, resume_ms);
    } else {
        snprintf(np_title, sizeof np_title, "Nothing playing");
        snprintf(np_sub, sizeof np_sub, "Press Play to browse");
    }

    int tx0 = hx + 10;
    if (np_sel)
        text_mid(&font_g7, tx0, hy + 5, 12, tag, C_ON_ACC, 0);
    else
        ui_tag(&font_g7, hx, hy, 14, tag, 0);
    marquee_mid(MQ_HOME, &font_g11b, tx0, hy + 20, 17, np_title, np_sel ? C_ON : C_FG, 150);
    text_mid(&font_g9, tx0, hy + 38, 13, np_sub, np_sel ? C_ON_SOFT : C_MUTED, 150);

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
    if (nart)
        snprintf(cs[0], sizeof cs[0], "%d artist%s", nart, nart == 1 ? "" : "s");
    else
        snprintf(cs[0], sizeof cs[0], "%s", subs[1]);
    if (nq)
        snprintf(cs[1], sizeof cs[1], "%d fav · %d q", nfav, nq);
    else
        snprintf(cs[1], sizeof cs[1], "%d favourite%s", nfav, nfav == 1 ? "" : "s");
    if (sleep_mode_val == -1)
        snprintf(cs[2], sizeof cs[2], "%d.%02dx · End", opt_speed / 100, opt_speed % 100);
    else if (sleep_until)
        snprintf(cs[2], sizeof cs[2], "%d.%02dx · %ldm", opt_speed / 100, opt_speed % 100,
                 (sleep_until - now_cache + 59999) / 60000);
    else if (ab_b >= 0)
        snprintf(cs[2], sizeof cs[2], "%d.%02dx · A-B", opt_speed / 100, opt_speed % 100);
    else if (eq_cfg.on && aeq_has_cur)
        snprintf(cs[2], sizeof cs[2], "%.13s", aeq_cur_name);
    else
        snprintf(cs[2], sizeof cs[2], "%d.%02dx · EQ %s", opt_speed / 100, opt_speed % 100,
                 eq_cfg.on ? "On" : "Off");
    if (batt_pct >= 0)
        snprintf(cs[3], sizeof cs[3], "Light %d · %d%%", opt_bright + 1, batt_pct);
    else
        snprintf(cs[3], sizeof cs[3], "Light %d", opt_bright + 1);

    static const char *const labels[4] = {"Library", "Lists", "Audio Lab", "Settings"};
    static const char *const nums[4] = {"01", "02", "03", "04"};
    for (int i = 0; i < 4; i++) {
        int col = i & 1;
        int row = i >> 1;
        int cx = 12 + col * 112;
        int cy = 95 + row * 70;
        int cw = 104, ch = 64;
        int sel = (i + 1 == home_cursor);
        ui_tile_card(cx, cy, cw, ch, sel);

        uint32_t ic = sel ? C_ON_ACC : C_FG;
        int ix0 = cx + 10, iy0 = cy + 9;
        if (i == 0)
            icon_library(ix0, iy0, ic);
        else if (i == 1)
            icon_lists(ix0, iy0, ic);
        else if (i == 2)
            icon_audiolab(ix0, iy0, ic);
        else
            icon_sliders(ix0, iy0, ic);

        text_mid_right(&font_g7, cx + cw - 9, cy + 7, 13, nums[i], sel ? C_ON_ACC : C_DIM);
        text_mid(&font_g11b, cx + 10, cy + 27, 16, labels[i], sel ? C_ON : C_FG, cw - 18);
        text_mid(&font_g7, cx + 10, cy + 45, 12, cs[i], sel ? C_ON_SOFT : C_MUTED, cw - 18);
    }

    /* Cursor 5: Full-width Tools deck. */
    int tools_sel = (home_cursor == HOME_TOOLS);
    int dac_live = uac2_active();
    int dx = 12, dy = 236, dw = 216, dh = 48;
    ui_tile_card(dx, dy, dw, dh, tools_sel);
    if (dac_live && !tools_sel) {
        gfx_rect(dx, dy, 3, dh, C_GOLD);
        gfx_rect(dx + 3, dy + 1, 1, dh - 2, C_GOLD_GLOW);
    }
    icon_dac(dx + 10, dy + 18, tools_sel ? C_ON_ACC : dac_live ? C_GOLD : C_FG);

    char dac_rate_s[16], dac_vol_s[16], tools_sub[56];
    uac2_rate_short(uac2.sample_rate_hz, dac_rate_s, sizeof dac_rate_s);
    uac2_vol_text(uac2.hw_vol_steps, dac_vol_s, sizeof dac_vol_s);
    if (dac_live) {
        if (uac2.simulated)
            snprintf(tools_sub, sizeof tools_sub, "Sim DAC · Staged %s", dac_vol_s);
        else
            snprintf(tools_sub, sizeof tools_sub, "UAC2 · HW %s · %s",
                     dac_vol_s, dac_filter_name((int)uac2.filter));
    } else {
        snprintf(tools_sub, sizeof tools_sub, "USB · Network · Signals · Files");
    }

    if (dac_live) {
        const char *st_lbl = uac2.simulated
            ? ((uac2.mode == V1_UAC2_MUTED) ? "SIM MUTE" : "DAC SIM")
            : ((uac2.mode == V1_UAC2_MUTED) ? "MUTED" : "UAC2 LIVE");
        int bw = (uac2.mode == V1_UAC2_MUTED && !uac2.simulated) ? 44 : 58;
        int bx = dx + dw - bw - 8;
        gfx_rect(bx, dy + 7, bw, 14, C_GOLD_WELL);
        ui_outline(bx, dy + 7, bw, 14, C_GOLD);
        text_mid_center(&font_g7, bx, bw, dy + 7, 14, st_lbl, C_GOLD);
    } else {
        text_mid_right(&font_g7, dx + dw - 9, dy + 7, 13, "05", tools_sel ? C_ON_ACC : C_DIM);
    }
    text_mid(&font_g11b, dx + 32, dy + 8, 16, "Tools", tools_sel ? C_ON : C_FG, 118);
    text_mid(&font_g7, dx + 32, dy + 27, 13, tools_sub, tools_sel ? C_ON_SOFT : C_MUTED, dac_live ? 139 : 175);
    if (dac_live) {
        text_mid_right(&font_g7, dx + dw - 10, dy + 27, 13, dac_rate_s, C_GOLD);
    }

    /* Clean grounded audio / hardware status strip at bottom. */
    char left_info[36], vol_info[32];
    char khz[16];
    rate_text(khz, sizeof khz);
    if (dac_live) {
        snprintf(left_info, sizeof left_info,
                 uac2.simulated ? "SIM DAC %s · DRY-RUN" : "UAC2 %s · CS43131",
                 dac_rate_s);
        snprintf(vol_info, sizeof vol_info, uac2.hw_i2c_applied ? "HW %s" : "STG %s", dac_vol_s);
    } else if (cur_path[0] && khz[0]) {
        snprintf(left_info, sizeof left_info, "%s %s", cur_codec, khz);
        volume_text(vol_info, sizeof vol_info);
    } else {
        snprintf(left_info, sizeof left_info, "PREV / NEXT: MOVE · PLAY: OPEN");
        volume_text(vol_info, sizeof vol_info);
    }
    draw_help2(left_info, dac_live ? C_GOLD : C_MUTED, vol_info,
               (vol_shown || dac_live) ? C_GOLD : C_MUTED);
}

/* A group: its screens as scrollable rows, with what each holds. */
static void draw_group(void)
{
    const hgroup_t *g = &hgroups[home_group];
    int h = list_bottom() - LIST_Y;
    home_subs();
    grp_scroll(g, h);
    gfx_clear(C_BG);
    draw_header(g->name);
    char cnt[20];
    snprintf(cnt, sizeof cnt, "%d / %d", grp_cursor + 1, g->n);
    draw_info(home_group == GRP_LIBRARY    ? "THE MUSIC ON THE CARD"
              : home_group == GRP_LISTS    ? "READY TO PLAY"
              : home_group == GRP_AUDIOLAB ? "WHERE THE SOUND GOES"
                                           : "USB, NETWORK, SIGNALS, FILES",
              C_DIM, cnt, C_MUTED);
    int vis = grp_fit(g, grp_top, h), y = LIST_Y;
    for (int i = grp_top; i < grp_top + vis; i++) {
        int t = g->tiles[i];
        const char *head = grp_head(t);
        if (head) {
            text_mid(&font_g7, 12, y + 2, GRP_HEAD_H - 2, head, C_MUTED, 200);
            y += GRP_HEAD_H;
        }
        draw_row1(y, i == grp_cursor, tile_names[t], subs[t - 1], 1);
        y += ROW1_H;
    }
    draw_scroll(LIST_Y, h, grp_top, vis, g->n);
    if (mini_on())
        draw_mini();
    draw_help("PLAY: OPEN");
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

/* One row of a topic: its label, its value, and whether Play changes it. */
static void topic_row(int r, const char **label, char *val, unsigned size, int *editable)
{
    static const char *const l[] = {
        [R_SHUFFLE] = "Shuffle", [R_REPEAT] = "Repeat", [R_CHAIN] = "Next folder",
        [R_RESUME] = "Resume position", [R_FADE] = "Fade", [R_SPEED] = "Speed",
        [R_SLEEP] = "Sleep timer", [R_SLEEPEND] = "At sleep end", [R_PLAYIDLE] = "Stop if no key",
        [R_MAXVOL] = "Max volume", [R_BOOTVOL] = "Volume at start", [R_BALANCE] = "Balance",
        [R_RG] = "ReplayGain", [R_EQ] = "Equalizer", [R_XFEED] = "Crossfeed",
        [R_TIMEOUT] = "Screen timeout", [R_BRIGHT] = "Brightness", [R_LOCK] = "Key lock",
        [R_KEYRESET] = "Reset keys", [R_DEVNAME] = "Device name", [R_ACCENT] = "Style",
        [R_AALIST] = "Artists list", [R_USBRO] = "USB storage", [R_CARD] = "Card", [R_BUILD] = "Build",
    };
    const char *v = "";
    *label = l[r];
    switch (r) {
    case R_SHUFFLE: v = opt_shuffle ? "On" : "Off"; break;
    case R_REPEAT: v = repeat_name(); break;
    case R_CHAIN: v = opt_chain ? "On" : "Off"; break;
    case R_RESUME: v = opt_resume ? "On" : "Off"; break;
    case R_FADE: v = fade_names[opt_fade]; break;
    case R_SPEED: v = speed_name(); break;
    case R_SLEEP: sleep_text(val, size); return;
    case R_SLEEPEND: v = opt_sleepoff ? "Power off" : "Pause"; break;
    case R_PLAYIDLE: v = playidle_names[opt_playidle]; break;
    case R_MAXVOL: v = maxvol_names[opt_maxvol]; break;
    case R_BOOTVOL: v = bootvol_names[opt_bootvol]; break;
    case R_BALANCE: {
        char b[24];
        balance_text(b, sizeof b, engine_balance());
        snprintf(val, size, bal_edit ? "< %s >" : "%s", b);
        return;
    }
    case R_RG: v = rg_names[opt_rg]; break;
    case R_EQ: v = eq_name(); break;
    case R_XFEED: v = xfeed_names[opt_xfeed]; break;
    case R_TIMEOUT: v = timeout_names[opt_timeout]; break;
    case R_BRIGHT: snprintf(val, size, "%d/%d", opt_bright + 1, N_BRIGHT); return;
    case R_LOCK: v = opt_lock ? "Screen off" : "Off"; break;
    case R_KEYRESET: v = keys_custom() ? "Reset" : "Default"; break;
    case R_DEVNAME: v = opt_device_name; break;
    case R_ACCENT: v = accent_names[ui_theme_accent]; break;
    case R_AALIST: v = opt_aa_list ? "Album artist" : "Track artist"; break;
    case R_USBRO: v = usb_ro ? "Read-only" : "Read/write"; break;
    case R_CARD: *editable = 0; card_space(val, size); return;
    case R_BUILD: *editable = 0; v = __DATE__; break;
    default:
        *label = key_row_names[r - R_KEY];
        v = key_job_names[key_map[r - R_KEY]];
        break;
    }
    snprintf(val, size, "%s", v);
}

/* A topic in the list, and the settings in it that matter most. */
static void topic_line(int t, const char **label, char *val, unsigned size)
{
    char a[40];
    if (t == TOPIC_BATTERY) {
        *label = "Battery";
        battery_text(val, size);
        return;
    }
    if (t == TOPIC_WIFI) {
        *label = "Wi-Fi";
        if (wifi_asleep)
            snprintf(val, size, "Asleep");
        else
            wifi_link_label(val, size);
        return;
    }
    *label = set_topics[t].name;
    switch (t) {
    case PAGE_PLAYING: order_name(val, size); break;
    case PAGE_VOLUME:
        if (eq_cfg.on)
            snprintf(val, size, "EQ %s", sound_name());
        else
            snprintf(val, size, opt_maxvol ? "Max %s" : "No limit", maxvol_names[opt_maxvol]);
        break;
    case PAGE_SCREEN:
        snprintf(val, size, "%s · Light %d", timeout_names[opt_timeout], opt_bright + 1);
        break;
    case PAGE_BUTTONS: snprintf(val, size, "%s", keys_custom() ? "Custom" : "Default"); break;
    default:
        snprintf(a, sizeof a, "%s", opt_device_name);
        snprintf(val, size, "%s", a);
        break;
    }
}

static void set_row(int i, const char **label, char *val, unsigned size, int *editable)
{
    *editable = 1;
    if (page == PAGE_TOPICS) {
        topic_line(topic_rows[i], label, val, size);
    } else if (page == PAGE_EQ) {
        static const char *const band_label[EQ_BANDS] = {"Band 1", "Band 2", "Band 3",
                                                         "Band 4", "Band 5"};
        static char edit_label[32];
        if (i == EQ_ROW_ON) {
            *label = "Equalizer";
            snprintf(val, size, "%s", eq_cfg.on ? "On" : "Off");
        } else if (i == EQ_ROW_PRESET) {
            *label = "Preset";
            int p = eq_preset_of(&eq_cfg);
            snprintf(val, size, "%s", p < 0 ? "Custom" : eq_presets[p].name);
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
            char f[16], g[16];
            eq_freq_text(f, sizeof f, b->freq);
            eq_gain_text(g, sizeof g, b->gain_hd);
            if (eq_edit == i) {
                snprintf(edit_label, sizeof edit_label, "%s %s", band_label[i - EQ_ROW_BAND],
                         eq_field_names[eq_field]);
                *label = edit_label;
                switch (eq_field) {
                case EQF_GAIN: snprintf(val, size, "< %s dB >", g); break;
                case EQF_FREQ: snprintf(val, size, "< %s Hz >", f); break;
                case EQF_Q: snprintf(val, size, "< Q %.2f >", b->q100 / 100.0); break;
                default: snprintf(val, size, "< %s >", eq_type_names[b->type]); break;
                }
            } else {
                *label = band_label[i - EQ_ROW_BAND];
                snprintf(val, size, "%s %s %s", eq_type_short[b->type], f, g);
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
            snprintf(val, size, "%s", aeq_in_use() && strcmp(name, aeq_cur_name) == 0 ? "In use" : "Load");
        }
    } else {
        topic_row(set_topics[page].rows[i], label, val, size, editable);
    }
}

const char *ui_setting_row(void)
{
    static char row[128];
    const char *label = "";
    char val[64];
    int editable;
    if (mode != MODE_SETTINGS)
        return "";
    set_row(set_cursor, &label, val, sizeof val, &editable);
    snprintf(row, sizeof row, "%s: %s", label, val);
    return row;
}

static void draw_settings(void)
{
    gfx_clear(C_BG);
    draw_header(page == PAGE_TOPICS   ? "SETTINGS"
                : page == PAGE_EQ     ? "EQUALIZER"
                : page == PAGE_AUTOEQ ? "AUTOEQ"
                                      : set_topics[page].head);
    int n = set_count(), warn = page == PAGE_EQ && eq_cfg.on && eq_warn && !eq_edit;
    char pos[16];
    snprintf(pos, sizeof pos, "%d / %d", set_cursor + 1, n);
    draw_info(page == PAGE_TOPICS     ? "BY TOPIC"
              : page == PAGE_PLAYING  ? "WHAT PLAYS NEXT, AND WHEN IT STOPS"
              : page == PAGE_VOLUME   ? "HOW LOUD, AND HOW IT SOUNDS"
              : page == PAGE_SCREEN   ? "LESS LIGHT, LONGER BATTERY"
              : page == PAGE_BUTTONS  ? "KEYS IN NOW PLAYING ONLY"
              : page == PAGE_THISV1   ? "NAME, COLOUR AND CARD"
              : page == PAGE_AUTOEQ   ? (aeq_n ? "FITTED INTO THE 5 BANDS" : "PUT PARAMETRICEQ.TXT FILES IN EQ/")
              : warn                  ? "BOOST ABOVE 0 DB: LOWER THE PREAMP"
                                      : "FIVE BANDS",
              warn ? C_GOLD : C_DIM, pos, C_MUTED);
    int vis = (list_bottom() - LIST_Y) / ROW1_H;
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
        int y = LIST_Y + (i - set_top) * ROW1_H;
        draw_row1(y, i == set_cursor, label, val, editable);
        if (page == PAGE_SCREEN && set_topics[page].rows[i] == R_BRIGHT)
            ui_level_meter(182 - N_BRIGHT * 6, y + (ROW1_H - 1 - 7) / 2, opt_bright + 1, N_BRIGHT,
                           i == set_cursor);
    }
    draw_scroll(LIST_Y, vis * ROW1_H, set_top, vis, n);
    if (mini_on())
        draw_mini();
    draw_help(bal_edit || eq_edit ? (eq_edit >= EQ_ROW_BAND ? "PREV / NEXT: SET · PLAY: NEXT FIELD"
                                                            : "PREV / NEXT: SET · PLAY: KEEP")
              : page == PAGE_TOPICS                             ? "PLAY: OPEN"
              : page == PAGE_AUTOEQ                             ? (aeq_n ? "PLAY: LOAD" : "")
              : page == PAGE_EQ && set_cursor == EQ_ROW_AUTOEQ  ? "PLAY: OPEN"
              : page == PAGE_EQ && set_cursor > EQ_ROW_AUTOEQ   ? "PLAY: EDIT"
              : page == PAGE_VOLUME && set_topics[page].rows[set_cursor] == R_EQ      ? "PLAY: OPEN"
              : page == PAGE_VOLUME && set_topics[page].rows[set_cursor] == R_BALANCE ? "PLAY: EDIT"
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
    if (gfx_text_width(&font_g11b, s) <= w)
        return;
    size_t n = (size_t)gfx_text_fit(&font_g11b, s, w);
    for (size_t i = 1; i <= n && s[i]; i++)
        if ((s[i] == '(' || s[i] == '[') && s[i - 1] == ' ' &&
            gfx_text_width(&font_g11b, s + i) <= w)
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
        strip_ext(out, size, base_name(path));
    else
        snprintf(out, size, "End of list");
}

/* The lyrics stage: the line now sung in bold white on the third row, the
 * ones before it dim, the next ones grey. Long lines wrap. */
static void strip_tag(int sx, int sy, int strip_h, const char *s);
static void draw_lyrics(int sx, int sy, int sw, int sh, unsigned long long el,
                        unsigned long long len)
{
    int strip_h = 19;
    strip_tag(sx, sy, strip_h, "LYRICS");
    text_mid_right(&font_g7, sx + sw - 7, sy + 1, strip_h,
                   !lyr.n ? "NONE" : lyr.synced ? "SYNCED" : "NOT TIMED", C_MUTED);
    gfx_rect(sx + 1, sy + strip_h + 1, sw - 2, 1, C_HAIR);
    const int row_h = 16, top_y = sy + strip_h + 4, nrows = (sh - strip_h - 6) / row_h;
    int cur = lyr_line(el, len);
    drawn_lyr = cur;
    if (!lyr.n) {
        text_mid_center(&font_g9, sx, sw, top_y + row_h * 2 - 4, row_h, "No lyrics for this track",
                        C_SOFT);
        text_mid_center(&font_g7, sx, sw, top_y + row_h * 3, row_h,
                        "Put Song.lrc beside Song.flac", C_DIM);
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
    int first = lyr.synced ? anchor_row - 2 : anchor_row;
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
            text_mid_center(&font_g9, sx + 4, sw - 8, y, row_h, buf, C_SOFT);
        } else if (ln == cur) {
            text_mid_center(gfx_text_width(&font_g11b, buf) <= maxw ? &font_g11b : &font_g9,
                            sx + 4, sw - 8, y, row_h, buf, C_FG);
        } else {
            text_mid_center(&font_g9, sx + 4, sw - 8, y, row_h, buf, ln < cur ? C_DIM : C_MUTED);
        }
    }
}

/* The cover stage: the picture on the left, the album beside it. */
static void draw_cover(int sx, int sy, int sw, int sh, unsigned long long len)
{
    (void)sh;
    int bx = sx + 1, by = sy + 1, bs = COVER_BOX;
    const cover_img_t *c = cov_wait ? NULL : cover_current();
    if (c) {
        gfx_blit(bx + (bs - c->w) / 2, by + (bs - c->h) / 2, c->w, c->h, c->px);
    } else if (!cov_wait) {
        int bad = cover_status() == COVER_BAD;
        text_mid_center(&font_g9, bx, bs, by + 34, 16, bad ? "Can't show" : "No cover", C_SOFT);
        text_mid_center(&font_g9, bx, bs, by + 50, 16, bad ? "this cover" : "", C_SOFT);
        text_mid_center(&font_g7, bx, bs, by + 72, 13, bad ? "Save it as a" : "Put cover.jpg", C_DIM);
        text_mid_center(&font_g7, bx, bs, by + 85, 13, bad ? "baseline JPEG" : "in the folder", C_DIM);
    }
    int tx = bx + bs + 6, tw = sx + sw - 6 - tx;
    char line[TAG_MAX + 32];
    if (from_queue || pidx < 0)
        snprintf(line, sizeof line, "QUEUE");
    else
        snprintf(line, sizeof line, "%02d/%02d", pidx + 1, nplist);
    text_mid(&font_g7, tx, sy + 6, 13, line, C_CYAN, tw);
    /* The album name over up to three rows. */
    const char *al = cur_tags.album[0] ? cur_tags.album : "Unknown album";
    int y = sy + 22;
    for (int r = 0; r < 3 && *al; r++, y += 15) {
        int k = gfx_text_fit(&font_g9, al, tw);
        if (k <= 0)
            k = (int)strlen(al);
        if (r == 2 && al[k]) {
            text_mid(&font_g9, tx, y, 15, al, C_FG, tw);   /* cut with an ellipsis */
            y += 15;
            break;
        }
        char part[TAG_MAX];
        snprintf(part, sizeof part, "%.*s", k, al);
        text_mid(&font_g9, tx, y, 15, part, C_FG, tw);
        al += k;
        while (*al == ' ')
            al++;
    }
    const char *aa = cur_tags.albumartist[0] ? cur_tags.albumartist : cur_tags.artist;
    if (aa[0])
        text_mid(&font_g7, tx, y + 2, 13, aa, C_MUTED, tw);
    if (cur_tags.track) {
        snprintf(line, sizeof line, "TRACK %d", cur_tags.track);
        text_mid(&font_g7, tx, sy + sh - 34, 13, line, C_DIM, tw);
    }
    unsigned long long kbps = (len && cur_size) ? (cur_size * 8 / len) : 0;
    if (kbps >= 32)
        snprintf(line, sizeof line, "%s %lluK", cur_codec, kbps);
    else
        snprintf(line, sizeof line, "%s", cur_codec);
    text_mid(&font_g7, tx, sy + sh - 20, 13, line, C_DIM, tw);
}

/* White tag (dark text goes on it) with an accent bar after it. */
static void strip_tag(int sx, int sy, int strip_h, const char *s)
{
    ui_tag(&font_g9, sx, sy + 2, strip_h - 2, s, 1);
}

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
    gfx_rect(x0, cy, w, 1, C_HAIR);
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
static void draw_waves(int sx, int sy, int sw, int strip_h)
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
    int top = sy + strip_h + 4, mid = sy + strip_h + 4 + (124 - strip_h - 8) / 2;
    for (int c = 0; c < 2; c++) {
        int y0 = c ? mid + 2 : top, y1 = c ? sy + 120 : mid - 2;
        text_mid_center(&font_g11b, sx + 2, 18, (y0 + y1) / 2 - 8, 16, c ? "R" : "L", C_FG);
        draw_scope(sx + 22, y0, sx + sw - 4, y1, c, ui_meter_over(c) ? C_GOLD : C_CYAN, gain_q4);
    }
}

static void draw_now(void)
{
    gfx_clear(C_BG);
    eng_state_t st = engine_state();
    spec_step();

    /* Quiet top status bar. */
    char khz[16];
    rate_text(khz, sizeof khz);
    if (vol_shown) {
        char v[32];
        volume_text(v, sizeof v);
        text_mid(&font_g9, 12, 0, 28, v, C_GOLD, 92);
    } else if (st == ENG_PLAYING) {
        gfx_rect(12, 11, 5, 5, C_GOLD);
        char bl[24];
        snprintf(bl, sizeof bl, "BT %s", hp.codec);
        text_mid(&font_g7, 22, 0, 28, hp_music ? bl : "PLAYING", hp_music ? C_CYAN : C_FG, 60);
    } else if (st == ENG_PAUSED) {
        text_mid(&font_g7, 12, 0, 28, "PAUSED", C_GOLD, 64);
    } else {
        text_mid(&font_g7, 12, 0, 28, "STOPPED", C_DIM, 64);
    }

    if (!vol_shown && (sleep_until || sleep_mode_val == -1)) {
        char z[24];
        if (sleep_mode_val == -1)
            snprintf(z, sizeof z, "SLP END");
        else if (sleep_fade_active)
            snprintf(z, sizeof z, "FADE %lds", (sleep_until - now_cache + 999) / 1000);
        else
            snprintf(z, sizeof z, "SLP %ldm", (sleep_until - now_cache + 59999) / 60000);
        text_mid_center(&font_g7, 74, 84, 0, 28, z, C_GOLD);
    } else if (engine_speed() != 100) {
        char sp[32];
        int spct = engine_speed();
        snprintf(sp, sizeof sp, "%d.%02dx %s", spct / 100, spct % 100, khz[0] ? khz : cur_codec);
        text_mid_center(&font_g7, 74, 92, 0, 28, sp, C_GOLD);
    } else if (khz[0]) {
        char spec_hdr[32];
        snprintf(spec_hdr, sizeof spec_hdr, "%s %s", cur_codec, khz);
        text_mid_center(&font_g7, 74, 92, 0, 28, spec_hdr, C_MUTED);
    }

    char clk[8];
    clock_text(clk, sizeof clk);
    int clk_x = batt_pct >= 0 ? (batt_charging ? 194 : 202) : 228;
    text_mid_right(&font_g7, clk_x, 0, 28, clk, C_MUTED);
    battery(208, 9);

    /* The stage: 20 live bands with peak caps, or lyrics, cover, waves. */
    int sx = 12, sy = 28, sw = 216, sh = 124;
    if (opt_view == VIEW_COVER) {
        gfx_rect(sx, sy, sw, sh, C_WELL);
    }
    if (cue_playing)
        cue_sync_live();
    unsigned long long len = engine_length_ms(), el = engine_elapsed_ms();
    unsigned long long disp_el = el, disp_len = len;
    if (cue_playing && cue_loaded && cue_track_idx >= 0 && cue_track_idx < active_cue.ntracks) {
        const cue_track_t *ct = &active_cue.tracks[cue_track_idx];
        unsigned long long cend = ct->end_ms > ct->start_ms ? (unsigned long long)ct->end_ms : len;
        if (cend > ct->start_ms) {
            disp_el = el > ct->start_ms ? el - ct->start_ms : 0;
            disp_len = cend - ct->start_ms;
            if (disp_el > disp_len)
                disp_el = disp_len;
        }
    }
    char line[TAG_MAX + 64];
    if (opt_view == VIEW_LYRICS) {
        lyr_sync();
        draw_lyrics(sx, sy, sw, sh, el, len);
    } else if (opt_view == VIEW_COVER) {
        cover_sync();
        draw_cover(sx, sy, sw, sh, len);
    } else {

    /* Top strip inside spectrum stage */
    int strip_h = 19;
    if (cue_playing && cue_loaded && cue_track_idx >= 0)
        snprintf(line, sizeof line, "C%02d/%02d", cue_track_idx + 1, active_cue.ntracks);
    else if (from_queue || pidx < 0)
        snprintf(line, sizeof line, "QUEUE");
    else
        snprintf(line, sizeof line, "%02d/%02d", pidx + 1, nplist);
    strip_tag(sx, sy, strip_h, line);

    unsigned long long kbps = (len && cur_size) ? (cur_size * 8 / len) : 0;
    if (ab_b >= 0)
        snprintf(line, sizeof line, "A-B REPEAT");
    else if (ab_a >= 0)
        snprintf(line, sizeof line, "A SET · HOLD FOR B");
    else if (opt_view == VIEW_WAVE)
        snprintf(line, sizeof line, "L · R");
    else if (kbps >= 32)
        snprintf(line, sizeof line, "%lluK", kbps);
    else
        line[0] = '\0';
    text_mid_right(&font_g7, sx + sw, sy + 1, strip_h, line, C_MUTED);

    if (opt_view == VIEW_WAVE) {
        draw_waves(sx, sy, sw, strip_h);
    } else {
    int plot_y = sy + 24;
    int plot_h = 80;
    int plot_b = plot_y + plot_h;
    int bx0 = sx;
    gfx_rect(sx, plot_b + 1, sw, 1, C_BORDER);
    for (int b = 0; b < SPEC_BANDS; b++) {
        int bx = bx0 + b * 11;
        int bh = (spec_cur[b] * (plot_h - 6)) / 100;
        if (bh < 3)
            bh = 3;
        int ph = (spec_peak[b] * (plot_h - 4)) / 100;
        if (ph < bh + 2)
            ph = bh + 2;
        if (ph > plot_h - 2)
            ph = plot_h - 2;
        gfx_rect(bx, plot_b - bh, 7, bh, C_FG);
        if (spec_peak[b] > 2)
            gfx_rect(bx, plot_b - ph, 7, 2, C_ACCENT);
    }
    static const char *const axis[5] = {"63", "250", "1k", "4k", "16k"};
    for (int a = 0; a < 5; a++)
        text_mid_center(&font_g7, bx0 + (2 + 4 * a) * 11 + 3 - 15, 30, plot_b + 4, 14, axis[a], C_DIM);
    }
    }

    /* Track title (bold stark white) + surgical P4 gold favourite star ★ */
    char title[LIB_PATH];
    track_title(title, sizeof title);
    int is_fav = cur_path[0] && fav_index(cur_path) >= 0;
    split_title(title, 194);
    int two = now_lines[1][0] != '\0';
    int th = two ? 40 : 24, ty = 158 + (40 - th) / 2;
    ty = 158;
    th = 40;
    ui_focus_bar(0, ty, SCREEN_W, th);
    if (two) {
        text_mid(&font_g11b, 12, ty + 2, 18, now_lines[0], C_ON, 0);
        marquee_mid(MQ_NOW, &font_g11b, 12, ty + 20, 18, now_lines[1], C_ON, 194);
    } else {
        text_mid(&font_g11b, 12, ty, th, title, C_ON, 0);
    }
    icon_star(223, 178, is_fav, is_fav ? C_ON_ACC : C_DIM);

    const char *art_s = track_artist();
    text_mid(&font_g9, 12, 203, 16, art_s, C_FG, 216);
    if (cur_tags.album[0] && strcmp(cur_tags.album, art_s) != 0)
        text_mid(&font_g7, 12, 219, 13, cur_tags.album, C_MUTED, 216);

    /* The progress bar and its needle */
    char e[32];
    mmss(e, sizeof e, disp_el);
    gfx_rect(12, 239, 216, 2, C_TRACK);
    if (disp_len) {
        int fw = (int)(disp_el * 216ULL / disp_len);
        if (fw > 216)
            fw = 216;
        if (fw > 0)
            gfx_rect(12, 238, fw, 4, C_ACCENT);
        if (ab_a >= 0 && len > 0) {
            int ax = 12 + (int)((unsigned long long)ab_a * 216ULL / len);
            if (ax > 226) ax = 226;
            if (ab_b > ab_a) {
                int bx = 12 + (int)((unsigned long long)ab_b * 216ULL / len);
                if (bx > 226) bx = 226;
                if (bx > ax)
                    gfx_rect(ax, 238, bx - ax, 5, C_GOLD_WELL);
                gfx_rect(ax, 239, bx > ax ? bx - ax : 2, 3, C_GOLD);
                gfx_rect(bx, 235, 2, 10, C_GOLD);
            }
            gfx_rect(ax, 235, 2, 10, C_GOLD);
        }
        int nx = 12 + fw - 1;
        if (nx > 226)
            nx = 226;
        gfx_rect(nx, 235, 2, 11, C_FG);

        char rem[24], r[32];
        mmss(rem, sizeof rem, disp_len > disp_el ? disp_len - disp_el : 0);
        snprintf(r, sizeof r, "-%s", rem);
        text_mid_right(&font_g9, 228, 250, 16, r, C_MUTED);
    }
    text_mid(&font_g9, 12, 250, 16, e, C_FG, 0);

    /* Centered quiet button-only mode badges (replaces touch-only shuffle/repeat) */
    char flags[32] = "";
    if (opt_shuffle && opt_repeat != REP_OFF)
        snprintf(flags, sizeof flags, "SHUF · %s", opt_repeat == REP_ONE ? "REP1" : "REP");
    else if (opt_shuffle)
        snprintf(flags, sizeof flags, "SHUF");
    else if (opt_repeat != REP_OFF)
        snprintf(flags, sizeof flags, "%s", opt_repeat == REP_ONE ? "REP1" : "REP");
    if (flags[0]) {
        text_mid_center(&font_g7, 68, 104, 250, 16, flags, C_GOLD);
    } else if (disp_len) {
        char tot[24];
        mmss(tot, sizeof tot, disp_len);
        text_mid_center(&font_g7, 68, 104, 250, 16, tot, C_DIM);
    }

    /* What comes next, then the help bar with the volume */
    const char *nl = nq && opt_repeat != REP_ONE ? "QUEUE" : "NEXT";
    int nw = gfx_text_width(&font_g7, nl) + 9;
    ui_outline(12, 272, nw, 15, C_FG);
    text_mid(&font_g7, 17, 272, 15, nl, C_FG, 0);
    char nt[LIB_PATH];
    next_title(nt, sizeof nt);
    text_mid(&font_g9, 12 + nw + 8, 270, 20, nt, C_FG, 208 - nw);
    volume_text(line, sizeof line);
    draw_help2("HOLD PLAY: QUICK", C_MUTED, line, vol_shown ? C_GOLD : C_FG);
}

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
    draw_list("RECENT", info, "PLAY: START · HOLD: OPTIONS", nrecent, rec_cursor, &rec_top, recent_row,
              "Tracks you play show here");
}

static void draw_top(void)
{
    char info[64];
    snprintf(info, sizeof info, "%d TRACK%s · MOST PLAYS FIRST", ntop, ntop == 1 ? "" : "S");
    draw_list("MOST PLAYED", info, "PLAY: START · HOLD: OPTIONS", ntop, top_cursor, &top_top, top_row,
              "A track counts after 30 s");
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

static void draw_search(void)
{
    if (s_focus) {
        char title[SQ_MAX + 8], info[64];
        snprintf(title, sizeof title, "“%s”", sq);
        if (s_total > nsres)
            snprintf(info, sizeof info, "FIRST %d OF %d", nsres, s_total);
        else
            snprintf(info, sizeof info, "%d FOUND", nsres);
        draw_list(title, info, "PLAY: START · HOLD: OPTIONS", nsres, s_cursor, &s_top, search_row, "No matches");
        return;
    }
    gfx_clear(C_BG);
    draw_header("SEARCH");
    char info[64];
    if (!sq_len)
        snprintf(info, sizeof info, "%s", index_busy() ? "READING TAGS…" : "ARTISTS, TITLES AND ALBUMS");
    else if (s_total)
        snprintf(info, sizeof info, "%d FOUND", s_total);
    else
        snprintf(info, sizeof info, "%s", index_busy() ? "NO MATCH YET · READING TAGS" : "NO MATCHES");
    draw_info(info, C_DIM, NULL, 0);

    /* The words typed so far, and the caret. */
    int qy = LIST_Y + 10;
    gfx_rect(12, qy, 216, 30, C_SURF);
    int cx = sq_len ? text_mid_bold(&font_g11, 12, qy, 30, sq, C_FG, 200) + 3 : 12;
    if (!sq_len)
        text_mid(&font_g11, 18, qy, 30, "Artist, title, album…", C_DIM, 200);
    gfx_rect(cx, qy + 7, 2, 16, C_GOLD);

    /* The reel of 7 letters; the middle one is typed by Play. */
    int py = qy + 42, cw = 30;
    gfx_rect(0, py, SCREEN_W, 38, C_SURF);
    gfx_rect(0, py, SCREEN_W, 1, C_HAIR);
    gfx_rect(0, py + 37, SCREEN_W, 1, C_HAIR);
    for (int d = -3; d <= 3; d++) {
        int k = ((s_pick + d) % N_PICK + N_PICK) % N_PICK;
        char buf[2];
        const char *lab = pick_label(k, buf);
        int x = SCREEN_W / 2 - cw / 2 + d * cw;
        if (d == 0) {
            gfx_rect(x, py - 3, cw, 44, C_BLUE);
            gfx_rect(x, py - 3, cw, 3, C_GOLD);
            text_mid_center(lab[1] ? &font_g9 : &font_g11b, x, cw, py - 1, 42, lab, C_ON_BLUE);
        } else {
            uint32_t c = d == -1 || d == 1 ? C_MUTED : C_DIM;
            text_mid_center(lab[1] ? &font_g7 : &font_g11, x, cw, py, 38, lab, c);
        }
    }

    /* Preview results / quiet instructions. */
    int y = py + 46, bottom = list_bottom();
    if (!sq_len) {
        text_mid(&font_g9, 12, y + 4, 16, "Prev / Next: step letter reel", C_DIM, 212);
        text_mid(&font_g9, 12, y + 22, 16, "Play: type · DEL, OK: left of A", C_DIM, 212);
        text_mid(&font_g9, 12, y + 40, 16, "Hold Play: jump into results", C_DIM, 212);
    }
    for (int i = 0; i < nsres && y + ROW_H - 1 <= bottom; i++, y += ROW_H) {
        const idx_track_t *t = ix(sres[i]);
        text_mid(&font_g11b, 12, y + 6, 17, t->title, C_FG, 216);
        char l2[LIB_PATH];
        snprintf(l2, sizeof l2, "%s · %s", t->artist, t->album);
        text_mid(&font_g9, 12, y + 25, 14, l2, C_MUTED, 216);
        gfx_rect(12, y + ROW_H - 1, 216, 1, C_HAIR);
    }
    if (mini_on())
        draw_mini();
    draw_help2("PLAY: TYPE · HOLD: RESULTS", C_MUTED, sq_len ? "DELETE" : "BACK", C_FG);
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
    int nw = gfx_text_width(&font_g11b, s) * 4 - 4;
    int tx = x + (w - nw) / 2;
    int ty = y + (w + 44) / 2;
    gfx_text_scaled(&font_g11b, tx, ty, s, C_INK_DARK, 4);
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
    snprintf(info, sizeof info, "%d UP NEXT", nq);
    draw_list("QUEUE", info, "PLAY: START · HOLD: OPTIONS", nq, q_cursor, &q_top, queue_row,
              "Empty. Hold Play on a track");
}

/* The Play-hold menu: a sheet over the dimmed screen, titled with the song. */
static void draw_menu(void)
{
    int w = 216, ih = ROW1_H, hdr = 32, h = hdr + menu_n * ih + 8;
    int x = (SCREEN_W - w) / 2, y = (HELP_Y - h) / 2;
    gfx_dim(0, 0, SCREEN_W, HELP_Y);
    gfx_rect(x, y, w, h, C_SURF);
    ui_outline(x, y, w, h, C_FG);
    gfx_rect(x, y, w, hdr - 4, menu_confirm ? C_GOLD : C_FG);
    char name[LIB_PATH], title[LIB_PATH + 16];
    if (menu_group)
        snprintf(name, sizeof name, "%s", menu_path);
    else
        strip_ext(name, sizeof name, base_name(menu_path));
    snprintf(title, sizeof title, menu_confirm ? "Delete %s?" : "%s", name);
    text_mid(&font_g9, x + 12, y, hdr - 4, title, C_INK_DARK, w - 24);
    for (int i = 0; i < menu_n; i++) {
        int ry = y + hdr + i * ih;
        int sel = i == menu_cursor;
        if (sel) {
            ui_focus_bar(x, ry, w, ih - 2);
            text_mid(&font_g11b, x + 12, ry + 1, ih - 4, menu_label(menu_items[i]),
                          C_ON, w - 34);
        } else {
            text_mid(&font_g11b, x + 12, ry + 1, ih - 4, menu_label(menu_items[i]),
                     C_SOFT, w - 28);
        }
    }
    draw_help("PLAY: CHOOSE");
}

/* The quick panel, over the lower part of Now Playing. */
static void draw_quick(void)
{
    int y = SCREEN_H - QUICK_H + quick_offset();
    gfx_dim(0, 0, SCREEN_W, y);
    gfx_rect(0, y, SCREEN_W, SCREEN_H - y, C_SURF);
    int qw = gfx_text_width(&font_g11b, "QUICK") + 24;
    gfx_rect(0, y, SCREEN_W, 1, C_FG);
    gfx_rect(0, y, qw, 28, C_FG);
    gfx_rect(qw + 3, y, 3, 28, C_ACCENT);
    gfx_rect(0, y + 28, SCREEN_W, 1, C_FG);
    text_mid(&font_g11b, 12, y, 28, "QUICK", C_INK_DARK, 0);
    for (int i = 0; i < N_QP; i++) {
        char val[96], v[112];
        int sel = i == quick_cur;
        const char *l = quick_text(i, val, sizeof val);
        snprintf(v, sizeof v, sel && i != QP_SONG ? "‹ %s ›" : "%s", val);
        draw_row1(y + 29 + i * ROW1_H, sel, l, v, 1);
    }
    if (y + QUICK_H <= SCREEN_H)
        draw_help(quick_cur == QP_SONG ? "VOL: MOVE · PLAY: OPEN" : "VOL: MOVE · PREV / NEXT: CHANGE");
}

/* Start screen: quiet, authentic 2000s pocket-MP3 / OLED Walkman power-on.
 * Pure black canvas, centered pixel wordmark, minimal 3-bar audio mark, and
 * a segmented LCD status bar — no poster graphics or fake percentages. */
void ui_splash(const char *status)
{
    style_load();
    gfx_clear(C_BG);

    /* Minimal OLED audio-level mark centered above the device wordmark */
    gfx_rect(84, 114, 24, 1, C_HAIR);
    gfx_rect(132, 114, 24, 1, C_HAIR);
    gfx_rect(114, 111, 2, 6, C_BLUE);
    gfx_rect(119, 106, 2, 11, C_FG);
    gfx_rect(124, 109, 2, 8, C_ACCENT);

    /* Crisp centered device wordmark in native Galmuri11 Bold */
    int nw = gfx_text_width(&font_g11b, opt_device_name);
    int nx = (SCREEN_W - nw) / 2;
    if (nx < 16)
        nx = 16;
    text_mid(&font_g11b, nx, 128, 18, opt_device_name, C_FG, SCREEN_W - 32);

    /* Quiet hardware model tag */
    const char *sub = "V1";
    int sw = gfx_text_width(&font_g7, sub);
    text_mid(&font_g7, (SCREEN_W - sw) / 2, 152, 12, sub, C_DIM, SCREEN_W - 32);

    /* Thin structural divider above the bottom status readout */
    gfx_rect(36, 236, SCREEN_W - 72, 1, C_HAIR);

    /* Honest centered boot status line */
    const char *msg = (status && status[0]) ? status : "Starting…";
    int mw = gfx_text_width(&font_g9, msg);
    int mx = (SCREEN_W - mw) / 2;
    if (mx < 16)
        mx = 16;
    text_mid(&font_g9, mx, 250, 14, msg, C_SOFT, SCREEN_W - 32);

    /* 12-cell segmented pocket-LCD activity strip */
    const int cells = 12;
    const int cw = 9, ch = 3, gap = 4;
    const int total_w = cells * cw + (cells - 1) * gap;
    const int sx = (SCREEN_W - total_w) / 2;
    const int sy = 274;
    int ready = (strstr(msg, "Ready") || strstr(msg, "ready")) ? 1 : 0;
    int lit = ready ? cells : 5;
    for (int i = 0; i < cells; i++) {
        uint32_t col = C_TRACK;
        if (i < lit) {
            if (!ready && i == lit - 1)
                col = C_FG;
            else
                col = C_BLUE;
        }
        gfx_rect(sx + i * (cw + gap), sy, cw, ch, col);
    }
}

/* A short message in a strip of its own at the very top, over the header:
 * nothing from the rows down is ever covered. Two small lines when it is
 * too long for one. */
static void draw_toast(void)
{
    int bare = !usbi_on && !plug_on && (mode == MODE_HOME || mode == MODE_NOW);
    int h = bare ? 28 : HDR_H - 1;            /* those two have a lower top row */
    gfx_rect(0, 0, SCREEN_W, h, C_SURFHI);
    gfx_rect(0, 0, 4, h, C_GOLD);
    gfx_rect(0, h - 1, SCREEN_W, 1, C_GOLD);
    if (gfx_text_width(&font_g9, toast) <= 212) {
        text_mid(&font_g9, 12, 0, h - 1, toast, C_ON, 216);
        return;
    }
    char l1[sizeof toast];
    size_t n = gfx_text_fit(&font_g7, toast, 212);
    snprintf(l1, sizeof l1, "%.*s", (int)n, toast);
    const char *l2 = toast + n;
    while (*l2 == ' ')
        l2++;
    int m = (h - 1) / 2;
    text_mid(&font_g7, 12, 1, m, l1, C_ON, 216);
    text_mid(&font_g7, 12, m, h - 1 - m, l2, C_ON, 216);
}

static void draw_dac(void)
{
    gfx_clear(C_BG);
    draw_header("USB DAC");
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_BG);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);
    int dac_live = uac2_active();
    text_mid(&font_g7, 12, HDR_H, BAR_H - 1,
             uac2.simulated ? "CS43131 · SIMULATED UAC2" : "DUAL CS43131 · UAC2 ASYNC",
             dac_live ? C_SOFT : C_MUTED, 158);
    if (dac_live) {
        const char *badge = uac2.simulated
            ? ((uac2.mode == V1_UAC2_MUTED) ? "SIM MUTE" : "SIM")
            : ((uac2.mode == V1_UAC2_MUTED) ? "MUTED" : "LIVE");
        int bw = (uac2.simulated && uac2.mode == V1_UAC2_MUTED) ? 54
               : (uac2.mode == V1_UAC2_MUTED) ? 44 : 38;
        int bx = 226 - bw;
        gfx_rect(bx, HDR_H + 3, bw, BAR_H - 7, C_GOLD_WELL);
        ui_outline(bx, HDR_H + 3, bw, BAR_H - 7, C_GOLD);
        text_mid_center(&font_g7, bx, bw, HDR_H + 3, BAR_H - 7, badge, C_GOLD);
    } else {
        text_mid_right(&font_g7, 228, HDR_H, BAR_H - 1,
                       uac2.simulated ? "DRY-RUN" : "STANDBY", C_MUTED);
    }

    /* Dual-CS43131 UAC2 telemetry card (honestly distinguishes real I2C probe vs dry-run). */
    int tx = 12, ty = LIST_Y + 6, tw = 216, th = 72;
    gfx_rect(tx, ty, tw, th, C_WELL);
    ui_outline(tx, ty, tw, th, dac_live ? C_GOLD : C_BORDER);
    gfx_rect(tx, ty, 4, th, dac_live ? C_GOLD : C_BLUE);
    if (dac_live)
        gfx_rect(tx + 4, ty + 1, 1, th - 2, C_GOLD_GLOW);

    char rate_short[16], rate_full[20], vol_str[16];
    uac2_rate_short(uac2.sample_rate_hz, rate_short, sizeof rate_short);
    uac2_rate_khz(uac2.sample_rate_hz, rate_full, sizeof rate_full);
    uac2_vol_text(uac2.hw_vol_steps, vol_str, sizeof vol_str);

    const char *probe_hdr = dac_probe.simulated
        ? "CS43131 · HOST PROBE"
        : (dac_probe.bus_ok ? "CS43131 · I2C-3 OK" : "CS43131 · NO I2C-3");
    text_mid_bold(&font_g11, tx + 11, ty + 7, 16, probe_hdr, C_FG, 146);
    char fmt_s[20];
    snprintf(fmt_s, sizeof fmt_s, "32B/%s", rate_short);
    text_mid_right(&font_g7, tx + tw - 8, ty + 7, 16, fmt_s, dac_live ? C_GOLD : C_CYAN);

    /* Pure-integer 16.16 UAC2 Async Feedback formatting */
    uint32_t fb_int = uac2.async_feedback_q16 >> 16;
    uint32_t fb_frac = (uint32_t)((((uint64_t)(uac2.async_feedback_q16 & 0xFFFFu)) * 10000u) >> 16);
    char fb_line[64];
    if (uac2.simulated) {
        snprintf(fb_line, sizeof fb_line, "%s",
                 dac_live ? "SIM ONLY · NO UAC2 GADGET" : "DRY-RUN · READ-ONLY I2C");
    } else {
        snprintf(fb_line, sizeof fb_line, "FB %u.%04u · %s",
                 (unsigned)fb_int, (unsigned)fb_frac,
                 dac_live ? "ASYNC LOCK" : "I2C-3 OK");
    }
    text_mid(&font_g7, tx + 11, ty + 28, 13, fb_line, uac2.simulated && dac_live ? C_GOLD : C_MUTED, tw - 18);

    char hw_line[64];
    snprintf(hw_line, sizeof hw_line, "%s %s · REG 0x%02X",
             uac2.hw_i2c_applied ? "HW REG" : "STAGED",
             vol_str, (unsigned)uac2.hw_vol_steps);
    text_mid(&font_g7, tx + 11, ty + 48, 14, hw_line,
             dac_live ? C_GOLD : C_CYAN, tw - 18);

    /* 4 button-stepped USB DAC configuration rows. */
    static const char *const labels[N_DAC_ROWS] = {
        "USB DAC Stream", "PCM Rate", "DAC Filter", "HW Vol · Gain"
    };
    char vals[N_DAC_ROWS][32];
    if (uac2.simulated) {
        snprintf(vals[0], sizeof vals[0], "%s",
                 uac2.mode == V1_UAC2_STREAMING ? "Sim Only"
                 : uac2.mode == V1_UAC2_MUTED ? "Sim Muted" : "Standby");
    } else {
        snprintf(vals[0], sizeof vals[0], "%s",
                 uac2.mode == V1_UAC2_STREAMING ? "UAC2 Async"
                 : uac2.mode == V1_UAC2_MUTED ? "Muted" : "Standby");
    }
    snprintf(vals[1], sizeof vals[1], "%s", rate_full);
    snprintf(vals[2], sizeof vals[2], "%s", dac_filter_name((int)uac2.filter));
    snprintf(vals[3], sizeof vals[3], "%s · %s", vol_str, uac2.gain_high ? "Hi" : "Lo");

    int ry0 = ty + th + 8;
    for (int i = 0; i < N_DAC_ROWS; i++) {
        draw_row1(ry0 + i * ROW1_H, i == dac_cursor, labels[i], vals[i], 1);
    }

    /* Grounded button-only hint strip. */
    draw_help(uac2.simulated ? "SIMULATED · NO UAC2 GADGET" : "VOL+/-: HW PASS · PLAY");
}

static void draw_modem(void)
{
    if (modem_n <= 0)
        modem_load_messages();
    gfx_clear(C_BG);
    draw_header("MODEM");
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_BG);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);

    char src_badge[24];
    if (modem_from_card)
        snprintf(src_badge, sizeof src_badge, "%d /card", modem_n);
    else
        snprintf(src_badge, sizeof src_badge, "BUILTIN");
    int rx = text_mid_right(&font_g7, 228, HDR_H, BAR_H - 1, src_badge,
                            modem_from_card ? C_GOLD : C_MUTED);
    text_mid(&font_g7, 12, HDR_H, BAR_H - 1, "FSK 1008/1500HZ · TX ONLY", C_DIM, rx - 18);

    /* Active payload telemetry & preview box (y = 62..126) */
    const modem_msg_t *cur = &modem_msgs[modem_idx];
    unsigned plen = (unsigned)strlen(cur->text);
    unsigned pframes = modem_frame_frames(plen);
    unsigned dur10 = (pframes * 10u + 24000u) / 48000u;

    int bx = 12, by = 62, bw = 216, bh = 64;
    gfx_rect(bx, by, bw, bh, C_WELL);
    ui_outline(bx, by, bw, bh, modem_tx_count > 0 ? C_GOLD : C_BORDER);

    char meta[32];
    snprintf(meta, sizeof meta, "%uB · %u.%us", plen, dur10 / 10u, dur10 % 10u);
    int mx = text_mid_right(&font_g7, bx + bw - 8, by + 6, 13, meta, C_MUTED);
    text_mid_bold(&font_g9, bx + 8, by + 5, 15, cur->label, C_FG, mx - (bx + 14));

    text_mid(&font_g9, bx + 8, by + 24, 15, cur->text, C_CYAN, bw - 16);

    char tx_s[56];
    if (modem_tx_count > 0) {
        unsigned ld10 = (modem_last_frames * 10u + 24000u) / 48000u;
        snprintf(tx_s, sizeof tx_s, "TX #%u · %u.%us · 3.5MM JACK",
                 modem_tx_count, ld10 / 10u, ld10 % 10u);
    } else if (modem_from_card) {
        snprintf(tx_s, sizeof tx_s, "LOADED /card/modem.txt (%d)", modem_n);
    } else {
        snprintf(tx_s, sizeof tx_s, "ADD /card/modem.txt FOR CUSTOM TX");
    }
    text_mid(&font_g7, bx + 8, by + 46, 13, tx_s,
             modem_tx_count > 0 ? C_GOLD : C_DIM, bw - 16);

    /* The messages to pick from */
    int vis = TOOL_ROWS;
    for (int k = 0; k < vis && modem_top + k < modem_n; k++) {
        int i = modem_top + k;
        char bstr[16];
        snprintf(bstr, sizeof bstr, "%uB · TX", (unsigned)strlen(modem_msgs[i].text));
        draw_row1(TOOL_Y + k * ROW1_H, i == modem_idx, modem_msgs[i].label, bstr, 1);
    }
    draw_scroll(TOOL_Y, vis * ROW1_H, modem_top, vis, modem_n);

    draw_help("PLAY: SEND FSK");
}

static void draw_ir(void)
{
    v1_ir_preset_t p_buf;
    const v1_ir_preset_t *p = ir_get_preset_any(ir_preset_idx, &p_buf) ? &p_buf : NULL;
    gfx_clear(C_BG);
    draw_header("IR BLASTER");
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_BG);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);

    char subbar[44], rate_lbl[20];
    if (p)
        snprintf(subbar, sizeof subbar, "%uKHZ L/-R -> %uKHZ IR",
                 p->audio_hz / 1000u, p->optical_hz / 1000u);
    else
        snprintf(subbar, sizeof subbar, "19KHZ STEREO -> 38KHZ IR");
    snprintf(rate_lbl, sizeof rate_lbl, "%ukHz · +%d.ir", ir_rate / 1000u, ir_custom_n);
    int rx = text_mid_right(&font_g7, 228, HDR_H, BAR_H - 1, rate_lbl, C_MUTED);
    text_mid(&font_g7, 12, HDR_H, BAR_H - 1, subbar, C_DIM, rx - 18);

    /* Burst telemetry & 32-bar pulse envelope preview box (y = 62..126) */
    int bx = 12, by = 62, bw = 216, bh = 64;
    gfx_rect(bx, by, bw, bh, C_WELL);
    ui_outline(bx, by, bw, bh, (ir_tx_count > 0 && ir_last_idx == ir_preset_idx) ? C_GOLD : C_BORDER);
    if (p) {
        char code_s[40], grp_s[28];
        if (p->proto == V1_IR_NEC_EXT)
            snprintf(code_s, sizeof code_s, "%s 0x%04X:0x%02X",
                     v1_ir_proto_name(p->proto), (unsigned)p->address, (unsigned)p->command);
        else
            snprintf(code_s, sizeof code_s, "%s 0x%02X:0x%02X",
                     v1_ir_proto_name(p->proto), (unsigned)(p->address & 0xFFu), (unsigned)p->command);
        snprintf(grp_s, sizeof grp_s, "%s · %s",
                 p->group, p->category == V1_IR_CAT_PROJ ? "PROJ" : "TV");
        int gx = text_mid_right(&font_g7, bx + bw - 8, by + 5, 13, grp_s, C_MUTED);
        text_mid(&font_g7, bx + 8, by + 5, 13, code_s, C_CYAN, gx - (bx + 14));

        /* 32-cell mark/space burst envelope */
        uint8_t env[32];
        v1_ir_burst_envelope(p, env, 32u);
        int wx = bx + 12, wy = by + 23, wh = 18;
        gfx_rect(wx - 2, wy + wh, 196, 1, C_HAIR);
        for (int i = 0; i < 32; i++) {
            int h = (env[i] * wh) / 100;
            if (h < 2) h = 2;
            uint32_t col = env[i] >= 70 ? C_CYAN : C_BLUE;
            gfx_rect(wx + i * 6, wy + (wh - h), 4, h, col);
        }

        char tx_s[48];
        if (ir_tx_count > 0)
            snprintf(tx_s, sizeof tx_s, "TX #%u · %u FR · DUAL-IR 3.5MM",
                     ir_tx_count, ir_last_frames);
        else
            snprintf(tx_s, sizeof tx_s, "READY · %d CODES (%d /card/ir)",
                     ir_count_in_cat_all(ir_cat), ir_custom_n);
        text_mid(&font_g7, bx + 8, by + 46, 13, tx_s,
                 ir_tx_count > 0 ? C_GOLD : C_DIM, bw - 16);
    }

    /* The library, the carrier, the sweep, then the codes */
    int total = ir_total_rows();
    int vis = TOOL_ROWS;
    for (int k = 0; k < vis && ir_top + k < total; k++) {
        int i = ir_top + k;
        char name[32], val[22];
        if (i == 0) {
            snprintf(name, sizeof name, "Library");
            snprintf(val, sizeof val, "%s (%d)",
                     v1_ir_cat_name(ir_cat), ir_count_in_cat_all(ir_cat));
        } else if (i == 1) {
            snprintf(name, sizeof name, "Carrier PCM");
            snprintf(val, sizeof val, "%u kHz", ir_rate / 1000u);
        } else if (i == 2) {
            int pw = v1_ir_sweep_power_indices(ir_cat, NULL, 0);
            snprintf(name, sizeof name, "Power Sweep");
            snprintf(val, sizeof val, "TV-B-Gone (%d)", pw);
        } else {
            int g = ir_index_in_cat_all(ir_cat, i - 3);
            v1_ir_preset_t pr;
            if (ir_get_preset_any(g, &pr)) {
                snprintf(name, sizeof name, "%s", pr.name);
                if (pr.proto == V1_IR_NEC_EXT)
                    snprintf(val, sizeof val, "%04X:%02X", (unsigned)pr.address, (unsigned)pr.command);
                else
                    snprintf(val, sizeof val, "%02X:%02X", (unsigned)(pr.address & 0xFFu), (unsigned)pr.command);
            } else {
                name[0] = '\0';
                val[0] = '\0';
            }
        }
        draw_row1(TOOL_Y + k * ROW1_H, i == ir_cursor, name, val, 1);
    }
    draw_scroll(TOOL_Y, vis * ROW1_H, ir_top, vis, total);

    draw_help("PLAY: SEND / SWEEP");
}

static void draw_siggen(void)
{
    int running = 0;
    v1_sig_wave_t w;
    int f_idx, inv, lv_idx;
    unsigned txc, lfr;
    pthread_mutex_lock(&sig_mu);
    running = sig_running;
    w = sig_wave;
    f_idx = sig_freq_idx;
    inv = sig_invert_r;
    lv_idx = sig_level_idx;
    txc = sig_tx_count;
    lfr = sig_last_frames;
    pthread_mutex_unlock(&sig_mu);

    gfx_clear(C_BG);
    draw_header("SIGNAL GEN");
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_BG);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);
    static const char *const ch_tag[4] = { "L=R", "L=-R", "L-ONLY", "R-ONLY" };
    static const char *const ch_row[4] = { "In-Phase L=R", "Invert L=-R", "Left Only", "Right Only" };
    if (running) {
        int bw = 38;
        int bx = 226 - bw;
        gfx_rect(bx, HDR_H + 3, bw, BAR_H - 7, C_GOLD_WELL);
        ui_outline(bx, HDR_H + 3, bw, BAR_H - 7, C_GOLD);
        text_mid_center(&font_g7, bx, bw, HDR_H + 3, BAR_H - 7, "LIVE", C_GOLD);
        text_mid(&font_g7, 12, HDR_H, BAR_H - 1, "CONTINUOUS 48KHZ · JACK", C_SOFT, bx - 18);
    } else {
        int rx = text_mid_right(&font_g7, 228, HDR_H, BAR_H - 1, ch_tag[inv & 3], C_MUTED);
        text_mid(&font_g7, 12, HDR_H, BAR_H - 1, "DUAL CS43131 LAB · 48KHZ", C_DIM, rx - 18);
    }

    /* Live waveform preview box (y = 62..126) */
    int bx = 12, by = 62, bw = 216, bh = 62;
    gfx_rect(bx, by, bw, bh, C_WELL);
    ui_outline(bx, by, bw, bh, (running || txc > 0) ? C_GOLD : C_BORDER);
    {
        v1_siggen_t g;
        unsigned vis_hz = w == V1_SIG_SWEEP ? 440u : 1500u;
        v1_siggen_init(&g, w, 48000u, vis_hz, 24000);
        v1_siggen_set_phase_invert(&g, inv);
        if (w == V1_SIG_SWEEP)
            v1_siggen_set_sweep(&g, 400u, 10000u, 2u);
        int16_t buf[96 * 2];
        v1_siggen_fill(&g, buf, 96u);
        int mid_y = by + 26;
        gfx_rect(bx + 8, mid_y, bw - 16, 1, C_HAIR);
        for (int i = 0; i < 96; i++) {
            int x = bx + 12 + i * 2;
            int yl = mid_y - (buf[i * 2] * 16) / 24000;
            int yr = mid_y - (buf[i * 2 + 1] * 16) / 24000;
            if (inv != 3)
                gfx_rect(x, yl, 2, 2, C_CYAN);
            if (inv == 1 || inv == 3)
                gfx_rect(x, yr, 2, 2, C_GOLD);
        }
        char st[56];
        if (running)
            snprintf(st, sizeof st, "LIVE · %s · %u FR", ch_tag[inv & 3], lfr);
        else if (txc > 0)
            snprintf(st, sizeof st, "TX #%u · %u FR · %s", txc, lfr, sig_level_names[lv_idx]);
        else
            snprintf(st, sizeof st, "READY · %s · %s", sig_wave_names[w], ch_tag[inv & 3]);
        text_mid(&font_g7, bx + 8, by + 45, 13, st, (running || txc > 0) ? C_GOLD : C_DIM, bw - 16);
    }

    const char *labels[5] = { "Waveform", "Frequency", "L/R Route", "Output Level", "Tone Output" };
    char vals[5][24];
    snprintf(vals[0], sizeof vals[0], "%s", sig_wave_names[w]);
    if (w == V1_SIG_SWEEP)
        snprintf(vals[1], sizeof vals[1], "20-20k Hz");
    else if (w == V1_SIG_PINK)
        snprintf(vals[1], sizeof vals[1], "Wideband");
    else
        snprintf(vals[1], sizeof vals[1], "%u Hz", sig_freqs[f_idx]);
    snprintf(vals[2], sizeof vals[2], "%s", ch_row[inv & 3]);
    snprintf(vals[3], sizeof vals[3], "%s", sig_level_names[lv_idx]);
    snprintf(vals[4], sizeof vals[4], running ? "ON · Stop" : "OFF · Start");

    for (int i = 0; i < 5; i++)
        draw_row1(TOOL_Y + i * ROW1_H, i == sig_cursor, labels[i], vals[i], 1);

    draw_help2("PLAY: CHANGE", C_MUTED, running ? "BACK:STOP" : "BACK", C_FG);
}

static void draw_vault(void)
{
    if (vault_n <= 0)
        vault_load_entries();
    int code = 0, rem = 30, synced = 1;
    vault_compute(vault_idx, &code, &rem, &synced);

    gfx_clear(C_BG);
    draw_header("2FA VAULT");
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_BG);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);

    if (!synced && !vault_qr) {
        int rx = text_mid_right(&font_g7, 228, HDR_H, BAR_H - 1, "CLOCK UNSYNC", C_GOLD);
        text_mid(&font_g7, 12, HDR_H, BAR_H - 1, "SYNC VIA WIFI OR ADB", C_GOLD, rx - 18);
    } else if (vault_qr) {
        int rx = text_mid_right(&font_g7, 228, HDR_H, BAR_H - 1, "QR V3-L", C_MUTED);
        text_mid(&font_g7, 12, HDR_H, BAR_H - 1,
                 vault_from_card ? "/card/vault.txt · QR" : "DEMO · SCANNABLE QR", C_DIM, rx - 18);
    } else {
        int rx = text_mid_right(&font_g7, 228, HDR_H, BAR_H - 1,
                                vault_from_card ? "vault.txt" : "DEMO", C_MUTED);
        text_mid(&font_g7, 12, HDR_H, BAR_H - 1, "RFC 6238 · 30S STEP", C_DIM, rx - 18);
    }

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
        ui_outline(ox - 1, oy - 1, box + 2, box + 2, C_GOLD);
        if (sz == V1_QR_SIZE) {
            for (int y = 0; y < V1_QR_SIZE; y++) {
                for (int x = 0; x < V1_QR_SIZE; x++) {
                    if (mods[y * V1_QR_SIZE + x])
                        gfx_rect(ox + quiet + x * cell, oy + quiet + y * cell, cell, cell, 0x000000u);
                }
            }
        } else {
            text_mid_center(&font_g9, ox + 8, box - 16, oy + box / 2 - 8, 16,
                            "QR >53B LIMIT", 0x000000u);
        }
        text_mid_center(&font_g11b, 12, 216, 224, 18, e->qr_title, C_FG);
        text_mid_center(&font_g7, 10, 220, 244, 14, e->qr_payload, C_CYAN);
        {
            char pg[44];
            snprintf(pg, sizeof pg, "CARD %d/%d · %s",
                     vault_idx + 1, vault_n, vault_from_card ? "vault.txt" : "DEMO");
            text_mid_center(&font_g7, 12, 216, 264, 14, pg, C_DIM);
        }
    } else {
        vault_drawn_sec = vault_now_sec();

        /* Hero TOTP Token Box (y = 64..152) */
        int bx = 12, by = 64, bw = 216, bh = 88;
        if (!synced) {
            gfx_rect(bx, by, bw, bh, C_GOLD_WELL);
            ui_outline(bx, by, bw, bh, C_GOLD);
            text_mid(&font_g9, bx + 10, by + 6, 16, e->label, C_FG, bw - 72);
            text_mid_right(&font_g9, bx + bw - 10, by + 6, 16, "UNSYNC", C_GOLD);
            {
                const char *tok = "--- ---";
                int tw = gfx_text_width(&font_g11b, tok) * 2;
                int tx = bx + (bw - tw) / 2;
                gfx_text_scaled(&font_g11b, tx, by + 54, tok, C_GOLD, 2);
            }
            gfx_rect(bx + 10, by + 64, bw - 20, 18, C_BG);
            ui_outline(bx + 10, by + 64, bw - 20, 18, C_GOLD_GLOW);
            text_mid_center(&font_g7, bx + 12, bw - 24, by + 64, 18,
                            "CLOCK NOT SET · SYNC WIFI/ADB", C_GOLD);
        } else {
            gfx_rect(bx, by, bw, bh, C_WELL);
            ui_outline(bx, by, bw, bh, rem <= 5 ? C_GOLD : C_BORDER);
            text_mid(&font_g9, bx + 10, by + 6, 16, e->label, C_CYAN, bw - 60);
            {
                char rs[12];
                snprintf(rs, sizeof rs, "%02ds", rem);
                text_mid_right(&font_g9, bx + bw - 10, by + 6, 16, rs, rem <= 5 ? C_GOLD : C_MUTED);
            }
            {
                char tok[16];
                snprintf(tok, sizeof tok, "%03d %03d", code / 1000, code % 1000);
                int tw = gfx_text_width(&font_g11b, tok) * 2;
                int tx = bx + (bw - tw) / 2;
                gfx_text_scaled(&font_g11b, tx, by + 54, tok, C_FG, 2);
            }
            /* 30-second countdown bar */
            int bar_x = bx + 12, bar_y = by + 68, bar_w = bw - 24;
            int fill_w = (bar_w * rem) / 30;
            gfx_rect(bar_x, bar_y, bar_w, 6, C_HAIR);
            gfx_rect(bar_x, bar_y, fill_w, 6, rem <= 5 ? C_GOLD : C_BLUE);
            if (vault_n > 4) {
                char pg[16];
                snprintf(pg, sizeof pg, "%d/%d", vault_idx + 1, vault_n);
                int px = text_mid_right(&font_g7, bx + bw - 12, by + 76, 10, pg, C_MUTED);
                text_mid(&font_g7, bx + 12, by + 76, 10, e->issuer, C_DIM, px - (bx + 18));
            } else {
                text_mid(&font_g7, bx + 12, by + 76, 10, e->issuer, C_DIM, bw - 24);
            }
        }

        /* The accounts, a window of four */
        int vis = vault_n < 4 ? vault_n : 4;
        int top = vault_idx - 1;
        if (top > vault_n - vis) top = vault_n - vis;
        if (top < 0) top = 0;
        for (int row = 0; row < vis; row++) {
            int i = top + row;
            char ct[16];
            if (synced) {
                int c_i = 0;
                vault_compute(i, &c_i, NULL, NULL);
                snprintf(ct, sizeof ct, "%03d %03d", c_i / 1000, c_i % 1000);
            } else {
                snprintf(ct, sizeof ct, "UNSYNC");
            }
            draw_row1(162 + row * ROW1_H, i == vault_idx, vault_entries[i].label, ct, 1);
        }
    }

    draw_help(vault_qr ? "PLAY: SHOW CODE" : "PLAY: SHOW QR");
}

static void draw_hex(void)
{
    gfx_clear(C_BG);
    draw_header("HEX / SHA-256");
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_BG);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);
    {
        char fc[20];
        snprintf(fc, sizeof fc, "%d/%d · %uB", hex_n ? (hex_idx + 1) : 0, hex_n, hex_file_size);
        int rx = text_mid_right(&font_g7, 228, HDR_H, BAR_H - 1, fc, C_MUTED);
        text_mid(&font_g7, 12, HDR_H, BAR_H - 1,
                 hex_n > 0 ? hex_labels[hex_idx] : "NO FILES", C_CYAN, rx - 18);
    }

    /* 6 rows x 8 bytes = 48 bytes hex/ASCII window (y = 62..196) */
    int bx = 12, by = 62, bw = 216, bh = 132;
    gfx_rect(bx, by, bw, bh, C_WELL);
    if (hex_n == 0) {
        text_mid_center(&font_g9, bx, bw, by + 54, 18, "No card files found", C_MUTED);
    } else {
        for (int row = 0; row < 6; row++) {
            size_t pos = (size_t)row * 8u;
            char line[64];
            if (pos < hex_buf_len) {
                size_t rem = hex_buf_len - pos;
                if (rem > 8u) rem = 8u;
                uint32_t off = hex_offset + (uint32_t)pos;
                char hp[28], ap[12];
                size_t hlen = 0;
                for (size_t k = 0; k < 8u; k++) {
                    if (k < rem) {
                        uint8_t b = hex_buf[pos + k];
                        hlen += (size_t)snprintf(hp + hlen, sizeof hp - hlen, "%02X ", (unsigned)b);
                        ap[k] = (b >= 0x20 && b <= 0x7E) ? (char)b : '.';
                    } else {
                        hlen += (size_t)snprintf(hp + hlen, sizeof hp - hlen, "   ");
                        ap[k] = ' ';
                    }
                }
                ap[8] = '\0';
                snprintf(line, sizeof line, "%04X %s%s", (unsigned)(off & 0xFFFFu), hp, ap);
            } else {
                snprintf(line, sizeof line, "---- -- -- -- -- -- -- -- --");
            }
            text_mid(&font_g7, bx + 6, by + 6 + row * 20, 18, line,
                     pos < hex_buf_len ? C_FG : C_DIM, bw - 12);
        }
    }

    /* FIPS 180-4 SHA-256 Digest Card (y = 202..282) */
    int sx = 12, sy = 202, sw = 216, sh = 78;
    gfx_rect(sx, sy, sw, sh, C_WELL);
    ui_outline(sx, sy, sw, sh, C_BORDER);
    text_mid(&font_g7, sx + 8, sy + 6, 14, "SHA-256 DIGEST (FIPS 180-4)", C_MUTED, sw - 16);
    if (hex_sha256[0]) {
        char h1[33], h2[33];
        memcpy(h1, hex_sha256, 32); h1[32] = '\0';
        memcpy(h2, hex_sha256 + 32, 32); h2[32] = '\0';
        text_mid(&font_g7, sx + 8, sy + 26, 16, h1, C_CYAN, sw - 16);
        text_mid(&font_g7, sx + 8, sy + 44, 16, h2, C_CYAN, sw - 16);
        {
            char off_s[36];
            snprintf(off_s, sizeof off_s, "OFFSET 0x%06X · PREV/NEXT FILE", hex_offset);
            text_mid(&font_g7, sx + 8, sy + 62, 12, off_s, C_DIM, sw - 16);
        }
    }

    draw_help("PLAY: PAGE / VERIFY");
}

static void draw_cue(void)
{
    gfx_clear(C_BG);
    draw_header("CUE ALBUM");
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_BG);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);
    {
        char tc[20];
        snprintf(tc, sizeof tc, "%d TRACKS", active_cue.ntracks);
        int rx = text_mid_right(&font_g7, 228, HDR_H, BAR_H - 1, tc, C_MUTED);
        text_mid(&font_g7, 12, HDR_H, BAR_H - 1,
                 active_cue.title[0] ? active_cue.title : active_cue.file, C_CYAN, rx - 24);
    }
    int vis = rows();
    for (int k = 0; k < vis && cue_top + k < active_cue.ntracks; k++) {
        int i = cue_top + k;
        const cue_track_t *tr = &active_cue.tracks[i];
        int y = LIST_Y + k * ROW_H;
        int sel = (i == cue_cursor);
        char line1[64], tstamp[16];
        snprintf(line1, sizeof line1, "%02d. %s", tr->number, tr->title);
        unsigned secs = (unsigned)(tr->start_ms / 1000ULL);
        snprintf(tstamp, sizeof tstamp, "%02u:%02u", secs / 60u, secs % 60u);
        draw_row2(y, sel, line1, tr->performer[0] ? tr->performer : active_cue.file,
                  sel ? C_SOFT : C_DIM, tstamp, sel ? C_CYAN : C_DIM);
    }
    draw_scroll(LIST_Y, vis * ROW_H, cue_top, vis, active_cue.ntracks);
    if (mini_on())
        draw_mini();
    draw_help("PLAY: START");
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

static void draw_netdiag(void)
{
    gfx_clear(C_BG);
    draw_header("NET DIAG");
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_BG);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);

    static const char *const tabs[3] = { "IF/RT", "ARP", "PROBE" };
    int tx = 12;
    for (int i = 0; i < 3; i++) {
        int tw = (i == 1) ? 38 : 48;
        int sel = (net_view == i);
        if (sel) {
            gfx_rect(tx, HDR_H + 3, tw, BAR_H - 7, C_FG);
        }
        text_mid_center(&font_g7, tx, tw, HDR_H + 2, BAR_H - 5, tabs[i], sel ? C_INK_DARK : C_MUTED);
        tx += tw + 5;
    }
    text_mid_right(&font_g7, 228, HDR_H, BAR_H - 1,
                   net_snap.primary_ip[0] ? net_snap.primary_ip : "NO LINK",
                   net_snap.primary_ip[0] ? C_CYAN : C_DIM);

    int y = LIST_Y + 6;
    if (net_view == 0) {
        /* Summary card: Primary Interface + Default Gateway */
        gfx_rect(12, y, 216, 44, C_WELL);
        ui_outline(12, y, 216, 44, C_BLUE);
        gfx_rect(12, y, 4, 44, C_CYAN);
        char line1[64], line2[64];
        snprintf(line1, sizeof line1, "%s  %s",
                 net_snap.primary_iface[0] ? net_snap.primary_iface : "none",
                 net_snap.primary_ip[0] ? net_snap.primary_ip : "0.0.0.0");
        snprintf(line2, sizeof line2, "GW %s · %d IF · %d RT",
                 net_snap.default_gw[0] ? net_snap.default_gw : "--",
                 net_snap.n_ifaces, net_snap.n_routes);
        text_mid_bold(&font_g11, 20, y + 4, 18, line1, C_FG, 204);
        text_mid(&font_g7, 20, y + 24, 16, line2, C_MUTED, 204);
        y += 52;

        text_mid(&font_g7, 12, y, 14, "INTERFACES", C_DIM, 110);
        y += 16;
        int max_if = net_snap.n_ifaces < 3 ? net_snap.n_ifaces : 3;
        for (int i = 0; i < max_if; i++) {
            const v1_net_iface_t *inf = &net_snap.ifaces[i];
            gfx_rect(12, y, 216, 22, C_WELL);
            gfx_rect(12, y + 21, 216, 1, C_HAIR);
            text_mid_bold(&font_g9, 16, y, 21, inf->name, C_SOFT, 62);
            text_mid(&font_g9, 78, y, 21, inf->ip, C_CYAN, 110);
            text_mid_right(&font_g7, 224, y, 21, inf->up ? "UP" : "DN",
                           inf->up ? C_FG : C_DIM);
            y += 24;
        }
        y += 4;
        text_mid(&font_g7, 12, y, 14, "ROUTES (/proc/net/route)", C_DIM, 210);
        y += 16;
        int max_rt = net_snap.n_routes < 3 ? net_snap.n_routes : 3;
        if (max_rt == 0) {
            text_mid(&font_g9, 12, y, 20, "No active IPv4 routes", C_MUTED, 212);
        } else {
            for (int i = 0; i < max_rt && y + 20 <= SCREEN_H - 30; i++) {
                const v1_net_route_t *r = &net_snap.routes[i];
                char rbuf[48];
                if (r->is_default)
                    snprintf(rbuf, sizeof rbuf, "DEF -> %s", r->gateway);
                else
                    snprintf(rbuf, sizeof rbuf, "%s via %s", r->dest, r->iface);
                text_mid(&font_g7, 12, y, 18, rbuf, r->is_default ? C_FG : C_MUTED, 168);
                text_mid_right(&font_g7, 228, y, 18, r->iface, C_MUTED);
                y += 19;
            }
        }
    } else if (net_view == 1) {
        char hdr[40];
        snprintf(hdr, sizeof hdr, "ARP CACHE (%d NEIGHBORS)", net_snap.n_arp);
        text_mid(&font_g7, 12, y, 14, hdr, C_DIM, 216);
        y += 18;
        if (net_snap.n_arp == 0) {
            gfx_rect(12, y + 18, 216, 56, C_WELL);
            text_mid_center(&font_g9, 10, 220, y + 26, 20, "ARP table empty", C_SOFT);
            text_mid_center(&font_g7, 10, 220, y + 48, 16, "Run Ping or TCP probe first", C_DIM);
        } else {
            int max_arp = net_snap.n_arp < 5 ? net_snap.n_arp : 5;
            for (int i = 0; i < max_arp; i++) {
                const v1_net_arp_t *a = &net_snap.arp[i];
                gfx_rect(12, y, 216, 38, C_WELL);
                text_mid_bold(&font_g9, 16, y + 3, 16, a->ip, C_FG, 144);
                text_mid_right(&font_g7, 224, y + 3, 16, a->state,
                               strcmp(a->state, "REACH") == 0 ? C_FG : C_MUTED);
                char sub[48];
                snprintf(sub, sizeof sub, "%s · %s", a->mac, a->iface);
                text_mid(&font_g7, 16, y + 20, 15, sub, C_CYAN, 206);
                y += 42;
            }
        }
    } else {
        /* Ping & TCP Port Check Screen */
        const char *tgt = net_active_target();
        uint16_t port = net_preset_ports[net_port_idx];
        gfx_rect(12, y, 216, 54, C_WELL);
        ui_outline(12, y, 216, 54, C_BLUE);
        gfx_rect(12, y, 4, 54, C_BLUE);
        text_mid(&font_g7, 20, y + 5, 14, "TARGET HOST (VOL+ CYCLES)", C_DIM, 200);
        char tp[48];
        snprintf(tp, sizeof tp, "%s : %u", tgt, (unsigned)port);
        text_mid_bold(&font_g11, 20, y + 22, 24, tp, C_FG, 204);
        y += 62;

        const v1_net_probe_t *pr = &net_snap.last_probe;
        gfx_rect(12, y, 216, 96, C_WELL);
        ui_outline(12, y, 216, 96, pr->reachable ? C_GOLD : C_BORDER);
        if (pr->status == V1_PROBE_IDLE) {
            text_mid_center(&font_g11, 10, 220, y + 22, 22, "READY TO PROBE", C_SOFT);
            text_mid_center(&font_g7, 10, 220, y + 50, 16, "PLAY: RUN TCP REACHABILITY", C_MUTED);
            text_mid_center(&font_g7, 10, 220, y + 68, 16, "VOL-: CYCLE PORT (22..8080)", C_DIM);
        } else {
            char st_lbl[40];
            snprintf(st_lbl, sizeof st_lbl, "%s · %s",
                     pr->method[0] ? pr->method : "TCP",
                     v1_netdiag_probe_status_name(pr->status));
            text_mid(&font_g7, 18, y + 8, 15, st_lbl, pr->reachable ? C_GOLD : C_WARN, 200);
            char rtt_s[32];
            if (pr->rtt_us > 0)
                snprintf(rtt_s, sizeof rtt_s, "%.1f ms", (double)pr->rtt_us / 1000.0);
            else
                snprintf(rtt_s, sizeof rtt_s, "-- ms");
            text_mid_bold(&font_g11b, 18, y + 28, 28, rtt_s, pr->reachable ? C_CYAN : C_MUTED, 200);
            char target_s[64];
            if (pr->is_ping)
                snprintf(target_s, sizeof target_s, "%s", pr->host);
            else
                snprintf(target_s, sizeof target_s, "%s:%u", pr->host, (unsigned)pr->port);
            text_mid(&font_g9, 18, y + 58, 16, target_s, C_SOFT, 204);
            text_mid(&font_g7, 18, y + 76, 15, pr->detail, C_MUTED, 204);
        }
    }

    draw_help2(net_view == 2
                  ? "PLAY: PROBE · VOL: TGT/PORT" : "NEXT: TAB · VOL: EXPORT", C_MUTED, net_exported ? "SAVED" : "BACK", net_exported ? C_GOLD : C_CYAN);
}

/* One memory-style card: label, value, and a fill bar when total > 0. */
static void sys_row(int y, const char *label, const char *value,
                    unsigned long long used, unsigned long long total)
{
    gfx_rect(12, y, 216, 36, C_WELL);
    text_mid(&font_g7, 16, y + 3, 14, label, C_DIM, 80);
    text_mid_right(&font_g7, 224, y + 3, 14, value, C_SOFT);
    if (total > 0) {
        unsigned long long w = used * 206ULL / total;
        if (w > 206ULL)
            w = 206ULL;
        gfx_rect(16, y + 25, 206, 5, C_HAIR);
        gfx_rect(16, y + 25, (int)w, 5, C_BLUE);
    }
}

static void draw_sysinfo(void)
{
    gfx_clear(C_BG);
    draw_header("SYSTEM");
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_BG);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);

    static const char *const tabs[SYS_VIEWS] = { "SYS", "MOUNTS", "PROCS", "POWER" };
    int tx = 12;
    for (int i = 0; i < SYS_VIEWS; i++) {
        int tw = (i == 1 || i == 3) ? 54 : 46;
        int sel = (sys_view == i);
        if (sel) {
            gfx_rect(tx, HDR_H + 3, tw, BAR_H - 7, C_FG);
        }
        text_mid_center(&font_g7, tx, tw, HDR_H + 2, BAR_H - 5, tabs[i], sel ? C_INK_DARK : C_MUTED);
        tx += tw + 4;
    }

    int y = LIST_Y + 6;
    char a[24], b[24], v[64];
    if (sys_view == 0) {
        /* Kernel and uptime card, then CPU, load, RAM and swap. */
        unsigned long long s = sys_info.uptime_s;
        char up[40];
        snprintf(up, sizeof up, "UP %llud %lluh %llum",
                 s / 86400ULL, (s % 86400ULL) / 3600ULL, (s % 3600ULL) / 60ULL);
        gfx_rect(12, y, 216, 44, C_WELL);
        ui_outline(12, y, 216, 44, C_BLUE);
        gfx_rect(12, y, 4, 44, C_CYAN);
        text_mid_bold(&font_g9, 20, y + 4, 18, sys_info.kernel[0] ? sys_info.kernel : "Kernel unknown",
                      C_FG, 204);
        text_mid(&font_g7, 20, y + 24, 16, up, C_MUTED, 204);
        y += 52;

        snprintf(v, sizeof v, "%d core%s", sys_info.ncpus, sys_info.ncpus == 1 ? "" : "s");
        sys_row(y, "CPU", v, 0, 0);
        y += 40;
        snprintf(v, sizeof v, "%u.%02u · %u.%02u · %u.%02u",
                 sys_info.load_x100[0] / 100, sys_info.load_x100[0] % 100,
                 sys_info.load_x100[1] / 100, sys_info.load_x100[1] % 100,
                 sys_info.load_x100[2] / 100, sys_info.load_x100[2] % 100);
        sys_row(y, "LOAD 1 · 5 · 15", v, 0, 0);
        y += 40;

        unsigned long long avail = sys_info.mem_avail_kb ? sys_info.mem_avail_kb : sys_info.mem_free_kb;
        unsigned long long used = sys_info.mem_total_kb > avail ? sys_info.mem_total_kb - avail : 0;
        v1_sys_format_kb(used, a, sizeof a);
        v1_sys_format_kb(sys_info.mem_total_kb, b, sizeof b);
        snprintf(v, sizeof v, "%s / %s", a, b);
        sys_row(y, "RAM", v, used, sys_info.mem_total_kb);
        y += 40;

        if (sys_info.swap_total_kb > 0) {
            unsigned long long sused = sys_info.swap_total_kb > sys_info.swap_free_kb
                                           ? sys_info.swap_total_kb - sys_info.swap_free_kb : 0;
            v1_sys_format_kb(sused, a, sizeof a);
            v1_sys_format_kb(sys_info.swap_total_kb, b, sizeof b);
            snprintf(v, sizeof v, "%s / %s", a, b);
            sys_row(y, "SWAP", v, sused, sys_info.swap_total_kb);
        } else {
            sys_row(y, "SWAP", "none", 0, 0);
        }
    } else if (sys_view == 1) {
        char hdr[40];
        int n = sys_info.n_mounts;
        snprintf(hdr, sizeof hdr, "MOUNTED FILESYSTEMS (%d)", n);
        text_mid(&font_g7, 12, y, 14, hdr, C_DIM, 216);
        y += 18;
        if (n == 0) {
            text_mid_center(&font_g9, 10, 220, y + 20, 20, "No mounts found", C_SOFT);
        }
        for (int i = sys_top; i < n && i < sys_top + SYS_LIST_ROWS; i++) {
            const v1_sys_mount_t *m = &sys_info.mounts[i];
            gfx_rect(12, y, 216, 26, C_WELL);
            text_mid_bold(&font_g9, 16, y + 1, 14, m->mount, C_FG, 150);
            text_mid_right(&font_g7, 224, y + 1, 12, m->readonly ? "RO" : m->fstype,
                           m->readonly ? C_FG : C_MUTED);
            unsigned long long used = m->total_kb > m->free_kb ? m->total_kb - m->free_kb : 0;
            v1_sys_format_kb(m->free_kb, a, sizeof a);
            v1_sys_format_kb(m->total_kb, b, sizeof b);
            snprintf(v, sizeof v, "%s free of %s", a, b);
            text_mid(&font_g7, 16, y + 12, 12, v, C_CYAN, 206);
            if (m->total_kb > 0) {
                unsigned long long w = used * 206ULL / m->total_kb;
                gfx_rect(10, y + 24, (int)w, 2, C_BLUE);
            }
            y += 28;
        }
    } else if (sys_view == 3) {
        char hdr[40];
        int n = sys_info.n_supplies;
        snprintf(hdr, sizeof hdr, "POWER SUPPLIES (%d)", n);
        text_mid(&font_g7, 12, y, 14, hdr, C_DIM, 216);
        y += 18;
        if (n == 0) {
            text_mid_center(&font_g9, 10, 220, y + 20, 20, "No power data", C_SOFT);
        }
        for (int i = sys_top; i < n && i < sys_top + SYS_POWER_ROWS; i++) {
            const v1_sys_supply_t *sp = &sys_info.supplies[i];
            char st[48], ms[64];
            v1_sys_supply_lines(sp, st, sizeof st, ms, sizeof ms);
            gfx_rect(12, y, 216, 56, C_WELL);
            gfx_rect(12, y, 4, 56, C_CYAN);
            text_mid_bold(&font_g9, 20, y + 2, 16, sp->name, C_FG, 130);
            text_mid_right(&font_g7, 224, y + 3, 12, sp->type[0] ? sp->type : "?", C_MUTED);
            text_mid(&font_g7, 20, y + 20, 14, st, C_MUTED, 204);
            text_mid(&font_g7, 20, y + 36, 14, ms, C_CYAN, 204);
            y += 60;
        }
    } else {
        char hdr[48];
        snprintf(hdr, sizeof hdr, "BUSIEST PROCESSES (%d OF %d)", sys_info.n_procs, sys_info.n_procs_total);
        text_mid(&font_g7, 12, y, 14, hdr, C_DIM, 216);
        y += 18;
        if (sys_info.n_procs == 0) {
            text_mid_center(&font_g9, 10, 220, y + 20, 20, "No process data", C_SOFT);
        }
        for (int i = sys_top; i < sys_info.n_procs && i < sys_top + SYS_LIST_ROWS; i++) {
            const v1_sys_proc_t *pr = &sys_info.procs[i];
            gfx_rect(12, y, 216, 26, C_WELL);
            text_mid_bold(&font_g9, 16, y + 1, 14, pr->name, C_FG, 150);
            v1_sys_format_kb(pr->rss_kb, a, sizeof a);
            text_mid_right(&font_g7, 224, y + 1, 12, a, pr->rss_kb ? C_FG : C_DIM);
            snprintf(v, sizeof v, "PID %d · %c", pr->pid, pr->state ? pr->state : '?');
            text_mid(&font_g7, 16, y + 12, 12, v, C_MUTED, 206);
            y += 28;
        }
    }

    draw_help(sys_view == 0 ? "PLAY: REFRESH · NEXT: TAB" : "VOL: SCROLL · PLAY: REFRESH");
}

static void draw_storage(void)
{
    gfx_clear(C_BG);
    draw_header("STORAGE");
    char cnt[24] = "";
    if (stor_n)
        snprintf(cnt, sizeof cnt, "%d / %d", stor_sel + 1, stor_n);
    draw_info("FILES ON THE CARD", C_DIM, cnt, C_MUTED);

    int y = LIST_Y + 6;
    char a[24], b[24], v[64];
    if (stor_total_kb > 0) {
        unsigned long long used = stor_total_kb > stor_free_kb ? stor_total_kb - stor_free_kb : 0;
        v1_sys_format_kb(stor_free_kb, a, sizeof a);
        v1_sys_format_kb(stor_total_kb, b, sizeof b);
        snprintf(v, sizeof v, "%s free of %s", a, b);
        sys_row(y, "DISK", v, used, stor_total_kb);
    } else {
        sys_row(y, "DISK", "unknown", 0, 0);
    }
    y += 40;
    text_mid(&font_g7, 12, y, 14, stor_path, C_DIM, 216);
    y += 18;
    int y0 = y;
    if (stor_err) {
        text_mid_center(&font_g9, 10, 220, y + 20, 20, "Cannot read this folder", C_SOFT);
    } else if (stor_n == 0) {
        text_mid_center(&font_g9, 10, 220, y + 20, 20, "Empty folder", C_SOFT);
    }
    for (int i = stor_top; i < stor_n && i < stor_top + STOR_ROWS; i++) {
        const v1_sys_entry_t *e = &stor_ents[i];
        if (e->is_dir)
            snprintf(a, sizeof a, "Folder ›");
        else
            v1_sys_format_kb(e->size_kb, a, sizeof a);
        draw_row1(y, i == stor_sel, e->name, a, 1);
        y += ROW1_H;
    }
    draw_scroll(y0, STOR_ROWS * ROW1_H, stor_top, STOR_ROWS, stor_n);

    draw_help("VOL: MOVE · PLAY: OPEN");
}

static void draw_iso(void)
{
    gfx_clear(C_BG);
    draw_header("RESCUE ISO");
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_BG);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);

    int mounted = (usb_iso_active && (usb_state == USB_ON || usb_state == USB_STARTING));
    char cnt[32];
    snprintf(cnt, sizeof cnt, "%d image%s", iso_n, iso_n == 1 ? "" : "s");
    text_mid(&font_g7, 12, HDR_H, BAR_H - 1, "/card/iso · ro=1 LOCKED", mounted ? C_GOLD : C_CYAN, 158);
    text_mid_right(&font_g7, 228, HDR_H, BAR_H - 1, cnt, C_MUTED);

    int y = LIST_Y + 6;
    /* Active LUN banner */
    gfx_rect(12, y, 216, 44, mounted ? C_GOLD_WELL : C_WELL);
    ui_outline(12, y, 216, 44, mounted ? C_GOLD : C_BORDER);
    gfx_rect(12, y, 4, 44, mounted ? C_GOLD : C_BLUE);
    if (mounted) {
        char msub[48];
        snprintf(msub, sizeof msub, "LUN.0 ACTIVE · %s · ro=1",
                 usb_iso_cdrom ? "CDROM" : "DISK");
        text_mid(&font_g7, 20, y + 5, 14, msub, C_GOLD, 202);
        text_mid_bold(&font_g9, 20, y + 22, 18, usb_iso_name, C_FG, 202);
    } else {
        text_mid(&font_g7, 20, y + 5, 14, "CONFIGFS MASS_STORAGE LUN.0", C_DIM, 202);
        text_mid(&font_g9, 20, y + 22, 18, "Standby · Read-only boot mount", C_SOFT, 202);
    }
    y += 52;

    if (iso_n == 0) {
        gfx_rect(12, y + 10, 216, 68, C_WELL);
        text_mid_center(&font_g9, 10, 220, y + 22, 20, "No .iso / .img found", C_SOFT);
        text_mid_center(&font_g7, 10, 220, y + 46, 16, "Copy images into /card/iso/", C_DIM);
    } else {
        int vis = ISO_ROWS;
        for (int k = 0; k < vis && iso_top + k < iso_n; k++) {
            int i = iso_top + k;
            const v1_iso_entry_t *e = &iso_entries[i];
            int sel = (i == iso_idx);
            int is_live = (mounted && strcmp(e->name, usb_iso_name) == 0);
            char sz[24], sub[64];
            fmt_iso_size(e->size_bytes, sz, sizeof sz);
            snprintf(sub, sizeof sub, "%s · read-only · %s", sz, e->is_iso ? "CD-ROM" : "disk");
            draw_row2(y + k * ROW_H, sel, e->name, sub, sel ? C_SOFT : C_DIM,
                      is_live ? "LIVE RO" : (e->is_iso ? "CDROM" : "IMG RO"),
                      is_live ? C_GOLD : sel ? C_CYAN : C_DIM);
        }
        draw_scroll(y, vis * ROW_H, iso_top, vis, iso_n);
    }

    draw_help2(mounted
                  ? "PLAY: EJECT RESCUE ISO" : "PLAY: MOUNT RO · VOL+: SCAN", mounted ? C_GOLD : C_MUTED, "BACK", C_FG);
}

static void draw_serial(void)
{
    serial_ensure_init();
    gfx_clear(C_BG);
    draw_header("USB SERIAL");
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_BG);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);

    char binfo[32], st_tag[20];
    snprintf(binfo, sizeof binfo, "%s · %d 8N1", ser_con.port, ser_con.baud);
    snprintf(st_tag, sizeof st_tag, "%s · TX %d",
             ser_con.frozen ? "HOLD" : "LIVE", ser_con.beacons_sent);
    text_mid(&font_g7, 12, HDR_H, BAR_H - 1, binfo, C_CYAN, 150);
    text_mid_right(&font_g7, 228, HDR_H, BAR_H - 1, st_tag, ser_con.frozen ? C_GOLD : C_MUTED);

    /* Crisp dark UART terminal viewport */
    int tx = 8, ty = LIST_Y + 6, tw = 224, th = 224;
    gfx_rect(tx, ty, tw, th, C_WELL);
    ui_outline(tx, ty, tw, th, ser_con.frozen ? C_GOLD : C_BORDER);
    gfx_rect(tx, ty, 32, 2, C_BLUE);
    gfx_rect(tx + 32, ty, 10, 2, C_CYAN);

    int vis = 12;
    int end = ser_con.count - ser_con.scroll;
    if (end < 0) end = 0;
    int start = end - vis;
    if (start < 0) start = 0;

    if (ser_con.count == 0) {
        text_mid_center(&font_g9, tx, tw, ty + 88, 18, "Awaiting UART RX...", C_SOFT);
        text_mid_center(&font_g7, tx, tw, ty + 110, 14, "Press PLAY for status beacon", C_DIM);
    } else {
        for (int row = 0; row < vis && start + row < end; row++) {
            const char *ln = v1_serial_get_line(&ser_con, start + row);
            if (!ln) continue;
            uint32_t col = C_SOFT;
            if (strncmp(ln, "[TX]", 4) == 0) col = C_GOLD;
            else if (strstr(ln, "WARN") || strstr(ln, "ERR")) col = C_WARN;
            else if (strstr(ln, "V1:") || strstr(ln, "eth0") || strstr(ln, "tty")) col = C_CYAN;
            text_mid(&font_g7, tx + 7, ty + 8 + row * 17, 16, ln, col, tw - 14);
        }
    }

    draw_help("PLAY: BEACON · VOL+: BAUD");
}

static void draw_btdac(void)
{
    bt_ensure_init();
    const btdac_t *b = &bt_dac;
    gfx_clear(C_BG);
    draw_header("BLUETOOTH DAC");
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_BG);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);
    int live = b->state == BTD_READY;
    text_mid(&font_g7, 12, HDR_H, BAR_H - 1, "A2DP SINK · CS43131", live ? C_SOFT : C_MUTED, 150);
    text_mid_right(&font_g7, 228, HDR_H, BAR_H - 1, btdac_state_text(b),
                   b->connected ? C_GOLD : C_MUTED);

    int x = 12, w = 216, y = LIST_Y + 14;
    gfx_rect(x, y, w, 120, C_WELL);
    ui_outline(x, y, w, 120, b->connected ? C_GOLD : C_BORDER);
    if (b->connected) {
        char line[48];
        text_mid_center(&font_g9, x, w, y + 14, 20, b->name[0] ? b->name : b->mac, C_FG);
        snprintf(line, sizeof line, "%s%s%u.%u kHz", b->codec, b->codec[0] ? " · " : "",
                 b->rate / 1000, (b->rate % 1000) / 100);
        if (!b->rate)
            snprintf(line, sizeof line, "%s", b->codec[0] ? b->codec : "Playing");
        text_mid_center(&font_g9, x, w, y + 44, 20, line, C_CYAN);
        text_mid_center(&font_g7, x, w, y + 78, 14, b->mac, C_DIM);
        text_mid_center(&font_g7, x, w, y + 96, 14, "Volume on the phone", C_MUTED);
    } else if (live) {
        text_mid_center(&font_g9, x, w, y + 16, 20, "Pick \"TempoTec V1\"", C_FG);
        text_mid_center(&font_g9, x, w, y + 40, 20, "on your phone", C_FG);
        text_mid_center(&font_g7, x, w, y + 74, 14, "Pairing is open: it accepts", C_SOFT);
        text_mid_center(&font_g7, x, w, y + 90, 14, "and trusts any phone", C_SOFT);
        if (b->paired) {
            char pc[32];
            snprintf(pc, sizeof pc, "%d paired", b->paired);
            text_mid_center(&font_g7, x, w, y + 104, 14, pc, C_GOLD);
        }
    } else if (b->state == BTD_FAILED) {
        text_mid_center(&font_g9, x, w, y + 24, 20, "Could not start", C_WARN);
        text_mid(&font_g7, x + 8, y + 56, 14, b->msg, C_SOFT, w - 16);
    } else if (b->state == BTD_OFF) {
        text_mid_center(&font_g9, x, w, y + 30, 20, "Phone → V1 DAC", C_FG);
        text_mid_center(&font_g7, x, w, y + 62, 14, "PLAY stops the player", C_SOFT);
        text_mid_center(&font_g7, x, w, y + 78, 14, "and opens pairing", C_SOFT);
    } else {
        text_mid_center(&font_g9, x, w, y + 50, 20, btdac_state_text(b), C_SOFT);
    }

    draw_help(b->state == BTD_OFF || b->state == BTD_FAILED ? "PLAY: START" : "PLAY: STOP");
}

static void draw_battery(void)
{
    const battlog_t *b = &batt_log;
    char v[48], t[24];
    gfx_clear(C_BG);
    draw_header("BATTERY");

    /* How much, and how long that lasts */
    if (batt_pct >= 0)
        snprintf(v, sizeof v, "%d%%", batt_pct);
    else
        snprintf(v, sizeof v, "--");
    gfx_text_scaled(&font_g11b, 12, 68, v, batt_pct <= 15 ? C_GOLD : C_FG, 2);
    int left = battlog_left_min(b);
    if (batt_charging) {
        snprintf(v, sizeof v, batt_pct >= 100 ? "Full" : "Charging");
    } else if (left >= 0) {
        battlog_time(left >= 120 ? (left + 30) / 60 * 60 : left / 10 * 10, t, sizeof t);
        snprintf(v, sizeof v, "About %s left", t);
    } else {
        snprintf(v, sizeof v, batt_pct < 0 ? "No reading" : "Learning your use");
    }
    text_mid_right(&font_g11, 228, 42, 18, v, left >= 0 ? C_CYAN : C_SOFT);
    if (b->seen) {
        battlog_time(b->use_s / 60, t, sizeof t);
        snprintf(v, sizeof v, b->live ? "%s on battery" : "Last run %s", t);
        text_mid_right(&font_g7, 228, 60, 14, v, C_MUTED);
    }

    /* The fall since the cable came out */
    int gx = 12, gy = 80, gw = 216, gh = 62;
    gfx_rect(gx, gy, gw, gh, C_WELL);
    for (int q = 1; q < 4; q++)
        gfx_rect(gx, gy + gh * q / 4, gw, 1, C_GRID);
    ui_outline(gx, gy, gw, gh, C_BORDER);
    if (b->n && b->use_s >= 60) {
        int iw = gw - 4, ih = gh - 4, i = 0;
        for (int x = 0; x < iw; x++) {
            long at = (long)((long long)b->use_s * x / (iw - 1));
            while (i + 1 < b->n && b->t[i + 1] <= at)
                i++;
            int h = ih * b->pct[i] / 100;
            gfx_rect(gx + 2 + x, gy + 2 + ih - h, 1, h, C_BLUE_DARK);
            gfx_rect(gx + 2 + x, gy + 2 + ih - h, 1, 2, b->live ? C_CYAN : C_MUTED);
        }
    } else {
        text_mid_center(&font_g7, gx, gw, gy, gh, "Draws itself on battery", C_MUTED);
    }

    /* What was on meanwhile */
    static const char *const what[] = {"PLAYING", "SCREEN", "WI-FI"};
    const long sec[] = {b->play_s, b->screen_s, b->wifi_s};
    for (int i = 0; i < 3; i++) {
        int x = gx + i * 74;
        text_mid(&font_g7, x, 147, 12, what[i], C_DIM, 68);
        battlog_time(sec[i] / 60, t, sizeof t);
        text_mid(&font_g7, x, 160, 12, b->seen ? t : "-", C_SOFT, 70);
    }
    gfx_rect(0, 177, SCREEN_W, 1, C_HAIR);

    static const char *const rows[N_BAT_ROWS] = {"Unused Wi-Fi", "Auto power off"};
    for (int i = 0; i < N_BAT_ROWS; i++) {
        if (i == BAT_WIFI)
            snprintf(v, sizeof v, opt_wifisave ? "Sleeps" : "Stays on");
        else
            snprintf(v, sizeof v, "%s", autooff_names[opt_autooff]);
        draw_row1(180 + i * ROW1_H, i == bat_cursor, rows[i], v, 1);
    }

    draw_help("PLAY: CHANGE");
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
    draw_header("BT HEADPHONES");
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_BG);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);
    int rx = text_mid_right(&font_g7, 228, HDR_H, BAR_H - 1, bthp_state_text(&hp),
                            hp.state == HP_ON ? C_GOLD : C_MUTED);
    char cnt[24];
    snprintf(cnt, sizeof cnt, "%d FOUND", n);
    text_mid(&font_g7, 12, HDR_H, BAR_H - 1, cnt, C_SOFT, rx - 20);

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

    int x = 12, w = 216, y = 228;
    gfx_rect(x, y, w, 60, C_WELL);
    ui_outline(x, y, w, 60, hp.state == HP_ON ? C_GOLD : C_BORDER);
    if (hp.state == HP_ON) {
        char line[48];
        snprintf(line, sizeof line, "%s%s%u.%u kHz · %u bit", hp.codec, hp.codec[0] ? " · " : "",
                 hp.rate / 1000, hp.rate % 1000 / 100, hp.bits);
        text_mid_center(&font_g9, x + 8, w - 16, y + 8, 20, hp_name(hp.mac), C_FG);
        text_mid_center(&font_g7, x, w, y + 34, 14, line, C_CYAN);
    } else if (hp.msg[0]) {
        text_mid_center(&font_g9, x, w, y + 8, 20, hp.msg, C_GOLD);
        text_mid_center(&font_g7, x, w, y + 34, 14,
                        hp.state == HP_OFF ? "Search tries again" : "Turn them on, then PLAY", C_SOFT);
    } else {
        text_mid_center(&font_g9, x, w, y + 8, 20, n ? "Pick your headphones" : "New headphones?", C_FG);
        text_mid_center(&font_g7, x, w, y + 34, 14,
                        n ? "The music stops if they go" : "Put them in pairing mode", C_SOFT);
    }

    const char *hint = "PLAY: SELECT";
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
    draw_header("DUCKY SCRIPT");
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_BG);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);
    {
        char fc[20];
        snprintf(fc, sizeof fc, "%d/%d", duck_n ? (duck_idx + 1) : 0, duck_n);
        int rx = text_mid_right(&font_g7, 228, HDR_H, BAR_H - 1, fc, C_MUTED);
        text_mid(&font_g7, 12, HDR_H, BAR_H - 1,
                 duck_n > 0 ? duck_labels[duck_idx] : "NO SCRIPTS", C_CYAN, rx - 18);
    }

    int x = 12, w = 216, y = LIST_Y + 14;
    gfx_rect(x, y, w, 150, C_WELL);
    if (duck_n == 0) {
        text_mid_center(&font_g9, x, w, y + 48, 20, "No scripts found", C_FG);
        text_mid_center(&font_g7, x, w, y + 76, 14, "Put .txt files in", C_SOFT);
        text_mid_center(&font_g7, x, w, y + 92, 14, "/ducky-examples on the card", C_SOFT);
    } else {
        if (duck_sum_ok) {
            char l1[48], l2[48];
            snprintf(l1, sizeof l1, "%u lines · %u chords", duck_sum.commands, duck_sum.chords);
            snprintf(l2, sizeof l2, "~%u.%us", duck_sum.total_ms / 1000, (duck_sum.total_ms % 1000) / 100);
            text_mid_center(&font_g9, x, w, y + 16, 20, "Ready to run", C_FG);
            text_mid_center(&font_g7, x, w, y + 44, 14, l1, C_SOFT);
            text_mid_center(&font_g7, x, w, y + 60, 14, l2, C_SOFT);
        } else {
            char le[48];
            snprintf(le, sizeof le, "Line %d: %s", duck_sum.status.line, duck_sum.status.msg);
            text_mid_center(&font_g9, x, w, y + 16, 20, "Script error", C_WARN);
            text_mid(&font_g7, x + 8, y + 44, 14, le, C_SOFT, w - 16);
        }
        if (running_now) {
            text_mid_center(&font_g9, x, w, y + 100, 20, "Running…", C_GOLD);
        } else if (rc == 0) {
            text_mid_center(&font_g9, x, w, y + 100, 20, "Last run: done", C_SOFT);
        } else if (rc == -1) {
            text_mid_center(&font_g9, x, w, y + 100, 20, "Last run: error", C_WARN);
        } else if (rc > 0) {
            text_mid_center(&font_g9, x, w, y + 100, 20, "Last run: stopped", C_SOFT);
        }
        text_mid_center(&font_g7, x, w, y + 122, 14, "Only types into the", C_MUTED);
        text_mid_center(&font_g7, x, w, y + 134, 14, "window already focused", C_MUTED);
    }

    draw_help2(running_now
                  ? "PLAY: STOP" : "PREV/NEXT: PICK · PLAY: RUN", C_MUTED, running_now ? "BACK: STOP" : "BACK", C_FG);
}

static void draw_smart(void)
{
    gfx_clear(C_BG);
    draw_header(smart_kind == SMART_RECENT_ADDED ? "RECENTLY ADDED"
                : smart_kind == SMART_UNPLAYED   ? "UNPLAYED"
                                                 : "TOP 25");
    char inf[32], cnt[32] = "";
    snprintf(inf, sizeof inf, "%d TRACK%s", smart_n, smart_n == 1 ? "" : "S");
    if (smart_n)
        snprintf(cnt, sizeof cnt, "%d / %d", smart_cursor + 1, smart_n);
    draw_info(inf, C_DIM, cnt, C_MUTED);

    const idx_t *idx = index_get();
    if (smart_n == 0 || !idx) {
        gfx_rect(12, LIST_Y + 24, 216, 72, C_WELL);
        text_mid_center(&font_g9, 12, 216, LIST_Y + 38, 18, "No matching tracks yet", C_SOFT);
        text_mid_center(&font_g7, 12, 216, LIST_Y + 62, 14, "VOL+ cycles Smart Playlists", C_DIM);
    } else {
        int vis = 5;
        for (int k = 0; k < vis && smart_top + k < smart_n; k++) {
            int i = smart_top + k;
            int tid = smart_ids[i];
            if (tid < 0 || tid >= idx->n) continue;
            const idx_track_t *t = &idx->t[tid];
            int sel = (i == smart_cursor);
            int y = LIST_Y + k * ROW_H;

            int pc = t->path ? ui_plays_of(t->path) : 0;
            char badge[20];
            if (smart_kind == SMART_UNPLAYED)
                snprintf(badge, sizeof badge, "NEW");
            else if (pc > 0)
                snprintf(badge, sizeof badge, "%dx", pc);
            else
                snprintf(badge, sizeof badge, "#%d", i + 1);

            draw_row2(y, sel, t->title ? t->title : "Track", t->artist ? t->artist : "",
                      sel ? C_SOFT : C_DIM, badge, sel ? C_CYAN : C_DIM);
        }
        draw_scroll(LIST_Y, vis * ROW_H, smart_top, vis, smart_n);
    }

    draw_help("PLAY: START · VOL+: SWITCH");
}

static void draw_usb(void)
{
    gfx_clear(C_BG);
    draw_header(usb_iso_active ? "RESCUE ISO" : "USB STORAGE");
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_BG);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);
    int y = LIST_Y + 42;
    ui_slant_bar((SCREEN_W - 56) / 2, y - 18, 44, 4, C_BLUE);
    ui_slant_bar((SCREEN_W - 56) / 2 + 46, y - 18, 10, 4, C_CYAN);
    text_mid_center(&font_g11b, 0, SCREEN_W, y, 20,
                    usb_state == USB_ON
                        ? (usb_iso_active ? "Rescue ISO mounted RO" : "The card is on the computer")
                        : "One moment", C_FG);
    text_mid_center(&font_g9, 0, SCREEN_W, y + 26, 16,
                    usb_iso_active && usb_iso_name[0] ? usb_iso_name : usb_msg, C_MUTED);
    {
        const char *mode_lbl = usb_iso_active
                                   ? (usb_iso_cdrom ? "RESCUE CDROM (ro=1) · 22e1:0101"
                                                    : "RESCUE IMG (ro=1) · 22e1:0101")
                                   : (usb_ro ? "READ-ONLY (ro=1) · 22e1:0101"
                                             : "READ/WRITE (ro=0) · 22e1:0101");
        int bw = 196, bx = (SCREEN_W - bw) / 2;
        gfx_rect(bx, y + 46, bw, 16, C_GOLD_WELL);
        ui_outline(bx, y + 46, bw, 16, usb_state == USB_ON ? C_GOLD : C_BORDER);
        text_mid_center(&font_g7, bx, bw, y + 46, 16, mode_lbl,
                        usb_state == USB_ON ? C_GOLD : C_MUTED);
    }
    if (usb_state == USB_ON) {
        text_mid_center(&font_g7, 0, SCREEN_W, y + 74, 14,
                        "THE PLAYER COMES BACK BY ITSELF", C_MUTED);
        text_mid_center(&font_g7, 0, SCREEN_W, y + 90, 14,
                        "BACK: END NOW (TWICE IF NOT EJECTED)", C_DIM);
        char io[48], line[64];
        io_text(io, sizeof io);
        snprintf(line, sizeof line, "CARD WRITES  %s", io);
        text_mid_center(&font_g9, 0, SCREEN_W, y + 116, 16, line, io_kbs ? C_CYAN : C_MUTED);
    }
    draw_help("");
}

/* The plug screen: what is on the other end of the cable, ADB, the card,
 * and the USB mode to pick. */
static void draw_plug(void)
{
    gfx_clear(C_BG);
    draw_header("USB CABLE");
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_BG);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);
    int pc = io_s.host == UP_HOST_CONFIGURED || io_s.adb_shells > 0;
    text_mid(&font_g7, 12, HDR_H, BAR_H - 1, usbplug_host_text(&io_s), pc ? C_CYAN : C_MUTED, 212);

    int tx = 12, ty = LIST_Y + 6, tw = 216, th = 92;
    gfx_rect(tx, ty, tw, th, C_WELL);
    ui_outline(tx, ty, tw, th, pc ? C_BLUE : C_BORDER);
    gfx_rect(tx, ty, 4, th, pc ? C_CYAN : C_BLUE);
    static const char *const labels[4] = {"POWER", "LINK", "ADB", "CARD"};
    char v[4][48];
    if (batt_pct >= 0)
        snprintf(v[0], sizeof v[0], "%d%% · %s", batt_pct,
                 batt_charging ? "Charging" : "Not charging");
    else
        snprintf(v[0], sizeof v[0], "%s", batt_charging ? "Charging" : "Not charging");
    if (io_s.udc_ok)
        snprintf(v[1], sizeof v[1], "%s", io_s.udc_state[0] ? io_s.udc_state : "(empty)");
    else
        snprintf(v[1], sizeof v[1], "no UDC state");
    if (!io_s.adbd_pid)
        snprintf(v[2], sizeof v[2], "adbd not running");
    else
        snprintf(v[2], sizeof v[2], "on · %s · %d shell%s",
                 io_s.gadget_bound == 1 ? "bound" : io_s.gadget_bound == 0 ? "unbound" : "UDC ?",
                 io_s.adb_shells, io_s.adb_shells == 1 ? "" : "s");
    io_text(v[3], sizeof v[3]);
    for (int i = 0; i < 4; i++) {
        int y = ty + 5 + i * 21;
        uint32_t vc = (i == 3 && io_kbs) ? C_CYAN : (i == 0 && batt_charging) ? C_GOLD : C_SOFT;
        text_mid(&font_g7, tx + 12, y, 20, labels[i], C_DIM, 44);
        text_mid(&font_g9, tx + 58, y, 20, v[i], vc, tw - 66);
    }

    char vals[N_PLUG_ROWS][24];
    snprintf(vals[PLUG_CHARGE], sizeof vals[0], "ADB stays");
    snprintf(vals[PLUG_STORAGE], sizeof vals[0], "%s",
             plug_confirm ? "Stops music?" : usb_ro ? "Read-only" : "Read/write");
    snprintf(vals[PLUG_DAC], sizeof vals[0], "%s", uac2.simulated ? "Simulated" : "UAC2");
    vals[PLUG_HOME][0] = '\0';
    int ry0 = ty + th + 6;
    for (int i = 0; i < N_PLUG_ROWS; i++) {
        draw_row1(ry0 + i * ROW1_H, i == plug_cursor, plug_labels[i], vals[i], 1);
    }

    draw_help2(plug_confirm
                  ? "PLAY AGAIN: STOP + EXPORT" : "MUSIC KEEPS PLAYING", plug_confirm ? C_GOLD : C_MUTED, "BACK", C_FG);
}

static void draw_usb_inspect(void)
{
    static const char *const tab_names[N_USBI_TABS] = {"ID", "CAPS", "IFACE", "NOTES"};
    static const char *const diag_tabs[N_USBI_TABS] = {"HOST", "SUM", "DATA", "NOTES"};
    static const char *const gadget_tabs[N_USBI_TABS] = {"LINK", "SUM", "UDC", "NOTES"};
    const usbi_profile_t *p = &usbi_mon.profile;
    const int is_diag = p->is_host_diag;
    const int is_gadget = p->is_gadget;
    const int is_text_iface = is_diag || is_gadget;
    const int has_diag_rows = is_diag && p->n_diag_rows > 0;
    gfx_clear(C_BG);
    draw_header(is_diag ? "LAPTOP DIAG" : (is_gadget ? "USB GADGET" : "USB INSPECTOR"));

    /* Subtitle bar with VID:PID, speed, USB version (or ADB/gadget summary) */
    gfx_rect(0, HDR_H, SCREEN_W, BAR_H, C_BG);
    gfx_rect(0, LIST_Y - 1, SCREEN_W, 1, C_HAIR);
    char sub[64];
    if (is_diag) {
        const char *lvl = "LEGACY";
        if (strcmp(p->diag_level, "passive") == 0)
            lvl = "PASS";
        else if (strcmp(p->diag_level, "standard") == 0)
            lvl = "STD";
        else if (strcmp(p->diag_level, "deep") == 0)
            lvl = "DEEP";
        snprintf(sub, sizeof sub, "ADB · %s%s · %s",
                 lvl,
                 p->diag_redacted ? " · RED" : "",
                 p->serial[0] ? p->serial : "?");
    } else if (is_gadget) {
        snprintf(sub, sizeof sub, "GADGET · %s · %s",
                 p->product[0] ? p->product : "?",
                 p->speed[0] ? p->speed : "?");
    } else {
        snprintf(sub, sizeof sub, "%04X:%04X · %s%s · USB %s",
                 (unsigned)p->vid, (unsigned)p->pid,
                 p->speed[0] ? p->speed : "?",
                 p->speed[0] ? "M" : "",
                 p->usb_version[0] ? p->usb_version : "?");
    }
    text_mid(&font_g7, 12, HDR_H, BAR_H - 1, sub, C_CYAN, 212);

    /* Tab strip */
    int tab_y = LIST_Y + 4, tab_w = 52, tab_h = 22;
    for (int i = 0; i < N_USBI_TABS; i++) {
        int tx = 12 + i * 55 - i / 3;
        int sel = (i == usbi_tab);
        gfx_rect(tx, tab_y, tab_w, tab_h, sel ? C_BLUE : C_WELL);
        ui_outline(tx, tab_y, tab_w, tab_h, sel ? C_CYAN : C_BORDER);
        text_mid_center(&font_g7, tx, tab_w, tab_y, tab_h,
                        is_diag ? diag_tabs[i] : (is_gadget ? gadget_tabs[i] : tab_names[i]),
                        sel ? C_ON_BLUE : C_MUTED);
    }

    int cx = 12, cy = tab_y + tab_h + 6, cw = 216, ch = 198;
    int warn_cnt = 0;
    for (int i = 0; i < p->n_notes; i++) {
        if (p->notes[i].severity == USBI_NOTE_WARN)
            warn_cnt++;
    }
    gfx_rect(cx, cy, cw, ch, C_WELL);
    ui_outline(cx, cy, cw, ch, warn_cnt ? C_GOLD : C_BORDER);
    gfx_rect(cx, cy, 4, ch, warn_cnt ? C_GOLD : C_CYAN);

    if (usbi_tab == USBI_TAB_ID) {
        static const char *const k_usb[6] = {"MFG", "PROD", "SER", "CLASS", "CFG", "POWER"};
        static const char *const k_diag[6] = {"HOST", "OS", "ARCH", "CPU", "BATT", "KERN"};
        static const char *const k_gadget[6] = {"UDC", "STATE", "FUNC", "SPEED", "BATT", "MAX"};
        const char *const *k = is_diag ? k_diag : (is_gadget ? k_gadget : k_usb);
        char v[6][48];
        if (is_text_iface) {
            snprintf(v[0], sizeof v[0], "%s", p->manufacturer[0] ? p->manufacturer : "?");
            snprintf(v[1], sizeof v[1], "%s", p->product[0] ? p->product : "?");
            snprintf(v[2], sizeof v[2], "%s", p->serial[0] ? p->serial : "?");
            snprintf(v[3], sizeof v[3], "%s", p->speed[0] ? p->speed : "?");
            snprintf(v[4], sizeof v[4], "%s", p->max_power[0] ? p->max_power : "?");
            snprintf(v[5], sizeof v[5], "%s", p->usb_version[0] ? p->usb_version : "?");
        } else {
            snprintf(v[0], sizeof v[0], "%s", p->manufacturer[0] ? p->manufacturer : "(missing)");
            snprintf(v[1], sizeof v[1], "%s", p->product[0] ? p->product : "(missing)");
            snprintf(v[2], sizeof v[2], "%s", p->serial[0] ? p->serial : "(none)");
            snprintf(v[3], sizeof v[3], "%02X/%02X/%02X %s",
                     p->dev_class, p->dev_subclass, p->dev_protocol,
                     usbi_class_short(p->dev_class));
            snprintf(v[4], sizeof v[4], "%u cfg · %d/%u ifc",
                     (unsigned)p->num_configs, p->n_ifaces, (unsigned)p->declared_ifaces);
            snprintf(v[5], sizeof v[5], "%s · rev %04X",
                     p->max_power[0] ? p->max_power : "?", (unsigned)p->bcd_device);
        }
        for (int i = 0; i < 6; i++) {
            int y = cy + 10 + i * 30;
            text_mid(&font_g7, cx + 10, y, 24, k[i], C_DIM, 44);
            text_mid(&font_g9, cx + 56, y, 24, v[i], C_SOFT, cw - 64);
            if (i < 5)
                gfx_rect(cx + 10, y + 27, cw - 20, 1, C_HAIR);
        }
    } else if (usbi_tab == USBI_TAB_CAPS) {
        text_mid(&font_g7, cx + 10, cy + 10, 18, "CAPABILITIES", C_DIM, cw - 20);
        text_mid_bold(&font_g11, cx + 10, cy + 30, 26,
                      p->caps_text[0] ? p->caps_text : "Unknown", C_CYAN, cw - 20);
        gfx_rect(cx + 10, cy + 62, cw - 20, 1, C_HAIR);

        char line[64];
        if (has_diag_rows) {
            snprintf(line, sizeof line, "Level: %s%s",
                     p->diag_level[0] ? p->diag_level : "legacy",
                     p->diag_redacted ? " (redacted)" : "");
            text_mid(&font_g9, cx + 10, cy + 70, 22, line, C_SOFT, cw - 20);
            snprintf(line, sizeof line, "%d rows · %s",
                     p->n_diag_rows,
                     p->diag_cats[0] ? p->diag_cats : "all");
            text_mid(&font_g9, cx + 10, cy + 96, 22, line, C_SOFT, cw - 20);
        } else {
            snprintf(line, sizeof line, "Bus %03d Dev %03d (%s)", p->busnum, p->devnum, p->sys_id);
            text_mid(&font_g9, cx + 10, cy + 70, 22, line, C_SOFT, cw - 20);

            snprintf(line, sizeof line, "%d interface%s · %u config%s",
                     p->n_ifaces, p->n_ifaces == 1 ? "" : "s",
                     (unsigned)p->num_configs, p->num_configs == 1 ? "" : "s");
            text_mid(&font_g9, cx + 10, cy + 96, 22, line, C_SOFT, cw - 20);
        }

        gfx_rect(cx + 10, cy + 126, cw - 20, 1, C_HAIR);
        text_mid(&font_g7, cx + 10, cy + 134, 18, "OBSERVATIONS", C_DIM, cw - 20);
        if (p->n_notes == 0) {
            text_mid(&font_g9, cx + 10, cy + 156, 24, "No unusual observations", C_CYAN, cw - 20);
        } else {
            snprintf(line, sizeof line, "%d noted (%d to review)", p->n_notes, warn_cnt);
            text_mid(&font_g9, cx + 10, cy + 156, 24, line, warn_cnt ? C_GOLD : C_SOFT, cw - 20);
        }
    } else if (usbi_tab == USBI_TAB_IFACE) {
        if (has_diag_rows) {
            for (int row = 0; row < 4 && usbi_scroll + row < p->n_diag_rows; row++) {
                const usbi_diag_row_t *dr = &p->diag_rows[usbi_scroll + row];
                int y = cy + 8 + row * 47;
                char hdr[40];
                snprintf(hdr, sizeof hdr, "%s · %s", dr->cat, dr->label);
                uint32_t hc = C_CYAN;
                if (strcmp(dr->cat, "SEC") == 0 || strcmp(dr->cat, "PWR") == 0)
                    hc = C_GOLD;
                else if (strcmp(dr->cat, "PROC") == 0)
                    hc = C_MUTED;
                text_mid(&font_g7, cx + 10, y, 18, hdr, hc, cw - 20);
                text_mid(&font_g9, cx + 10, y + 19, 22, dr->value, C_FG, cw - 20);
                if (row < 3)
                    gfx_rect(cx + 10, y + 43, cw - 20, 1, C_HAIR);
            }
        } else if (p->n_ifaces == 0) {
            text_mid(&font_g9, cx + 12, cy + 20, 24, "No interfaces readable", C_MUTED, cw - 24);
        } else {
            for (int row = 0; row < 4 && usbi_scroll + row < p->n_ifaces; row++) {
                const usbi_iface_t *ifc = &p->ifaces[usbi_scroll + row];
                int y = cy + 8 + row * 47;
                if (is_text_iface) {
                    text_mid(&font_g9, cx + 10, y + 10, 24, ifc->name, C_FG, cw - 20);
                } else {
                    char l1[64], l2[64];
                    snprintf(l1, sizeof l1, "#%u.%u %s (%02X/%02X/%02X)",
                             (unsigned)ifc->number, (unsigned)ifc->alt_setting,
                             usbi_class_short(ifc->iface_class),
                             ifc->iface_class, ifc->subclass, ifc->protocol);
                    if (ifc->n_eps > 0) {
                        const usbi_endpoint_t *ep = &ifc->eps[0];
                        snprintf(l2, sizeof l2, "%d EP · 0x%02X %s %s %uB",
                                 ifc->n_eps, ep->address,
                                 ep->is_in ? "IN" : "OUT",
                                 usbi_transfer_name(ep->transfer_type),
                                 (unsigned)ep->max_packet_size);
                    } else {
                        snprintf(l2, sizeof l2, "%d EP (%u decl)",
                                 ifc->n_eps, (unsigned)ifc->declared_eps);
                    }
                    text_mid(&font_g9, cx + 10, y, 20, l1, C_FG, cw - 20);
                    text_mid(&font_g7, cx + 10, y + 20, 18, l2, C_MUTED, cw - 20);
                }
                if (row < 3)
                    gfx_rect(cx + 10, y + 43, cw - 20, 1, C_HAIR);
            }
        }
    } else {
        if (p->n_notes == 0) {
            text_mid(&font_g9, cx + 12, cy + 20, 24, "No unusual observations", C_CYAN, cw - 24);
        } else {
            for (int row = 0; row < 4 && usbi_scroll + row < p->n_notes; row++) {
                const usbi_note_t *n = &p->notes[usbi_scroll + row];
                int y = cy + 8 + row * 47;
                char hdr[36];
                snprintf(hdr, sizeof hdr, "%s · %s",
                         n->severity == USBI_NOTE_WARN ? "WARN" : "INFO", n->code);
                text_mid(&font_g7, cx + 10, y, 18, hdr,
                         n->severity == USBI_NOTE_WARN ? C_GOLD : C_CYAN, cw - 20);
                text_mid(&font_g7, cx + 10, y + 18, 22, n->text, C_SOFT, cw - 20);
                if (row < 3)
                    gfx_rect(cx + 10, y + 43, cw - 20, 1, C_HAIR);
            }
        }
    }

    if (usbi_tab == USBI_TAB_IFACE && has_diag_rows && p->n_diag_rows > 4) {
        char nav[32];
        int last = usbi_scroll + 4;
        if (last > p->n_diag_rows) last = p->n_diag_rows;
        snprintf(nav, sizeof nav, "%d-%d/%d NEXT:PG", usbi_scroll + 1, last, p->n_diag_rows);
        draw_help2(nav, C_MUTED, "BACK: CLOSE", C_CYAN);
    } else {
        draw_help2("PREV / NEXT: TAB", C_MUTED, "BACK: CLOSE", C_CYAN);
    }
}

static void draw_poweroff(void)
{
    gfx_clear(C_BG);
    int cy = SCREEN_H / 2;
    ui_slant_bar((SCREEN_W - 56) / 2, cy - 22, 44, 4, C_BLUE);
    ui_slant_bar((SCREEN_W - 56) / 2 + 46, cy - 22, 10, 4, C_CYAN);
    text_mid_center(&font_g11b, 0, SCREEN_W, cy - 8, 22, "Powering off", C_FG);
}

void ui_draw(void)
{
    if (!screen_on)
        return;
    marq_moving = 0;
    marq_wake = 0;
    if (usbi_on)
        draw_usb_inspect();
    else if (plug_on)
        draw_plug();
    else switch (mode) {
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
    case MODE_WIFI: wifi_draw(); break;
    case MODE_DAC: draw_dac(); break;
    case MODE_GENRES: draw_genres(); break;
    case MODE_PLAYLISTS: draw_playlists(); break;
    case MODE_PLTRACKS: draw_pltracks(); break;
    case MODE_MODEM: draw_modem(); break;
    case MODE_IR: draw_ir(); break;
    case MODE_SIGGEN: draw_siggen(); break;
    case MODE_VAULT: draw_vault(); break;
    case MODE_HEX: draw_hex(); break;
    case MODE_CUE: draw_cue(); break;
    case MODE_NETDIAG: draw_netdiag(); break;
    case MODE_SYSINFO: draw_sysinfo(); break;
    case MODE_STORAGE: draw_storage(); break;
    case MODE_BLE: bleui_draw(); break;
    case MODE_ISO: draw_iso(); break;
    case MODE_SERIAL: draw_serial(); break;
    case MODE_BTDAC: draw_btdac(); break;
    case MODE_BTHP: draw_bthp(); break;
    case MODE_BATTERY: draw_battery(); break;
    case MODE_DUCKY: draw_duck(); break;
    case MODE_SMART: draw_smart(); break;
    default: draw_settings(); break;
    }
    int letter = jump_until_ms && now_cache < jump_until_ms ? jump_letter() : 0;
    if (letter && !menu_on && !plug_on)
        draw_jump(letter);
    if (quick_on && mode == MODE_NOW && !plug_on && !usbi_on)
        draw_quick();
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
    if (playback && uac2_active())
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
        if (mode == MODE_DAC || uac2_active())
            (void)ui_dac_set_hw_vol((int)uac2.hw_vol_steps + (c->verb == RC_VOL_UP ? -4 : 4));
        else
            set_volume(c->verb == RC_VOL_UP ? 1 : -1);
        break;
    case RC_VOL_SET: {
        if (mode == MODE_DAC || uac2_active())
            RC_FAIL("USB DAC mode: use vol + or vol -");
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
    s->usb = usb_state != USB_OFF ? "storage" : uac2_active() ? "dac" : "off";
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
