#include "usb_inspector.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __linux__
#include <linux/netlink.h>
#include <sys/socket.h>
#endif

#define USB_DESC_DEVICE    0x01
#define USB_DESC_CONFIG    0x02
#define USB_DESC_INTERFACE 0x04
#define USB_DESC_ENDPOINT  0x05

static void trim_line(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r' ||
                     s[n - 1] == ' ' || s[n - 1] == '\t'))
        s[--n] = '\0';
}

static int read_first_line(const char *path, char *out, size_t cap)
{
    if (!out || cap == 0)
        return -1;
    out[0] = '\0';
    FILE *f = fopen(path, "r");
    if (!f)
        return -1;
    if (!fgets(out, (int)cap, f)) {
        fclose(f);
        out[0] = '\0';
        return -1;
    }
    fclose(f);
    trim_line(out);
    return 0;
}

static int read_hex_file(const char *path, unsigned long *val)
{
    char buf[32];
    if (read_first_line(path, buf, sizeof buf) != 0 || buf[0] == '\0')
        return -1;
    char *end = NULL;
    unsigned long v = strtoul(buf, &end, 16);
    if (end == buf)
        return -1;
    *val = v;
    return 0;
}

static int read_dec_file(const char *path, unsigned long *val)
{
    char buf[32];
    if (read_first_line(path, buf, sizeof buf) != 0 || buf[0] == '\0')
        return -1;
    char *end = NULL;
    unsigned long v = strtoul(buf, &end, 10);
    if (end == buf)
        return -1;
    *val = v;
    return 0;
}

static void join_path(char *out, size_t cap, const char *root, const char *rel)
{
    if (!root || !root[0])
        snprintf(out, cap, "%s", rel);
    else
        snprintf(out, cap, "%s%s", root, rel);
}

/* Skip root hubs ("usb1", "usb2") and interface entries ("1-1:1.0"). */
static int is_device_entry(const char *name)
{
    if (!name || name[0] == '.' || strchr(name, ':') != NULL)
        return 0;
    if (strncmp(name, "usb", 3) == 0 && isdigit((unsigned char)name[3]))
        return 0;
    return isdigit((unsigned char)name[0]);
}

/* ---- Classification engine ---- */

const char *usbi_class_name(uint8_t cls)
{
    switch (cls) {
    case 0x00: return "Per-Interface";
    case 0x01: return "Audio";
    case 0x02: return "Communications";
    case 0x03: return "HID";
    case 0x05: return "Physical";
    case 0x06: return "Image";
    case 0x07: return "Printer";
    case 0x08: return "Mass Storage";
    case 0x09: return "Hub";
    case 0x0a: return "CDC Data";
    case 0x0b: return "Smart Card";
    case 0x0d: return "Content Security";
    case 0x0e: return "Video";
    case 0x0f: return "Personal Health";
    case 0x10: return "Audio/Video";
    case 0x11: return "Billboard";
    case 0xdc: return "Diagnostic";
    case 0xe0: return "Wireless";
    case 0xef: return "Miscellaneous";
    case 0xfe: return "App-Specific";
    case 0xff: return "Vendor-Specific";
    default:   return "Unknown";
    }
}

const char *usbi_class_short(uint8_t cls)
{
    switch (cls) {
    case 0x00: return "Ifc";
    case 0x01: return "Audio";
    case 0x02: return "Comm";
    case 0x03: return "HID";
    case 0x07: return "Prn";
    case 0x08: return "Stor";
    case 0x09: return "Hub";
    case 0x0a: return "Data";
    case 0x0b: return "SmCrd";
    case 0x0e: return "Video";
    case 0xe0: return "Net";
    case 0xef: return "Misc";
    case 0xff: return "Vend";
    default:   return "Other";
    }
}

const char *usbi_transfer_name(uint8_t attr)
{
    switch (attr & 0x03) {
    case 0:  return "Control";
    case 1:  return "Iso";
    case 2:  return "Bulk";
    case 3:  return "Int";
    default: return "?";
    }
}

uint32_t usbi_class_cap(uint8_t cls, uint8_t subclass)
{
    switch (cls) {
    case 0x01: return USBI_CAP_AUDIO;
    case 0x02:
        /* CDC ECM (0x06), NCM (0x0d), EEM (0x0c), MBIM (0x0e), RNDIS-like (0x02/0x06) */
        if (subclass == 0x06 || subclass == 0x0c || subclass == 0x0d || subclass == 0x0e)
            return USBI_CAP_COMM | USBI_CAP_NETWORK;
        return USBI_CAP_COMM;
    case 0x03: return USBI_CAP_HID;
    case 0x07: return USBI_CAP_PRINTER;
    case 0x08: return USBI_CAP_STORAGE;
    case 0x09: return USBI_CAP_HUB;
    case 0x0b: return USBI_CAP_SMARTCRD;
    case 0x0e: return USBI_CAP_VIDEO;
    case 0xe0: return USBI_CAP_NETWORK;
    case 0xff: return USBI_CAP_VENDOR;
    default:   return 0;
    }
}

static void append_cap(char *out, size_t cap, const char *label)
{
    size_t len = strlen(out);
    if (len >= cap - 1)
        return;
    if (len > 0)
        snprintf(out + len, cap - len, ", %s", label);
    else
        snprintf(out, cap, "%s", label);
}

