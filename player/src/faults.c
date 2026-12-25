#include "faults.h"

#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <fcntl.h>
#include <unistd.h>

#include "audio.h"
#include "engine.h"
#include "settings.h"

#define EVERY_MS 10000             /* at most one line in this time */
#define MAX_BYTES (32 * 1024)

static char path[1024];
static long last;
static unsigned seen_under, seen_err, seen_dry, seen_bits;

static void add(const char *what)
{
    struct stat sb;
    if (stat(path, &sb) == 0 && sb.st_size > MAX_BYTES) {
        char old[1024];
        settings_path(old, sizeof old, "faults.old");
        rename(path, old);
    }
    FILE *f = fopen(path, "a");
    if (!f)
        return;
    char when[32] = "?";
    time_t t = time(NULL);
    struct tm tm;
    if (localtime_r(&t, &tm))
        strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", &tm);
    fprintf(f, "%s %s\n", when, what);
    fclose(f);
}

/* Only calls that are safe in a signal handler. */
static void on_crash(int sig)
{
    char line[] = "crash: signal 00\n";
    line[14] = (char)('0' + sig / 10 % 10);
    line[15] = (char)('0' + sig % 10);
    int fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd >= 0) {
        ssize_t n = write(fd, line, sizeof line - 1);
        (void)n;
        fsync(fd);
        close(fd);
    }
    signal(sig, SIG_DFL);
    raise(sig);
}

void faults_init(void)
{
    static const int sigs[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT};
    settings_path(path, sizeof path, "faults.log");
    for (unsigned i = 0; i < sizeof sigs / sizeof sigs[0]; i++)
        signal(sigs[i], on_crash);
}

void faults_tick(long now_ms)
{
    if (!path[0] || now_ms - last < EVERY_MS)
        return;
    last = now_ms;
    audio_stats_t s;
    audio_get_stats(&s);
    unsigned dry = engine_starved();
    char line[160];
    if (s.bits && s.bits != seen_bits) {
        snprintf(line, sizeof line, "output: %u-bit at %u Hz", s.bits, s.rate);
        /* 24-bit is the plan; only the first line and a change matter. */
        add(line);
        seen_bits = s.bits;
    }
    if (s.underruns == seen_under && s.errors == seen_err && dry == seen_dry)
        return;
    snprintf(line, sizeof line, "sound: %u breaks, %u output errors, card too slow %u times (%u Hz, at %llu s)",
             s.underruns - seen_under, s.errors - seen_err, dry - seen_dry, s.rate,
             engine_elapsed_ms() / 1000);
    add(line);
    seen_under = s.underruns;
    seen_err = s.errors;
    seen_dry = dry;
}
