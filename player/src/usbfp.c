#include "usbfp.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t fnv_u8(uint64_t h, uint8_t b)
{
    h ^= (uint64_t)b;
    return h * 1099511628211ULL;
}

static uint64_t fnv_u16(uint64_t h, uint16_t v)
{
    h = fnv_u8(h, (uint8_t)(v & 0xffu));
    return fnv_u8(h, (uint8_t)((v >> 8) & 0xffu));
}

static uint64_t fnv_u32(uint64_t h, uint32_t v)
{
    h = fnv_u16(h, (uint16_t)(v & 0xffffu));
    return fnv_u16(h, (uint16_t)((v >> 16) & 0xffffu));
}

void usbfp_init(usbfp_db_t *db)
{
    if (db)
        memset(db, 0, sizeof *db);
}

uint64_t usbfp_hash_profile(const usbi_profile_t *p)
{
    if (!p)
        return 0;
    uint64_t h = 14695981039346656037ULL;
    h = fnv_u16(h, p->vid);
    h = fnv_u16(h, p->pid);
    h = fnv_u16(h, p->bcd_device);
    h = fnv_u8(h, p->dev_class);
    h = fnv_u8(h, p->dev_subclass);
    h = fnv_u8(h, p->dev_protocol);
    h = fnv_u8(h, p->declared_ifaces);
    h = fnv_u32(h, p->caps);
    h = fnv_u8(h, (uint8_t)p->n_ifaces);
    for (int i = 0; i < p->n_ifaces && i < USBI_MAX_IFACES; i++) {
        const usbi_iface_t *ifc = &p->ifaces[i];
        h = fnv_u8(h, ifc->number);
        h = fnv_u8(h, ifc->alt_setting);
        h = fnv_u8(h, ifc->iface_class);
        h = fnv_u8(h, ifc->subclass);
        h = fnv_u8(h, ifc->protocol);
        h = fnv_u8(h, ifc->declared_eps);
        h = fnv_u8(h, (uint8_t)ifc->n_eps);
        for (int e = 0; e < ifc->n_eps && e < USBI_MAX_EPS; e++) {
            const usbi_endpoint_t *ep = &ifc->eps[e];
            h = fnv_u8(h, ep->address);
            h = fnv_u8(h, ep->transfer_type);
        }
    }
    return h;
}

static void clean_tab(char *dst, size_t cap, const char *src)
{
    size_t j = 0;
    if (!src || cap == 0) {
        if (cap > 0)
            dst[0] = '\0';
        return;
    }
    for (size_t i = 0; src[i] && j + 1 < cap; i++) {
        unsigned char c = (unsigned char)src[i];
        dst[j++] = (c < 0x20 || c == '\t') ? ' ' : (char)c;
    }
    dst[j] = '\0';
}