void usbi_classify_profile(usbi_profile_t *p)
{
    if (!p)
        return;
    p->caps = 0;
    p->caps_text[0] = '\0';

    if (p->n_ifaces > 0) {
        for (int i = 0; i < p->n_ifaces; i++)
            p->caps |= usbi_class_cap(p->ifaces[i].iface_class, p->ifaces[i].subclass);
    } else if (p->dev_class != 0x00 && p->dev_class != 0xef) {
        p->caps |= usbi_class_cap(p->dev_class, p->dev_subclass);
    }

    if (p->caps & USBI_CAP_HID)      append_cap(p->caps_text, sizeof p->caps_text, "HID");
    if (p->caps & USBI_CAP_STORAGE)  append_cap(p->caps_text, sizeof p->caps_text, "Mass Storage");
    if (p->caps & USBI_CAP_AUDIO)    append_cap(p->caps_text, sizeof p->caps_text, "Audio");
    if (p->caps & USBI_CAP_NETWORK)  append_cap(p->caps_text, sizeof p->caps_text, "Network");
    if ((p->caps & USBI_CAP_COMM) && !(p->caps & USBI_CAP_NETWORK))
                                     append_cap(p->caps_text, sizeof p->caps_text, "Comm/CDC");
    if (p->caps & USBI_CAP_VIDEO)    append_cap(p->caps_text, sizeof p->caps_text, "Video");
    if (p->caps & USBI_CAP_PRINTER)  append_cap(p->caps_text, sizeof p->caps_text, "Printer");
    if (p->caps & USBI_CAP_SMARTCRD) append_cap(p->caps_text, sizeof p->caps_text, "Smart Card");
    if (p->caps & USBI_CAP_HUB)      append_cap(p->caps_text, sizeof p->caps_text, "Hub");
    if (p->caps & USBI_CAP_VENDOR)   append_cap(p->caps_text, sizeof p->caps_text, "Vendor");

    if (!p->caps_text[0])
        snprintf(p->caps_text, sizeof p->caps_text, "%s", usbi_class_name(p->dev_class));
}

/* ---- Anomaly analysis ---- */

static void add_note(usbi_profile_t *p, usbi_severity_t sev, const char *code, const char *text)
{
    if (!p || p->n_notes >= USBI_MAX_NOTES)
        return;
    usbi_note_t *n = &p->notes[p->n_notes++];
    n->severity = sev;
    snprintf(n->code, sizeof n->code, "%s", code);
    snprintf(n->text, sizeof n->text, "%s", text);
}

void usbi_analyze_profile(usbi_profile_t *p)
{
    if (!p)
        return;
    p->n_notes = 0;

    if (p->removed_mid_scan)
        add_note(p, USBI_NOTE_WARN, "PARTIAL_READ", "Device disconnected during descriptor read");

    if (p->vid == 0 || p->pid == 0)
        add_note(p, USBI_NOTE_WARN, "MISSING_ID", "Vendor or product ID is zero/missing");

    if (!p->manufacturer[0] && !p->product[0])
        add_note(p, USBI_NOTE_WARN, "NO_STRINGS", "Manufacturer and product strings missing");
    else if (!p->manufacturer[0])
        add_note(p, USBI_NOTE_INFO, "NO_MFG", "Manufacturer string missing");
    else if (!p->product[0])
        add_note(p, USBI_NOTE_INFO, "NO_PRODUCT", "Product string missing");

    if (p->num_configs == 0)
        add_note(p, USBI_NOTE_WARN, "NO_CONFIG", "Device reports zero configurations");
    else if (p->num_configs > 4)
        add_note(p, USBI_NOTE_INFO, "MANY_CONFIGS", "More than 4 configurations declared");

    if (p->declared_ifaces > 0 && p->n_ifaces > 0) {
        /* Count distinct interface numbers (alt settings share one number). */
        int uniq = 0;
        for (int i = 0; i < p->n_ifaces; i++) {
            int seen = 0;
            for (int j = 0; j < i; j++) {
                if (p->ifaces[j].number == p->ifaces[i].number) {
                    seen = 1;
                    break;
                }
            }
            if (!seen)
                uniq++;
        }
        if (uniq != p->declared_ifaces) {
            char msg[72];
            snprintf(msg, sizeof msg, "Declared %u interfaces, read %d",
                     (unsigned)p->declared_ifaces, uniq);
            add_note(p, USBI_NOTE_WARN, "IFACE_MISMATCH", msg);
        }
    }

    /* Duplicate (interface number, alt setting) pairs. */
    int dup = 0;
    for (int i = 0; i < p->n_ifaces && !dup; i++) {
        for (int j = i + 1; j < p->n_ifaces; j++) {
            if (p->ifaces[i].number == p->ifaces[j].number &&
                p->ifaces[i].alt_setting == p->ifaces[j].alt_setting) {
                dup = 1;
                break;
            }
        }
    }
    if (dup)
        add_note(p, USBI_NOTE_WARN, "DUP_IFACE", "Duplicate interface number and alt setting");

    /* Interface class inconsistency with device-level class. */
    if (p->dev_class != 0x00 && p->dev_class != 0xef && p->n_ifaces > 0) {
        int mismatch = 0;
        for (int i = 0; i < p->n_ifaces; i++) {
            if (p->ifaces[i].iface_class != p->dev_class &&
                !(p->dev_class == 0x02 && p->ifaces[i].iface_class == 0x0a)) {
                mismatch = 1;
                break;
            }
        }
        if (mismatch)
            add_note(p, USBI_NOTE_INFO, "CLASS_DIFF", "Device class differs from interface class");
    }

    /* Count distinct functional capability groups. */
    uint32_t func = p->caps & ~USBI_CAP_HUB;
    int n_func = 0;
    for (int b = 0; b < 16; b++) {
        if (func & (1u << b))
            n_func++;
    }

    if ((p->caps & USBI_CAP_HID) && (p->caps & USBI_CAP_STORAGE))
        add_note(p, USBI_NOTE_WARN, "HID_STORAGE", "Combines HID and Mass Storage interfaces");
    if ((p->caps & USBI_CAP_HID) && (p->caps & USBI_CAP_NETWORK))
        add_note(p, USBI_NOTE_WARN, "HID_NETWORK", "Combines HID and Network interfaces");
    if ((p->caps & USBI_CAP_HID) && (p->caps & USBI_CAP_VENDOR))
        add_note(p, USBI_NOTE_INFO, "HID_VENDOR", "Exposes HID plus vendor-specific interface");
    if (n_func >= 3)
        add_note(p, USBI_NOTE_WARN, "MULTI_CLASS", "Exposes 3 or more unrelated interface classes");

    /* Declared endpoint mismatch or unexpected zero-endpoint standard interface. */
    for (int i = 0; i < p->n_ifaces; i++) {
        const usbi_iface_t *ifc = &p->ifaces[i];
        if (ifc->declared_eps > 0 && ifc->n_eps == 0) {
            add_note(p, USBI_NOTE_INFO, "EP_MISSING", "Interface declares endpoints not readable");
            break;
        }
        if (ifc->declared_eps == 0 && ifc->n_eps == 0 &&
            (ifc->iface_class == 0x03 || ifc->iface_class == 0x08)) {
            add_note(p, USBI_NOTE_WARN, "ZERO_EP", "HID or storage interface has zero endpoints");
            break;
        }
    }
}

