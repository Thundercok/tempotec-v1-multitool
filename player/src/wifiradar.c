#include "wifiradar.h"

#include <stdio.h>
#include <string.h>

/* Quarter-circle sine table (0..90 deg), scaled by 1024. */
static const int16_t sin_q10[91] = {
       0,   18,   36,   54,   71,   89,  107,  125,  143,  160,
     178,  195,  213,  230,  248,  265,  282,  299,  316,  333,
     350,  367,  384,  400,  416,  433,  449,  465,  481,  496,
     512,  527,  543,  558,  573,  587,  602,  616,  630,  644,
     658,  672,  685,  698,  711,  724,  737,  749,  761,  773,
     784,  796,  807,  818,  828,  839,  849,  859,  868,  878,
     887,  896,  904,  912,  920,  928,  935,  943,  949,  956,
     962,  968,  974,  979,  984,  989,  994,  998, 1002, 1005,
    1008, 1011, 1014, 1016, 1018, 1020, 1022, 1023, 1023, 1024,
    1024
};

static int isin_q10(int deg)
{
    deg %= 360;
    if (deg < 0)
        deg += 360;
    if (deg <= 90)
        return sin_q10[deg];
    if (deg <= 180)
        return sin_q10[180 - deg];
    if (deg <= 270)
        return -sin_q10[deg - 180];
    return -sin_q10[360 - deg];
}

static int icos_q10(int deg)
{
    return isin_q10(deg + 90);
}

static uint32_t fnv1a_str(const char *s)
{
    uint32_t h = 2166136261u;
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c >= 'A' && c <= 'Z')
            c = (unsigned char)(c - 'A' + 'a');
        h ^= c;
        h *= 16777619u;
    }
    return h;
}

static int freq_to_ch(int freq)
{
    if (freq == 2484)
        return 14;
    if (freq >= 2412 && freq <= 2472)
        return (freq - 2407) / 5;
    if (freq >= 5180 && freq <= 5885)
        return (freq - 5000) / 5;
    return 0;
}

static int compute_angle(int ch, const char *bssid)
{
    uint32_t h = fnv1a_str(bssid);
    if (ch >= 1 && ch <= 14) {
        /* Spread 2.4 GHz channels 1..13 around 0..330 deg, jitter +/-11 deg. */
        int base = ((ch - 1) * 360) / 13;
        int jit = (int)(h % 23u) - 11;
        int a = (base + jit) % 360;
        return a < 0 ? a + 360 : a;
    }
    return (int)(h % 360u);
}

static int rssi_to_radius_pct(int rssi)
{
    /* -30 dBm -> 10% (very close to center), -92 dBm -> 94% (outer rim). */
    if (rssi >= -30)
        return 10;
    if (rssi <= -92)
        return 94;
    return 10 + ((-30 - rssi) * 84) / 62;
}

static int same_ci(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        unsigned char ca = (unsigned char)*a, cb = (unsigned char)*b;
        if (ca >= 'A' && ca <= 'Z')
            ca = (unsigned char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z')
            cb = (unsigned char)(cb - 'A' + 'a');
        if (ca != cb)
            return 0;
    }
    return *a == '\0' && *b == '\0';
}

static void push_event(wifiradar_t *wr, long now_ms, wr_ev_kind_t kind,
                       const char *ssid, const char *bssid, int ch, int rssi,
                       const char *detail)
{
    wr_event_t *e = &wr->events[wr->ev_head];
    memset(e, 0, sizeof *e);
    e->at_ms = now_ms;
    e->kind = kind;
    snprintf(e->ssid, sizeof e->ssid, "%.*s", (int)sizeof e->ssid - 1, ssid ? ssid : "");
    snprintf(e->bssid, sizeof e->bssid, "%.*s", (int)sizeof e->bssid - 1, bssid ? bssid : "");
    e->channel = ch;
    e->rssi = rssi;
    snprintf(e->detail, sizeof e->detail, "%.*s", (int)sizeof e->detail - 1, detail ? detail : "");
    wr->ev_head = (wr->ev_head + 1) % WR_MAX_EVENTS;
    if (wr->ev_count < WR_MAX_EVENTS)
        wr->ev_count++;
}

static int find_blip(const wifiradar_t *wr, const char *bssid)
{
    for (int i = 0; i < wr->n_blips; i++) {
        if (same_ci(wr->blips[i].bssid, bssid))
            return i;
    }
    return -1;
}