void usbfp_inspect(usbfp_db_t *db, const usbi_profile_t *p, long unix_ts,
                   int learn, usbfp_verdict_t *out)
{
    if (!out)
        return;
    memset(out, 0, sizeof *out);
    if (!db || !p)
        return;

    uint64_t h = usbfp_hash_profile(p);
    out->tree_hash = h;

    int found = -1;
    for (int i = 0; i < db->n; i++) {
        if (db->entries[i].vid == p->vid && db->entries[i].pid == p->pid) {
            found = i;
            break;
        }
    }

    const char *lbl = p->product[0] ? p->product :
                      p->manufacturer[0] ? p->manufacturer : "USB Device";

    if (found < 0) {
        out->status = USBFP_NEW_DEVICE;
        out->seen_count = 1;
        snprintf(out->summary, sizeof out->summary,
                 "NEW %04x:%04x (%d iface%s)",
                 p->vid, p->pid, p->n_ifaces, p->n_ifaces == 1 ? "" : "s");
        if (learn) {
            int slot = db->n;
            if (slot >= USBFP_MAX_KNOWN) {
                /* Evict oldest last_ts entry. */
                slot = 0;
                for (int i = 1; i < db->n; i++) {
                    if (db->entries[i].last_ts < db->entries[slot].last_ts)
                        slot = i;
                }
            } else {
                db->n++;
            }
            usbfp_entry_t *e = &db->entries[slot];
            memset(e, 0, sizeof *e);
            e->vid = p->vid;
            e->pid = p->pid;
            e->bcd_device = p->bcd_device;
            e->dev_class = p->dev_class;
            e->n_ifaces = (uint8_t)p->n_ifaces;
            e->caps = p->caps;
            e->tree_hash = h;
            e->seen_count = 1;
            e->first_ts = unix_ts;
            e->last_ts = unix_ts;
            clean_tab(e->label, sizeof e->label, lbl);
        }
        return;
    }

    usbfp_entry_t *e = &db->entries[found];
    out->prev_hash = e->tree_hash;
    out->prev_ifaces = e->n_ifaces;
    out->seen_count = e->seen_count + (learn ? 1u : 0u);

    if (e->tree_hash == h) {
        out->status = USBFP_KNOWN_EXACT;
        snprintf(out->summary, sizeof out->summary,
                 "MATCH %04x:%04x (seen %ux)", p->vid, p->pid, out->seen_count);
    } else {
        out->status = USBFP_KNOWN_CHANGED;
        out->added_caps = p->caps & ~e->caps;
        out->removed_caps = e->caps & ~p->caps;
        if (out->added_caps & USBI_CAP_HID) {
            snprintf(out->summary, sizeof out->summary,
                     "CHANGED %04x:%04x (+HID interface!)", p->vid, p->pid);
        } else {
            snprintf(out->summary, sizeof out->summary,
                     "CHANGED %04x:%04x (ifaces %d->%d)",
                     p->vid, p->pid, (int)e->n_ifaces, p->n_ifaces);
        }
    }

    if (learn) {
        e->bcd_device = p->bcd_device;
        e->dev_class = p->dev_class;
        e->n_ifaces = (uint8_t)p->n_ifaces;
        e->caps = p->caps;
        e->tree_hash = h;
        e->seen_count++;
        e->last_ts = unix_ts;
        if (lbl[0])
            clean_tab(e->label, sizeof e->label, lbl);
    }
}

const char *usbfp_status_label(usbfp_status_t s)
{
    switch (s) {
    case USBFP_NEW_DEVICE:    return "NEW";
    case USBFP_KNOWN_EXACT:   return "VERIFIED";
    case USBFP_KNOWN_CHANGED: return "CHANGED";
    default:                  return "UNKNOWN";
    }
}

int usbfp_save(const usbfp_db_t *db, const char *path)
{
    if (!db || !path || !path[0])
        return -1;
    char tmp[512];
    int n = snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (n < 0 || (size_t)n >= sizeof tmp)
        return -1;
    FILE *fp = fopen(tmp, "w");
    if (!fp)
        return -1;
    fprintf(fp, "USBFP1\n");
    for (int i = 0; i < db->n; i++) {
        const usbfp_entry_t *e = &db->entries[i];
        fprintf(fp, "%04x\t%04x\t%04x\t%u\t%u\t%08x\t%016" PRIx64 "\t%u\t%ld\t%ld\t%s\n",
                e->vid, e->pid, e->bcd_device,
                (unsigned)e->dev_class, (unsigned)e->n_ifaces,
                e->caps, e->tree_hash, e->seen_count,
                e->first_ts, e->last_ts, e->label);
    }
    int bad = ferror(fp);
    if (fclose(fp) != 0 || bad) {
        remove(tmp);
        return -1;
    }
    if (rename(tmp, path) != 0) {
        remove(tmp);
        return -1;
    }
    return 0;
}