/* ---- Binary descriptor parser ---- */

int usbi_parse_raw_descriptors(const uint8_t *buf, size_t len, usbi_profile_t *p)
{
    if (!buf || len < 2 || !p)
        return -1;
    int seen_any = 0;
    usbi_iface_t *cur = NULL;
    size_t off = 0;

    while (off + 2 <= len) {
        uint8_t dlen = buf[off];
        uint8_t dtype = buf[off + 1];
        if (dlen < 2 || off + dlen > len)
            break;

        if (dtype == USB_DESC_DEVICE && dlen >= 18) {
            uint16_t bcd_usb = (uint16_t)(buf[off + 2] | (buf[off + 3] << 8));
            snprintf(p->usb_version, sizeof p->usb_version, "%x.%02x",
                     (unsigned)(bcd_usb >> 8), (unsigned)(bcd_usb & 0xff));
            p->dev_class    = buf[off + 4];
            p->dev_subclass = buf[off + 5];
            p->dev_protocol = buf[off + 6];
            p->vid          = (uint16_t)(buf[off + 8]  | (buf[off + 9]  << 8));
            p->pid          = (uint16_t)(buf[off + 10] | (buf[off + 11] << 8));
            p->bcd_device   = (uint16_t)(buf[off + 12] | (buf[off + 13] << 8));
            p->num_configs  = buf[off + 17];
            seen_any = 1;
        } else if (dtype == USB_DESC_CONFIG && dlen >= 9) {
            if (!p->declared_ifaces)
                p->declared_ifaces = buf[off + 4];
            if (!p->config_value)
                p->config_value = buf[off + 5];
            if (!p->max_power[0]) {
                unsigned ma = (unsigned)buf[off + 8] * 2u;
                snprintf(p->max_power, sizeof p->max_power, "%umA", ma);
            }
            seen_any = 1;
        } else if (dtype == USB_DESC_INTERFACE && dlen >= 9) {
            if (p->n_ifaces < USBI_MAX_IFACES) {
                cur = &p->ifaces[p->n_ifaces++];
                memset(cur, 0, sizeof *cur);
                cur->number       = buf[off + 2];
                cur->alt_setting  = buf[off + 3];
                cur->declared_eps = buf[off + 4];
                cur->iface_class  = buf[off + 5];
                cur->subclass     = buf[off + 6];
                cur->protocol     = buf[off + 7];
                seen_any = 1;
            } else {
                cur = NULL;
            }
        } else if (dtype == USB_DESC_ENDPOINT && dlen >= 7 && cur) {
            if (cur->n_eps < USBI_MAX_EPS) {
                usbi_endpoint_t *ep = &cur->eps[cur->n_eps++];
                memset(ep, 0, sizeof *ep);
                ep->address         = buf[off + 2];
                ep->attributes      = buf[off + 3];
                ep->max_packet_size = (uint16_t)((buf[off + 4] | (buf[off + 5] << 8)) & 0x07ff);
                ep->interval        = buf[off + 6];
                ep->transfer_type   = (uint8_t)(ep->attributes & 0x03);
                ep->is_in           = (uint8_t)((ep->address & 0x80) != 0);
                seen_any = 1;
            }
        }
        off += dlen;
    }

    if (!seen_any)
        return -1;
    p->valid = 1;
    return 0;
}