/* A slot for a new network. One heard in this scan is only given up when all were. */
static int alloc_blip(wifiradar_t *wr, const uint8_t *touched)
{
    if (wr->n_blips < WR_MAX_BLIPS) {
        memset(&wr->blips[wr->n_blips], 0, sizeof wr->blips[0]);
        return wr->n_blips++;
    }
    /* Evict oldest ghost first, else weakest blip. */
    int victim = -1;
    for (int i = 0; i < wr->n_blips; i++) {
        if (!wr->blips[i].present) {
            if (victim < 0 || wr->blips[i].missed_scans > wr->blips[victim].missed_scans)
                victim = i;
        }
    }
    if (victim >= 0)
        return victim;
    for (int i = 0; i < wr->n_blips; i++) {
        if (victim < 0 || touched[i] < touched[victim] ||
            (touched[i] == touched[victim] && wr->blips[i].smooth_rssi < wr->blips[victim].smooth_rssi))
            victim = i;
    }
    return victim;
}

void wr_init(wifiradar_t *wr)
{
    if (!wr)
        return;
    memset(wr, 0, sizeof *wr);
    wr->stats.cleanest_24 = 1;
}

static void recompute_stats_and_dups(wifiradar_t *wr, long now_ms, int *emitted)
{
    wr_congestion_t *st = &wr->stats;
    uint8_t was_mixed[WR_MAX_BLIPS];
    memset(st, 0, sizeof *st);

    for (int i = 0; i < wr->n_blips; i++) {
        wr_blip_t *b = &wr->blips[i];
        was_mixed[i] = (b->flags & WR_FLAG_SEC_MISMATCH) != 0;
        b->flags &= ~(WR_FLAG_DUP_SSID | WR_FLAG_SEC_MISMATCH);
        if (!b->present) {
            st->n_ghosts++;
            continue;
        }
        st->n_active++;
        if (strcmp(b->sec, "OPEN") == 0)
            st->n_open++;
        if (b->freq >= 5000 || b->channel > 14) {
            st->n_5g++;
        } else if (b->channel >= 1 && b->channel <= 13) {
            st->n_24g++;
            st->ch24_count[b->channel]++;
            int w = b->smooth_rssi >= -55 ? 8 : b->smooth_rssi >= -70 ? 5 :
                    b->smooth_rssi >= -82 ? 3 : 1;
            for (int d = -4; d <= 4; d++) {
                int c = b->channel + d;
                if (c < 1 || c > 13)
                    continue;
                int ad = d < 0 ? -d : d;
                int contrib = (w * (5 - ad) + 2) / 5;
                st->ch24_score[c] += contrib;
            }
        }
    }

    for (int c = 1; c <= 13; c++) {
        if (st->ch24_score[c] > st->peak_score_24)
            st->peak_score_24 = st->ch24_score[c];
    }
    const int pri[3] = {1, 6, 11};
    int best = 1;
    for (int k = 1; k < 3; k++) {
        if (st->ch24_score[pri[k]] < st->ch24_score[best])
            best = pri[k];
    }
    st->cleanest_24 = best;

    /* Duplicate SSID & security mismatch check across active BSSIDs. */
    for (int i = 0; i < wr->n_blips; i++) {
        wr_blip_t *a = &wr->blips[i];
        if (!a->present || a->ssid[0] == '\0')
            continue;
        int has_dup = 0, sec_diff = 0, told = was_mixed[i];
        for (int j = 0; j < wr->n_blips; j++) {
            if (i == j || !wr->blips[j].present)
                continue;
            if (strcmp(a->ssid, wr->blips[j].ssid) == 0) {
                has_dup = 1;
                told |= was_mixed[j];
                if (strcmp(a->sec, wr->blips[j].sec) != 0)
                    sec_diff = 1;
            }
        }
        if (has_dup) {
            a->flags |= WR_FLAG_DUP_SSID;
            if (sec_diff)
                a->flags |= WR_FLAG_SEC_MISMATCH;
            /* Count unique duplicated SSIDs once on lowest index. */
            int first = 1;
            for (int k = 0; k < i && first; k++)
                first = !wr->blips[k].present || strcmp(a->ssid, wr->blips[k].ssid) != 0;
            if (first) {
                st->n_dup_ssids++;
                if (sec_diff && !told) {
                    char det[56];
                    snprintf(det, sizeof det, "Mixed security on %.28s", a->ssid);
                    push_event(wr, now_ms, WR_EV_DUP_SSID, a->ssid, a->bssid,
                               a->channel, a->rssi, det);
                    (*emitted)++;
                }
            }
        }
    }
}