int usbfp_load(usbfp_db_t *db, const char *path)
{
    if (!db || !path)
        return -1;
    usbfp_init(db);
    FILE *fp = fopen(path, "r");
    if (!fp)
        return -1;
    char line[256];
    if (!fgets(line, sizeof line, fp) || strncmp(line, "USBFP1", 6) != 0) {
        fclose(fp);
        return -1;
    }
    while (fgets(line, sizeof line, fp) && db->n < USBFP_MAX_KNOWN) {
        unsigned vid = 0, pid = 0, bcd = 0, dcls = 0, nif = 0, caps = 0, seen = 0;
        uint64_t hash = 0;
        long fts = 0, lts = 0;
        char lbl[48];
        lbl[0] = '\0';
        int fields = sscanf(line, "%x\t%x\t%x\t%u\t%u\t%x\t%" SCNx64 "\t%u\t%ld\t%ld\t%47[^\r\n]",
                            &vid, &pid, &bcd, &dcls, &nif, &caps, &hash, &seen, &fts, &lts, lbl);
        if (fields >= 10) {
            usbfp_entry_t *e = &db->entries[db->n++];
            memset(e, 0, sizeof *e);
            e->vid = (uint16_t)vid;
            e->pid = (uint16_t)pid;
            e->bcd_device = (uint16_t)bcd;
            e->dev_class = (uint8_t)dcls;
            e->n_ifaces = (uint8_t)nif;
            e->caps = caps;
            e->tree_hash = hash;
            e->seen_count = seen;
            e->first_ts = fts;
            e->last_ts = lts;
            clean_tab(e->label, sizeof e->label, lbl);
        }
    }
    fclose(fp);
    return 0;
}

static void add_term_line(usbfp_terminal_t *t, const char *s)
{
    if (t->n_lines >= USBFP_TERM_LINES)
        return;
    snprintf(t->lines[t->n_lines], USBFP_LINE_LEN, "%.*s", USBFP_LINE_LEN - 1, s);
    t->n_lines++;
}

void usbfp_build_terminal(const usbi_profile_t *p, const usbfp_verdict_t *v,
                          usbfp_terminal_t *term)
{
    if (!term)
        return;
    memset(term, 0, sizeof *term);
    if (!p)
        return;

    char buf[96];
    snprintf(buf, sizeof buf, "> USB BUS %d DEV %d ATTACHED", p->busnum, p->devnum);
    add_term_line(term, buf);

    snprintf(buf, sizeof buf, "  ID %04x:%04x  REV %02x.%02x  USB %.*s",
             p->vid, p->pid, (p->bcd_device >> 8) & 0xff, p->bcd_device & 0xff,
             10, p->usb_version[0] ? p->usb_version : "?");
    add_term_line(term, buf);

    if (p->manufacturer[0] || p->product[0]) {
        snprintf(buf, sizeof buf, "  %.22s %.28s",
                 p->manufacturer[0] ? p->manufacturer : "",
                 p->product[0] ? p->product : "");
        add_term_line(term, buf);
    }

    snprintf(buf, sizeof buf, "  CLASS 0x%02x  SPEED %.*s Mbps  PWR %.*s",
             p->dev_class, 8, p->speed[0] ? p->speed : "?",
             10, p->max_power[0] ? p->max_power : "?");
    add_term_line(term, buf);

    snprintf(buf, sizeof buf, "  CAPS: %.*s",
             52, p->caps_text[0] ? p->caps_text : "Generic");
    add_term_line(term, buf);

    for (int i = 0; i < p->n_ifaces && term->n_lines < USBFP_TERM_LINES - 3; i++) {
        const usbi_iface_t *ifc = &p->ifaces[i];
        snprintf(buf, sizeof buf, "  +- IF#%u cls %02x:%02x:%02x (%d EP%s)",
                 ifc->number, ifc->iface_class, ifc->subclass, ifc->protocol,
                 ifc->n_eps, ifc->n_eps == 1 ? "" : "s");
        add_term_line(term, buf);
    }

    if (v) {
        snprintf(buf, sizeof buf, "  FP %016" PRIx64, v->tree_hash);
        add_term_line(term, buf);
        snprintf(buf, sizeof buf, "> [%s] %.*s",
                 usbfp_status_label(v->status), 44, v->summary);
        add_term_line(term, buf);
    }
}

int usbfp_terminal_step(usbfp_terminal_t *term)
{
    if (!term || term->revealed >= term->n_lines)
        return 0;
    term->revealed++;
    return 1;
}