/* ---- Sysfs descriptor collection ---- */

static int cmp_iface(const void *a, const void *b)
{
    const usbi_iface_t *x = (const usbi_iface_t *)a;
    const usbi_iface_t *y = (const usbi_iface_t *)b;
    if (x->number != y->number)
        return (int)x->number - (int)y->number;
    return (int)x->alt_setting - (int)y->alt_setting;
}

static int cmp_ep(const void *a, const void *b)
{
    const usbi_endpoint_t *x = (const usbi_endpoint_t *)a;
    const usbi_endpoint_t *y = (const usbi_endpoint_t *)b;
    return (int)x->address - (int)y->address;
}

static void collect_endpoints(const char *iface_dir, usbi_iface_t *ifc)
{
    DIR *d = opendir(iface_dir);
    if (!d)
        return;
    struct dirent *de;
    while ((de = readdir(d)) != NULL && ifc->n_eps < USBI_MAX_EPS) {
        if (strncmp(de->d_name, "ep_", 3) != 0)
            continue;
        char p[384];
        unsigned long v = 0;
        usbi_endpoint_t *ep = &ifc->eps[ifc->n_eps];
        memset(ep, 0, sizeof *ep);

        snprintf(p, sizeof p, "%s/%s/bEndpointAddress", iface_dir, de->d_name);
        if (read_hex_file(p, &v) != 0)
            continue;
        ep->address = (uint8_t)v;
        ep->is_in   = (uint8_t)((ep->address & 0x80) != 0);

        snprintf(p, sizeof p, "%s/%s/bmAttributes", iface_dir, de->d_name);
        if (read_hex_file(p, &v) == 0) {
            ep->attributes    = (uint8_t)v;
            ep->transfer_type = (uint8_t)(v & 0x03);
        }
        snprintf(p, sizeof p, "%s/%s/wMaxPacketSize", iface_dir, de->d_name);
        if (read_hex_file(p, &v) == 0)
            ep->max_packet_size = (uint16_t)(v & 0x07ff);

        snprintf(p, sizeof p, "%s/%s/bInterval", iface_dir, de->d_name);
        if (read_hex_file(p, &v) == 0)
            ep->interval = (uint8_t)v;

        ifc->n_eps++;
    }
    closedir(d);
    if (ifc->n_eps > 1)
        qsort(ifc->eps, (size_t)ifc->n_eps, sizeof ifc->eps[0], cmp_ep);
}

static void collect_interfaces(const char *usb_dir, const char *sys_id, usbi_profile_t *out)
{
    DIR *d = opendir(usb_dir);
    if (!d)
        return;
    size_t idlen = strlen(sys_id);
    struct dirent *de;
    while ((de = readdir(d)) != NULL && out->n_ifaces < USBI_MAX_IFACES) {
        if (strncmp(de->d_name, sys_id, idlen) != 0 || de->d_name[idlen] != ':')
            continue;
        char idir[384], p[448];
        unsigned long v = 0;
        snprintf(idir, sizeof idir, "%s/%s", usb_dir, de->d_name);

        usbi_iface_t *ifc = &out->ifaces[out->n_ifaces];
        memset(ifc, 0, sizeof *ifc);

        snprintf(p, sizeof p, "%s/bInterfaceClass", idir);
        if (read_hex_file(p, &v) != 0)
            continue;
        ifc->iface_class = (uint8_t)v;

        snprintf(p, sizeof p, "%s/bInterfaceNumber", idir);
        if (read_hex_file(p, &v) == 0)
            ifc->number = (uint8_t)v;
        snprintf(p, sizeof p, "%s/bAlternateSetting", idir);
        if (read_hex_file(p, &v) == 0)
            ifc->alt_setting = (uint8_t)v;
        snprintf(p, sizeof p, "%s/bInterfaceSubClass", idir);
        if (read_hex_file(p, &v) == 0)
            ifc->subclass = (uint8_t)v;
        snprintf(p, sizeof p, "%s/bInterfaceProtocol", idir);
        if (read_hex_file(p, &v) == 0)
            ifc->protocol = (uint8_t)v;
        snprintf(p, sizeof p, "%s/bNumEndpoints", idir);
        if (read_hex_file(p, &v) == 0)
            ifc->declared_eps = (uint8_t)v;
        snprintf(p, sizeof p, "%s/interface", idir);
        read_first_line(p, ifc->name, sizeof ifc->name);

        collect_endpoints(idir, ifc);
        out->n_ifaces++;
    }
    closedir(d);
    if (out->n_ifaces > 1)
        qsort(out->ifaces, (size_t)out->n_ifaces, sizeof out->ifaces[0], cmp_iface);
}