int wr_ingest_scan(wifiradar_t *wr, const wifi_ap_info_t *aps, int n_aps, long now_ms)
{
    if (!wr || (n_aps > 0 && !aps))
        return 0;

    int emitted = 0;
    uint8_t touched[WR_MAX_BLIPS];
    memset(touched, 0, sizeof touched);
    wr->scan_seq++;

    for (int i = 0; i < n_aps; i++) {
        const wifi_ap_info_t *ap = &aps[i];
        if (!ap->bssid[0])
            continue;
        int ch = ap->channel > 0 ? ap->channel : freq_to_ch(ap->freq);
        int idx = find_blip(wr, ap->bssid);
        if (idx < 0) {
            idx = alloc_blip(wr, touched);
            wr_blip_t *b = &wr->blips[idx];
            if (b->present && b->bssid[0]) {   /* thrown out for this one */
                push_event(wr, now_ms, WR_EV_GONE, b->ssid[0] ? b->ssid : "(hidden)", b->bssid,
                           b->channel, b->rssi, "List full");
                emitted++;
            }
            memset(b, 0, sizeof *b);
            snprintf(b->ssid, sizeof b->ssid, "%.*s", (int)sizeof b->ssid - 1, ap->ssid);
            snprintf(b->bssid, sizeof b->bssid, "%.*s", (int)sizeof b->bssid - 1, ap->bssid);
            snprintf(b->sec, sizeof b->sec, "%.*s", (int)sizeof b->sec - 1,
                     ap->sec[0] ? ap->sec : "OPEN");
            memcpy(b->prev_sec, b->sec, sizeof b->prev_sec);
            b->freq = ap->freq;
            b->channel = ch;
            b->prev_channel = ch;
            b->rssi = ap->rssi;
            b->smooth_rssi = ap->rssi;
            b->prev_rssi = ap->rssi;
            b->peak_rssi = ap->rssi;
            b->present = 1;
            b->seen_scans = 1;
            b->first_ms = now_ms;
            b->last_ms = now_ms;
            b->angle_deg = compute_angle(ch, b->bssid);
            b->radius_pct = rssi_to_radius_pct(b->smooth_rssi);
            b->flags = WR_FLAG_NEW;
            if (strcmp(b->sec, "OPEN") == 0)
                b->flags |= WR_FLAG_OPEN;
            if (b->freq >= 5000 || ch > 14)
                b->flags |= WR_FLAG_5GHZ;
            touched[idx] = 1;

            if (wr->scan_seq > 1) {
                char det[56];
                snprintf(det, sizeof det, "CH %d (%d dBm)", ch, ap->rssi);
                push_event(wr, now_ms, WR_EV_APPEARED,
                           b->ssid[0] ? b->ssid : "(hidden)", b->bssid, ch, ap->rssi, det);
                emitted++;
            }
        } else {
            wr_blip_t *b = &wr->blips[idx];
            int was_gone = !b->present;
            touched[idx] = 1;
            b->flags &= ~(WR_FLAG_NEW | WR_FLAG_GONE | WR_FLAG_CH_HOP | WR_FLAG_RSSI_JUMP | WR_FLAG_SEC_CHANGE);

            if (ap->ssid[0])
                snprintf(b->ssid, sizeof b->ssid, "%.*s", (int)sizeof b->ssid - 1, ap->ssid);

            const char *nsec = ap->sec[0] ? ap->sec : "OPEN";
            if (b->sec[0] && strcmp(b->sec, nsec) != 0) {
                char det[56];
                snprintf(det, sizeof det, "%s -> %.*s", b->sec, 12, nsec);
                memcpy(b->prev_sec, b->sec, sizeof b->prev_sec);
                snprintf(b->sec, sizeof b->sec, "%.*s", (int)sizeof b->sec - 1, nsec);
                b->flags |= WR_FLAG_SEC_CHANGE;
                push_event(wr, now_ms, WR_EV_SEC_CHANGE,
                           b->ssid[0] ? b->ssid : "(hidden)", b->bssid, ch, ap->rssi, det);
                emitted++;
            }

            if (ch > 0 && b->channel > 0 && ch != b->channel) {
                char det[56];
                snprintf(det, sizeof det, "CH %d -> CH %d", b->channel, ch);
                b->prev_channel = b->channel;
                b->channel = ch;
                b->angle_deg = compute_angle(ch, b->bssid);
                b->flags |= WR_FLAG_CH_HOP;
                push_event(wr, now_ms, WR_EV_CH_CHANGE,
                           b->ssid[0] ? b->ssid : "(hidden)", b->bssid, ch, ap->rssi, det);
                emitted++;
            } else if (ch > 0) {
                b->channel = ch;
            }

            int delta = ap->rssi - b->smooth_rssi;
            if (!was_gone && (delta >= 15 || delta <= -18)) {
                char det[56];
                snprintf(det, sizeof det, "%+d dB (%d -> %d dBm)", delta, b->smooth_rssi, ap->rssi);
                b->flags |= WR_FLAG_RSSI_JUMP;
                push_event(wr, now_ms, WR_EV_RSSI_JUMP,
                           b->ssid[0] ? b->ssid : "(hidden)", b->bssid, ch, ap->rssi, det);
                emitted++;
            }

            b->freq = ap->freq;
            b->prev_rssi = b->rssi;
            b->rssi = ap->rssi;
            b->smooth_rssi = was_gone ? ap->rssi : (b->smooth_rssi * 3 + ap->rssi + 2) / 4;
            if (ap->rssi > b->peak_rssi)
                b->peak_rssi = ap->rssi;
            b->present = 1;
            b->missed_scans = 0;
            b->seen_scans++;
            b->last_ms = now_ms;
            b->radius_pct = rssi_to_radius_pct(b->smooth_rssi);
            if (strcmp(b->sec, "OPEN") == 0)
                b->flags |= WR_FLAG_OPEN;
            else
                b->flags &= ~WR_FLAG_OPEN;
            if (b->freq >= 5000 || b->channel > 14)
                b->flags |= WR_FLAG_5GHZ;
            else
                b->flags &= ~WR_FLAG_5GHZ;

            if (was_gone) {
                char det[56];
                snprintf(det, sizeof det, "Back on CH %d (%d dBm)", b->channel, ap->rssi);
                push_event(wr, now_ms, WR_EV_REAPPEARED,
                           b->ssid[0] ? b->ssid : "(hidden)", b->bssid, b->channel, ap->rssi, det);
                emitted++;
            }
        }
    }

    /* Advance missed_scans for untouchable blips, emit GONE, and prune old ghosts. */
    int write_idx = 0;
    for (int i = 0; i < wr->n_blips; i++) {
        wr_blip_t *b = &wr->blips[i];
        if (!touched[i]) {
            b->missed_scans++;
            b->flags &= ~WR_FLAG_NEW;
            if (b->present && b->missed_scans >= WR_GONE_SCANS) {
                b->present = 0;
                b->flags |= WR_FLAG_GONE;
                char det[56];
                snprintf(det, sizeof det, "Last seen CH %d (%d dBm)", b->channel, b->rssi);
                push_event(wr, now_ms, WR_EV_GONE,
                           b->ssid[0] ? b->ssid : "(hidden)", b->bssid, b->channel, b->rssi, det);
                emitted++;
            }
            if (!b->present && b->missed_scans >= WR_PRUNE_SCANS)
                continue;
        }
        if (write_idx != i)
            wr->blips[write_idx] = *b;
        write_idx++;
    }
    wr->n_blips = write_idx;

    recompute_stats_and_dups(wr, now_ms, &emitted);
    return emitted;
}

