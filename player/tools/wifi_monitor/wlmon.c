/* wlmon: freestanding MIPS o32 tool that drives the Broadcom/Cypress
 * (cywdhd) Wi-Fi driver through the wl ioctl path, the same path the `wl`
 * utility uses. No libc, no iw. Built on the host, pushed to the V1.
 *
 *   wlmon get              print WLC_GET_MONITOR for wlan0
 *   wlmon set 0|1          WLC_SET_MONITOR for wlan0
 *   wlmon sniff N          monitor on, count raw frames until N seen, monitor off
 *
 * Build (host): see build.sh next to this file.
 */
#define SYS_ioctl 4054
#define SYS_socket 4183
#define SYS_recvfrom 4176
#define SYS_read 4003
#define SYS_write 4004
#define SYS_fcntl 4055
#define SYS_exit 4001
#define SYS_close 4006

#define SIOCDEVPRIVATE 0x89F0
#define WLC_GET_MONITOR 107
#define WLC_SET_MONITOR 108
#define IFNAME "wlan0"

typedef unsigned int u32;
typedef unsigned char u8;

struct wl_ioctl {               /* wlioctl.h layout, 32-bit */
    u32 cmd;
    void *buf;
    u32 len;
    u8 set;
    u32 used;
    u32 needed;
};

static long sys6(long n, long a, long b, long c, long d, long e, long f)
{
    register long v0 __asm__("$2") = n;
    register long a0 __asm__("$4") = a;
    register long a1 __asm__("$5") = b;
    register long a2 __asm__("$6") = c;
    register long a3 __asm__("$7") = d;
    (void)e;
    (void)f;
    __asm__ volatile("syscall"
                     : "+r"(v0), "+r"(a3)
                     : "r"(a0), "r"(a1), "r"(a2)
                     : "$1", "$8", "$9", "$10", "$11", "$12", "$13", "$14",
                       "$15", "$24", "$25", "hi", "lo", "memory");
    return a3 ? -v0 : v0;
}

static void out(const char *s)
{
    int n = 0;
    while (s[n])
        n++;
    sys6(SYS_write, 1, (long)s, n, 0, 0, 0);
}

static void outnum(long v)
{
    char b[16];
    int i = 15, neg = v < 0;
    unsigned long u = neg ? (unsigned long)(-v) : (unsigned long)v;
    b[i] = 0;
    do {
        b[--i] = (char)('0' + u % 10);
        u /= 10;
    } while (u);
    if (neg)
        b[--i] = '-';
    out(&b[i]);
}

static int streq(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

/* SIOCDEVPRIVATE with a wl_ioctl, returns the driver's result or <0. */
static long wl_ioc(int fd, u32 cmd, void *buf, u32 len, u8 set)
{
    struct wl_ioctl ioc;
    u8 ifr[40] __attribute__((aligned(8)));
    const char *p = IFNAME;
    int i;
    for (i = 0; i < 40; i++)
        ifr[i] = 0;
    for (i = 0; p[i] && i < 15; i++)
        ifr[i] = (u8)p[i];
    ioc.cmd = cmd;
    ioc.buf = buf;
    ioc.len = len;
    ioc.set = set;
    ioc.used = 0;
    ioc.needed = 0;
    *(void **)&ifr[16] = &ioc;
    return sys6(SYS_ioctl, fd, SIOCDEVPRIVATE, (long)ifr, 0, 0, 0);
}

static long wl_get_int(int fd, u32 cmd, int *val, long *rc)
{
    *val = 0;
    *rc = wl_ioc(fd, cmd, val, 4, 0);
    return *val;
}

void main_c(long *sp)
{
    int argc = (int)sp[0];
    char **argv = (char **)&sp[1];
    int fd;
    int val = 0;
    long rc;

    if (argc < 2) {
        out("usage: wlmon get | set 0|1 | sniff N\n");
        sys6(SYS_exit, 2, 0, 0, 0, 0, 0);
    }

    fd = (int)sys6(SYS_socket, 2, 1, 0, 0, 0, 0); /* AF_INET, SOCK_DGRAM (1 on MIPS) */
    if (fd < 0) {
        out("socket failed\n");
        sys6(SYS_exit, 1, 0, 0, 0, 0, 0);
    }

    if (streq(argv[1], "get")) {
        wl_get_int(fd, WLC_GET_MONITOR, &val, &rc);
        out("rc=");
        outnum(rc);
        out(" monitor=");
        outnum(val);
        out("\n");
    } else if (streq(argv[1], "set") && argc >= 3) {
        val = argv[2][0] == '1';
        rc = wl_ioc(fd, WLC_SET_MONITOR, &val, 4, 1);
        out("set rc=");
        outnum(rc);
        out("\n");
        wl_get_int(fd, WLC_GET_MONITOR, &val, &rc);
        out("monitor now=");
        outnum(val);
        out("\n");
    } else if (streq(argv[1], "sniff") && argc >= 3) {
        /* monitor on, raw AF_PACKET on all frames, count what arrives */
        u8 buf[256] __attribute__((aligned(8)));
        long n, got = 0, spins = 0, shown = 0;
        long want = 0;
        const char *p = argv[2];
        while (*p >= '0' && *p <= '9')
            want = want * 10 + (*p++ - '0');
        val = 1;
        rc = wl_ioc(fd, WLC_SET_MONITOR, &val, 4, 1);
        int ps = (int)sys6(SYS_socket, 17, 3, 0x0300, 0, 0, 0); /* AF_PACKET, SOCK_RAW, ETH_P_ALL */
        if (ps < 0) {
            out("packet socket failed\n");
        } else {
            sys6(SYS_fcntl, ps, 4, 0x80, 0, 0, 0); /* O_NONBLOCK */
            while (spins < 20000000L && got < want) {
                spins++;
                n = sys6(SYS_read, ps, (long)buf, 256, 0, 0, 0);
                if (n > 0) {
                    got++;
                    if (shown < 3) {
                        out("frame len=");
                        outnum(n);
                        out(" head=");
                        for (int i = 0; i < 12 && i < n; i++) {
                            static const char h[] = "0123456789abcdef";
                            char c[3] = {h[buf[i] >> 4], h[buf[i] & 15], 0};
                            out(c);
                        }
                        out("\n");
                        shown++;
                    }
                }
            }
            sys6(SYS_close, ps, 0, 0, 0, 0, 0);
        }
        out("frames=");
        outnum(got);
        out(" spins=");
        outnum(spins);
        out("\n");
        val = 0;
        rc = wl_ioc(fd, WLC_SET_MONITOR, &val, 4, 1);
        out("monitor restored rc=");
        outnum(rc);
        out("\n");
    } else {
        out("unknown command\n");
    }
    sys6(SYS_close, fd, 0, 0, 0, 0, 0);
    sys6(SYS_exit, 0, 0, 0, 0, 0, 0);
}

__asm__(".globl _start\n"
        "_start:\n"
        "  move $4, $sp\n"
        "  addiu $sp, $sp, -16\n"
        "  jal main_c\n"
        "  nop\n");