int usbi_collect_sysfs(const char *root, const char *sys_id, usbi_profile_t *out)
{
    if (!sys_id || !sys_id[0] || !out)
        return -1;
    memset(out, 0, sizeof *out);

    char usb_dir[320], dev_dir[384], p[448];
    join_path(usb_dir, sizeof usb_dir, root, "/sys/bus/usb/devices");
    snprintf(dev_dir, sizeof dev_dir, "%s/%s", usb_dir, sys_id);

    struct stat st;
    if (stat(dev_dir, &st) != 0)
        return -1;

    snprintf(out->sys_id, sizeof out->sys_id, "%s", sys_id);
    unsigned long v = 0;

    snprintf(p, sizeof p, "%s/idVendor", dev_dir);
    int vid_ok = read_hex_file(p, &v) == 0;
    if (vid_ok)
        out->vid = (uint16_t)v;

    snprintf(p, sizeof p, "%s/idProduct", dev_dir);
    if (read_hex_file(p, &v) == 0)
        out->pid = (uint16_t)v;

    snprintf(p, sizeof p, "%s/bcdDevice", dev_dir);
    if (read_hex_file(p, &v) == 0)
        out->bcd_device = (uint16_t)v;

    snprintf(p, sizeof p, "%s/bDeviceClass", dev_dir);
    if (read_hex_file(p, &v) == 0)
        out->dev_class = (uint8_t)v;

    snprintf(p, sizeof p, "%s/bDeviceSubClass", dev_dir);
    if (read_hex_file(p, &v) == 0)
        out->dev_subclass = (uint8_t)v;

    snprintf(p, sizeof p, "%s/bDeviceProtocol", dev_dir);
    if (read_hex_file(p, &v) == 0)
        out->dev_protocol = (uint8_t)v;

    snprintf(p, sizeof p, "%s/bNumConfigurations", dev_dir);
    if (read_dec_file(p, &v) == 0)
        out->num_configs = (uint8_t)v;

    snprintf(p, sizeof p, "%s/bConfigurationValue", dev_dir);
    if (read_dec_file(p, &v) == 0)
        out->config_value = (uint8_t)v;

    snprintf(p, sizeof p, "%s/bNumInterfaces", dev_dir);
    if (read_dec_file(p, &v) == 0)
        out->declared_ifaces = (uint8_t)v;

    snprintf(p, sizeof p, "%s/busnum", dev_dir);
    if (read_dec_file(p, &v) == 0)
        out->busnum = (int)v;

    snprintf(p, sizeof p, "%s/devnum", dev_dir);
    if (read_dec_file(p, &v) == 0)
        out->devnum = (int)v;

    snprintf(p, sizeof p, "%s/version", dev_dir);
    read_first_line(p, out->usb_version, sizeof out->usb_version);

    snprintf(p, sizeof p, "%s/speed", dev_dir);
    read_first_line(p, out->speed, sizeof out->speed);

    snprintf(p, sizeof p, "%s/manufacturer", dev_dir);
    read_first_line(p, out->manufacturer, sizeof out->manufacturer);

    snprintf(p, sizeof p, "%s/product", dev_dir);
    read_first_line(p, out->product, sizeof out->product);

    snprintf(p, sizeof p, "%s/serial", dev_dir);
    read_first_line(p, out->serial, sizeof out->serial);

    snprintf(p, sizeof p, "%s/bMaxPower", dev_dir);
    read_first_line(p, out->max_power, sizeof out->max_power);

    collect_interfaces(usb_dir, sys_id, out);

    /* If the directory vanished mid-scan, mark as partial read. */
    if (stat(dev_dir, &st) != 0)
        out->removed_mid_scan = 1;

    out->valid = 1;
    usbi_classify_profile(out);
    usbi_analyze_profile(out);
    return 0;
}

/* ---- Event monitor ---- */

void usbi_init(usbi_monitor_t *m, const char *root)
{
    if (!m)
        return;
    memset(m, 0, sizeof *m);
    m->uevent_fd = -1;
    if (root && root[0])
        snprintf(m->root, sizeof m->root, "%s", root);
}

int usbi_open_uevent(usbi_monitor_t *m)
{
    if (!m)
        return -1;
#ifdef __linux__
    if (m->uevent_fd >= 0)
        return m->uevent_fd;
    int fd = socket(PF_NETLINK, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, NETLINK_KOBJECT_UEVENT);
    if (fd < 0)
        return -1;
    struct sockaddr_nl sa;
    memset(&sa, 0, sizeof sa);
    sa.nl_family = AF_NETLINK;
    sa.nl_pid    = (uint32_t)getpid();
    sa.nl_groups = 1;
    if (bind(fd, (struct sockaddr *)&sa, sizeof sa) < 0) {
        close(fd);
        return -1;
    }
    m->uevent_fd = fd;
    return fd;
#else
    return -1;
#endif
}

void usbi_close(usbi_monitor_t *m)
{
    if (!m)
        return;
    if (m->uevent_fd >= 0) {
        close(m->uevent_fd);
        m->uevent_fd = -1;
    }
}

int usbi_fd(const usbi_monitor_t *m)
{
    return m ? m->uevent_fd : -1;
}

static void drain_uevent(usbi_monitor_t *m)
{
#ifdef __linux__
    if (m->uevent_fd < 0)
        return;
    char buf[2048];
    while (recv(m->uevent_fd, buf, sizeof buf, 0) > 0)
        ;
#else
    (void)m;
#endif
}

static int find_id(char list[USBI_MAX_DEVICES][32], int n, const char *id)
{
    for (int i = 0; i < n; i++) {
        if (strcmp(list[i], id) == 0)
            return i;
    }
    return -1;
}