void wr_blip_xy(const wr_blip_t *b, int cx, int cy, int max_r, int *out_x, int *out_y)
{
    if (!b || !out_x || !out_y)
        return;
    int r = (max_r * b->radius_pct + 50) / 100;
    /* 0 deg = 12 o'clock (north), clockwise. */
    int dx = (r * isin_q10(b->angle_deg)) / 1024;
    int dy = -(r * icos_q10(b->angle_deg)) / 1024;
    *out_x = cx + dx;
    *out_y = cy + dy;
}

int wr_get_events(const wifiradar_t *wr, wr_event_t *out, int max_out)
{
    if (!wr || !out || max_out <= 0)
        return 0;
    int n = wr->ev_count < max_out ? wr->ev_count : max_out;
    for (int i = 0; i < n; i++) {
        int idx = (wr->ev_head - 1 - i + WR_MAX_EVENTS) % WR_MAX_EVENTS;
        out[i] = wr->events[idx];
    }
    return n;
}

const char *wr_event_kind_label(wr_ev_kind_t k)
{
    switch (k) {
    case WR_EV_APPEARED:   return "NEW";
    case WR_EV_GONE:       return "GONE";
    case WR_EV_REAPPEARED: return "BACK";
    case WR_EV_CH_CHANGE:  return "CH HOP";
    case WR_EV_SEC_CHANGE: return "SEC CHG";
    case WR_EV_DUP_SSID:   return "DUP SSID";
    case WR_EV_RSSI_JUMP:  return "SIGNAL";
    default:               return "EVENT";
    }
}