static int cmp_str32(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

void usbi_clear_profile(usbi_monitor_t *m)
{
    if (!m)
        return;
    m->has_profile = 0;
    m->active_id[0] = '\0';
    memset(&m->profile, 0, sizeof m->profile);
}

int usbi_has_active(const usbi_monitor_t *m)
{
    return m && m->has_profile && m->profile.valid;
}

static void diag_add_iface(usbi_profile_t *out, uint8_t num, const char *label, const char *val)
{
    if (out->n_ifaces >= USBI_MAX_IFACES)
        return;
    usbi_iface_t *ifc = &out->ifaces[out->n_ifaces++];
    ifc->number = num;
    snprintf(ifc->name, sizeof ifc->name, "%s: %s", label, val && val[0] ? val : "?");
}

static void diag_add_note(usbi_profile_t *out, usbi_severity_t sev, const char *code, const char *text)
{
    if (out->n_notes >= USBI_MAX_NOTES)
        return;
    usbi_note_t *n = &out->notes[out->n_notes++];
    n->severity = sev;
    snprintf(n->code, sizeof n->code, "%s", code);
    snprintf(n->text, sizeof n->text, "%s", text);
}

static void diag_parse_row(usbi_profile_t *out, const char *val)
{
    if (out->n_diag_rows >= USBI_MAX_DIAG_ROWS || !val || !val[0])
        return;
    const char *p1 = strchr(val, '|');
    if (!p1)
        return;
    const char *p2 = strchr(p1 + 1, '|');
    if (!p2)
        return;

    usbi_diag_row_t *r = &out->diag_rows[out->n_diag_rows++];
    size_t lcat = (size_t)(p1 - val);
    size_t llbl = (size_t)(p2 - (p1 + 1));
    if (lcat >= sizeof r->cat) lcat = sizeof r->cat - 1;
    if (llbl >= sizeof r->label) llbl = sizeof r->label - 1;
    memcpy(r->cat, val, lcat);
    r->cat[lcat] = '\0';
    memcpy(r->label, p1 + 1, llbl);
    r->label[llbl] = '\0';
    snprintf(r->value, sizeof r->value, "%s", p2 + 1);
}

static int diag_parse_note(usbi_profile_t *out, const char *val)
{
    if (!val || !val[0])
        return 0;
    const char *p1 = strchr(val, '|');
    if (!p1)
        return 0;
    const char *p2 = strchr(p1 + 1, '|');
    if (!p2)
        return 0;

    usbi_severity_t sev = (strncmp(val, "WARN", 4) == 0 && (size_t)(p1 - val) == 4)
                          ? USBI_NOTE_WARN : USBI_NOTE_INFO;
    char code[20];
    size_t lcode = (size_t)(p2 - (p1 + 1));
    if (lcode >= sizeof code) lcode = sizeof code - 1;
    memcpy(code, p1 + 1, lcode);
    code[lcode] = '\0';
    diag_add_note(out, sev, code, p2 + 1);
    return 1;
}

int usbi_load_host_diag(const char *path, usbi_profile_t *out)
{
    if (!path || !out)
        return -1;
    FILE *f = fopen(path, "r");
    if (!f)
        return -1;

    memset(out, 0, sizeof *out);
    char ram[32] = "", disk[32] = "", ip[32] = "", usb[32] = "", when[32] = "";
    char line[256];
    int got_any = 0;
    int got_note = 0;

    while (fgets(line, sizeof line, f)) {
        trim_line(line);
        if (!line[0] || line[0] == '#')
            continue;
        char *eq = strchr(line, '=');
        if (!eq)
            continue;
        *eq = '\0';
        const char *k = line;
        const char *v = eq + 1;
        got_any = 1;
        if (strcmp(k, "host") == 0)
            snprintf(out->manufacturer, sizeof out->manufacturer, "%s", v);
        else if (strcmp(k, "os") == 0)
            snprintf(out->product, sizeof out->product, "%s", v);
        else if (strcmp(k, "arch") == 0)
            snprintf(out->serial, sizeof out->serial, "%s", v);
        else if (strcmp(k, "cpu") == 0)
            snprintf(out->speed, sizeof out->speed, "%s", v);
        else if (strcmp(k, "battery") == 0)
            snprintf(out->max_power, sizeof out->max_power, "%s", v);
        else if (strcmp(k, "kernel") == 0)
            snprintf(out->usb_version, sizeof out->usb_version, "%s", v);
        else if (strcmp(k, "ram") == 0)
            snprintf(ram, sizeof ram, "%s", v);
        else if (strcmp(k, "disk") == 0)
            snprintf(disk, sizeof disk, "%s", v);
        else if (strcmp(k, "ip") == 0)
            snprintf(ip, sizeof ip, "%s", v);
        else if (strcmp(k, "usb") == 0)
            snprintf(usb, sizeof usb, "%s", v);
        else if (strcmp(k, "time") == 0)
            snprintf(when, sizeof when, "%s", v);
        else if (strcmp(k, "level") == 0)
            snprintf(out->diag_level, sizeof out->diag_level, "%s", v);
        else if (strcmp(k, "cats") == 0)
            snprintf(out->diag_cats, sizeof out->diag_cats, "%s", v);
        else if (strcmp(k, "redacted") == 0)
            out->diag_redacted = (atoi(v) != 0);
        else if (strcmp(k, "row") == 0)
            diag_parse_row(out, v);
        else if (strcmp(k, "note") == 0)
            got_note |= diag_parse_note(out, v);
    }
    fclose(f);
    if (!got_any)
        return -1;

    out->valid = 1;
    out->is_host_diag = 1;
    snprintf(out->sys_id, sizeof out->sys_id, "%s", "adb-host");
    snprintf(out->caps_text, sizeof out->caps_text, "%s%s%s",
             ram[0] ? ram : "RAM ?",
             disk[0] ? " · " : "",
             disk[0] ? disk : "");
    out->num_configs = 1;
    diag_add_iface(out, 0, "RAM", ram);
    diag_add_iface(out, 1, "DISK", disk);
    diag_add_iface(out, 2, "IP", ip);
    diag_add_iface(out, 3, "USB", usb);
    if (when[0])
        diag_add_iface(out, 4, "TIME", when);
    out->declared_ifaces = (uint8_t)out->n_ifaces;

    if (!got_note) {
        diag_add_note(out, USBI_NOTE_INFO, "ADB_HOST_DIAG",
                      "Diagnostics pushed by laptop companion over ADB.");
        if (out->max_power[0] && isdigit((unsigned char)out->max_power[0])) {
            int pct = atoi(out->max_power);
            if (pct > 0 && pct < 20) {
                diag_add_note(out, USBI_NOTE_WARN, "LOW_BATTERY",
                              "Laptop battery reported below 20%.");
            }
        }
    }
    return 0;
}

static int is_host_diag_active(const usbi_monitor_t *m)
{
    return m->has_profile && m->profile.is_host_diag &&
           strcmp(m->active_id, "adb-host") == 0;
}

static int is_gadget_active(const usbi_monitor_t *m)
{
    return m->has_profile && m->profile.is_gadget &&
           strcmp(m->active_id, "gadget-host") == 0;
}

static int gadget_state_live(const char *st)
{
    if (!st || !st[0])
        return 0;
    return strcmp(st, "configured") == 0 ||
           strcmp(st, "addressed") == 0 ||
           strcmp(st, "attached") == 0 ||
           strcmp(st, "suspended") == 0 ||
           strcmp(st, "powered") == 0;
}

int usbi_collect_gadget(const char *root, usbi_profile_t *out)
{
    if (!out)
        return -1;
    memset(out, 0, sizeof *out);

    char udc_dir[320];
    join_path(udc_dir, sizeof udc_dir, root, "/sys/class/udc");
    DIR *d = opendir(udc_dir);
    if (!d)
        return -1;

    char udc_name[64] = "";
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.')
            continue;
        snprintf(udc_name, sizeof udc_name, "%s", de->d_name);
        break;
    }
    closedir(d);
    if (!udc_name[0])
        return -1;

    char p[448], state[32] = "", cur_spd[32] = "", max_spd[32] = "", func[48] = "";
    snprintf(p, sizeof p, "%s/%s/state", udc_dir, udc_name);
    if (read_first_line(p, state, sizeof state) != 0 || !gadget_state_live(state))
        return -1;

    snprintf(p, sizeof p, "%s/%s/current_speed", udc_dir, udc_name);
    read_first_line(p, cur_spd, sizeof cur_spd);

    snprintf(p, sizeof p, "%s/%s/maximum_speed", udc_dir, udc_name);
    read_first_line(p, max_spd, sizeof max_spd);

    snprintf(p, sizeof p, "%s/%s/function", udc_dir, udc_name);
    read_first_line(p, func, sizeof func);

    char bat_stat[32] = "", bat_cap[16] = "", usb_online[8] = "";
    join_path(p, sizeof p, root, "/sys/class/power_supply/battery/status");
    read_first_line(p, bat_stat, sizeof bat_stat);
    join_path(p, sizeof p, root, "/sys/class/power_supply/battery/capacity");
    read_first_line(p, bat_cap, sizeof bat_cap);
    join_path(p, sizeof p, root, "/sys/class/power_supply/usb/online");
    read_first_line(p, usb_online, sizeof usb_online);

    out->valid = 1;
    out->is_gadget = 1;
    snprintf(out->sys_id, sizeof out->sys_id, "%s", "gadget-host");
    snprintf(out->manufacturer, sizeof out->manufacturer, "%s", udc_name);
    snprintf(out->product, sizeof out->product, "%s", state);
    snprintf(out->serial, sizeof out->serial, "%s", func[0] ? func : "gadget");
    snprintf(out->speed, sizeof out->speed, "%s", cur_spd[0] ? cur_spd : "?");
    snprintf(out->usb_version, sizeof out->usb_version, "%s", max_spd[0] ? max_spd : "?");
    if (bat_cap[0] && bat_stat[0])
        snprintf(out->max_power, sizeof out->max_power, "%s%% %s", bat_cap, bat_stat);
    else if (bat_cap[0])
        snprintf(out->max_power, sizeof out->max_power, "%s%%", bat_cap);
    else if (bat_stat[0])
        snprintf(out->max_power, sizeof out->max_power, "%s", bat_stat);
    else
        snprintf(out->max_power, sizeof out->max_power, "%s", usb_online[0] == '1' ? "VBUS ON" : "?");

    snprintf(out->caps_text, sizeof out->caps_text, "%s · %s",
             state, cur_spd[0] ? cur_spd : "unknown speed");
    out->num_configs = 1;
    diag_add_iface(out, 0, "UDC", udc_name);
    diag_add_iface(out, 1, "STATE", state);
    diag_add_iface(out, 2, "SPEED", cur_spd[0] ? cur_spd : "?");
    diag_add_iface(out, 3, "FUNC", func[0] ? func : "none");
    if (usb_online[0])
        diag_add_iface(out, 4, "VBUS", usb_online[0] == '1' ? "online" : "offline");
    out->declared_ifaces = (uint8_t)out->n_ifaces;

    diag_add_note(out, USBI_NOTE_INFO, "GADGET_MODE",
                  "V1 is in USB gadget mode; passive link telemetry only.");
    diag_add_note(out, USBI_NOTE_INFO, "NO_HOST_READ",
                  "Host OS internals require ADB companion or HID demo.");
    return 0;
}

usbi_event_t usbi_poll(usbi_monitor_t *m)
{
    if (!m)
        return USBI_EVT_NONE;
    drain_uevent(m);

    char usb_dir[320];
    join_path(usb_dir, sizeof usb_dir, m->root, "/sys/bus/usb/devices");

    char cur[USBI_MAX_DEVICES][32];
    int n_cur = 0;
    DIR *d = opendir(usb_dir);
    if (d) {
        struct dirent *de;
        while ((de = readdir(d)) != NULL && n_cur < USBI_MAX_DEVICES) {
            if (!is_device_entry(de->d_name))
                continue;
            snprintf(cur[n_cur++], sizeof cur[0], "%s", de->d_name);
        }
        closedir(d);
    }
    if (n_cur > 1)
        qsort(cur, (size_t)n_cur, sizeof cur[0], cmp_str32);

    /* Find first newly connected device not in known[]. */
    int new_idx = -1;
    for (int i = 0; i < n_cur; i++) {
        if (find_id(m->known, m->n_known, cur[i]) < 0) {
            new_idx = i;
            break;
        }
    }

    int active_gone = m->active_id[0] && !is_host_diag_active(m) &&
                      !is_gadget_active(m) &&
                      find_id(cur, n_cur, m->active_id) < 0;

    /* Update known list to match current sysfs snapshot (deduplicating). */
    m->n_known = n_cur;
    for (int i = 0; i < n_cur; i++)
        snprintf(m->known[i], sizeof m->known[0], "%s", cur[i]);

    if (new_idx >= 0) {
        usbi_profile_t prof;
        if (usbi_collect_sysfs(m->root, cur[new_idx], &prof) == 0 && !prof.removed_mid_scan) {
            m->profile = prof;
            m->has_profile = 1;
            snprintf(m->active_id, sizeof m->active_id, "%s", cur[new_idx]);
            m->gen++;
            return USBI_EVT_CONNECTED;
        }
        /* Device disappeared mid-scan: drop it cleanly so no stale report shows. */
        if (active_gone) {
            usbi_clear_profile(m);
            m->gen++;
            return USBI_EVT_DISCONNECTED;
        }
        return USBI_EVT_NONE;
    }

    if (active_gone) {
        usbi_clear_profile(m);
        m->gen++;
        return USBI_EVT_DISCONNECTED;
    }

    /* No physical USB peripheral active: check ADB laptop diag report. */
    if (n_cur == 0) {
        char diag_path[320];
        join_path(diag_path, sizeof diag_path, m->root, "/tmp/v1_laptop_diag.txt");
        struct stat st;
        if (stat(diag_path, &st) == 0 && st.st_size > 0) {
            long mt = (long)st.st_mtime;
            size_t sz = (size_t)st.st_size;
            if (!is_host_diag_active(m) || mt != m->diag_mtime || sz != m->diag_size) {
                usbi_profile_t prof;
                if (usbi_load_host_diag(diag_path, &prof) == 0) {
                    m->profile = prof;
                    m->has_profile = 1;
                    m->diag_mtime = mt;
                    m->diag_size = sz;
                    snprintf(m->active_id, sizeof m->active_id, "%s", "adb-host");
                    m->gen++;
                    return USBI_EVT_CONNECTED;
                }
            }
            if (is_host_diag_active(m))
                return USBI_EVT_NONE;
        } else if (is_host_diag_active(m)) {
            m->diag_mtime = 0;
            m->diag_size = 0;
            usbi_clear_profile(m);
            m->gen++;
            return USBI_EVT_DISCONNECTED;
        }

        /* Fallback: passive USB gadget-mode telemetry (state, speed, charging). */
        usbi_profile_t gprof;
        if (usbi_collect_gadget(m->root, &gprof) == 0) {
            if (!is_gadget_active(m)) {
                m->profile = gprof;
                m->has_profile = 1;
                snprintf(m->active_id, sizeof m->active_id, "%s", "gadget-host");
                m->gen++;
                return USBI_EVT_CONNECTED;
            }
            /* Refresh telemetry in place without re-opening a dismissed overlay. */
            m->profile = gprof;
        } else if (is_gadget_active(m)) {
            usbi_clear_profile(m);
            m->gen++;
            return USBI_EVT_DISCONNECTED;
        }
    }

    return USBI_EVT_NONE;
}
