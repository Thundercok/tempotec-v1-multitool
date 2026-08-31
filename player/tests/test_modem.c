/* Audio FSK modem: CRC, SECDED Hamming, and modulate -> demodulate round
 * trips through clean, offset, attenuated, noisy and corrupted channels. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "modem.h"

static int fails;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        fails++;
}

static unsigned rng = 0x1234567u;
static int noise(int amp)
{
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return (int)(rng % (unsigned)(2 * amp + 1)) - amp;
}

/* Overwrites one symbol with a pure tone on an exact FFT bin. Used to force a
 * deterministic hard-bit decision: write the mark bin for a 1, the space bin
 * for a 0, or an off-bin tone (neither mark nor space) to wreck the symbol. */
static void write_tone(int16_t *mono, unsigned sym_index, int bin, int amp)
{
    unsigned s = sym_index * MODEM_SYM;
    for (int n = 0; n < MODEM_SYM; n++)
        mono[s + (unsigned)n] = (int16_t)lrint(amp * cos(2 * M_PI * bin * n / MODEM_SYM));
}

/* Modulate, take the left channel, optionally prepend `pre` samples of noise,
 * append `post`. Returns the mono buffer (malloc'd) and its length in *n. */
static int16_t *make_mono(const modem_cfg_t *c, const uint8_t *data, unsigned len,
                          unsigned pre, unsigned post, unsigned *n)
{
    unsigned frames = modem_frame_frames(len);
    int16_t *st = malloc((size_t)frames * 2 * sizeof *st);
    unsigned got = modem_modulate(c, data, len, st, frames);
    if (got != frames) { free(st); *n = 0; return NULL; }
    *n = pre + frames + post;
    int16_t *mono = calloc(*n, sizeof *mono);
    for (unsigned i = 0; i < pre; i++)
        mono[i] = (int16_t)noise(40);
    for (unsigned i = 0; i < frames; i++)
        mono[pre + i] = st[i * 2];
    for (unsigned i = 0; i < post; i++)
        mono[pre + frames + i] = (int16_t)noise(40);
    free(st);
    return mono;
}

static int roundtrip(const modem_cfg_t *c, const uint8_t *data, unsigned len,
                     unsigned pre, unsigned post, int atten, int noise_amp,
                     modem_rx_t *rx, uint8_t *out, unsigned cap)
{
    unsigned n;
    int16_t *mono = make_mono(c, data, len, pre, post, &n);
    if (!mono)
        return -2;
    if (atten > 1)
        for (unsigned i = 0; i < n; i++)
            mono[i] = (int16_t)(mono[i] / atten);
    if (noise_amp > 0)
        for (unsigned i = 0; i < n; i++) {
            int v = mono[i] + noise(noise_amp);
            mono[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
    int r = modem_demodulate(c, mono, n, out, cap, rx);
    free(mono);
    return r;
}

typedef struct {
    int16_t *dst;
    unsigned pos;
    unsigned cap;
    unsigned calls;
} stream_sink_ctx_t;

static int stream_copy_sink(const int16_t *st, unsigned n, void *ctx)
{
    stream_sink_ctx_t *s = (stream_sink_ctx_t *)ctx;
    if (s->pos + n > s->cap)
        return -1;
    memcpy(s->dst + (size_t)s->pos * 2u, st, (size_t)n * 2u * sizeof *st);
    s->pos += n;
    s->calls++;
    return 0;
}

int main(void)
{
    modem_cfg_t c;
    modem_default_cfg(&c);

    /* CRC16/CCITT known vector: "123456789" -> 0x29B1. */
    check(modem_crc16((const uint8_t *)"123456789", 9) == 0x29B1, "CRC-16/CCITT of 123456789 = 0x29B1");

    /* SECDED Hamming round-trips every nibble, and corrects every single-bit flip. */
    {
        int all_ok = 1, all_corr = 1, all_dbl = 1;
        for (int nib = 0; nib < 16; nib++) {
            uint8_t code = modem_hamming_encode((uint8_t)nib);
            uint8_t back;
            if (modem_hamming_decode(code, &back) != 0 || back != nib)
                all_ok = 0;
            for (int bit = 0; bit < 8; bit++) {
                uint8_t c1 = code ^ (uint8_t)(1u << bit), b1;
                if (modem_hamming_decode(c1, &b1) != 1 || b1 != nib)
                    all_corr = 0;
            }
            /* two-bit flips: detected as uncorrectable (rc -1) for all pairs. */
            for (int i = 0; i < 8; i++)
                for (int j = i + 1; j < 8; j++) {
                    uint8_t c2 = code ^ (uint8_t)(1u << i) ^ (uint8_t)(1u << j), b2;
                    if (modem_hamming_decode(c2, &b2) != -1)
                        all_dbl = 0;
                }
        }
        check(all_ok, "Hamming encodes/decodes every nibble");
        check(all_corr, "Hamming corrects every single-bit flip");
        check(all_dbl, "Hamming detects every double-bit flip");
    }

    uint8_t out[MODEM_MAX_PAYLOAD];
    modem_rx_t rx;

    /* clean round trip */
    {
        const char *msg = "Hello from V1";
        unsigned len = (unsigned)strlen(msg);
        int r = roundtrip(&c, (const uint8_t *)msg, len, 0, 0, 1, 0, &rx, out, sizeof out);
        check(r == (int)len && rx.crc_ok && memcmp(out, msg, len) == 0, "clean round trip");
    }

    /* empty payload */
    {
        int r = roundtrip(&c, NULL, 0, 0, 0, 1, 0, &rx, out, sizeof out);
        check(r == 0 && rx.crc_ok, "empty payload round trip");
    }

    /* all byte values, max payload */
    {
        uint8_t big[MODEM_MAX_PAYLOAD];
        for (int i = 0; i < MODEM_MAX_PAYLOAD; i++)
            big[i] = (uint8_t)(i * 7 + 3);
        int r = roundtrip(&c, big, MODEM_MAX_PAYLOAD, 0, 0, 1, 0, &rx, out, sizeof out);
        check(r == MODEM_MAX_PAYLOAD && rx.crc_ok && memcmp(out, big, MODEM_MAX_PAYLOAD) == 0,
              "max payload (240 bytes) round trip");
    }

    /* leading offset + trailing noise: onset + sync search must still lock */
    {
        const char *msg = "offset test \x01\x02\xff";
        unsigned len = (unsigned)strlen(msg);
        int r = roundtrip(&c, (const uint8_t *)msg, len, 5000, 4000, 1, 0, &rx, out, sizeof out);
        /* The frame sits at sample 5000. The coarse (32-sample) sync search
         * plus FFT windows that tolerate a sub-symbol timing offset mean the
         * lock can land up to ~one symbol early; what matters is that the lock
         * is within a symbol of the true start and the payload is recovered. */
        unsigned d = rx.start > 5000 ? rx.start - 5000 : 5000 - rx.start;
        check(r == (int)len && rx.crc_ok && memcmp(out, msg, len) == 0 && d < MODEM_SYM,
              "offset + trailing noise round trip");
    }

    /* attenuated (energy comparison is scale-free) */
    {
        const char *msg = "quiet";
        unsigned len = (unsigned)strlen(msg);
        int r = roundtrip(&c, (const uint8_t *)msg, len, 1000, 1000, 8, 0, &rx, out, sizeof out);
        check(r == (int)len && rx.crc_ok, "attenuated 1/8 round trip");
    }

    /* additive noise */
    {
        const char *msg = "noisy channel";
        unsigned len = (unsigned)strlen(msg);
        int r = roundtrip(&c, (const uint8_t *)msg, len, 2000, 2000, 1, 1200, &rx, out, sizeof out);
        check(r == (int)len && rx.crc_ok && memcmp(out, msg, len) == 0, "additive noise round trip");
    }

    /* single-symbol flip in the first payload byte is corrected by SECDED */
    {
        const char *msg = "FEC";
        unsigned len = (unsigned)strlen(msg);
        unsigned n;
        int16_t *mono = make_mono(&c, (const uint8_t *)msg, len, 0, 0, &n);
        /* first payload byte's high nibble block starts at symbol 40+16 = 56.
         * Pick a coded bit that is 1 (a mark symbol) and overwrite it with the
         * space tone: a guaranteed 1->0 hard flip SECDED must then correct. */
        uint8_t code = modem_hamming_encode((uint8_t)(msg[0] >> 4));
        int bitpos = -1;
        for (int b = 7; b >= 0; b--)
            if ((code >> b) & 1) { bitpos = 7 - b; break; }   /* MSB-first symbol order */
        check(bitpos >= 0, "found a set coded bit to flip");
        write_tone(mono, 56 + (unsigned)bitpos, c.bin_space, c.amp);
        int r = modem_demodulate(&c, mono, n, out, sizeof out, &rx);
        check(r == (int)len && rx.crc_ok && memcmp(out, msg, len) == 0 && rx.corrected >= 1,
              "single coded-bit flip corrected (corrected>=1)");
        free(mono);
    }

    /* heavy corruption of the payload: no false decode (returns -1) */
    {
        const char *msg = "integrity";
        unsigned len = (unsigned)strlen(msg);
        unsigned n;
        int16_t *mono = make_mono(&c, (const uint8_t *)msg, len, 0, 0, &n);
        for (unsigned s = 56; s < 56 + 16u * len; s++)   /* wreck every payload symbol */
            write_tone(mono, s, 100, c.amp);   /* off-bin: neither mark nor space */
        int r = modem_demodulate(&c, mono, n, out, sizeof out, &rx);
        check(r == -1, "heavily corrupted payload rejected (CRC), no false decode");
        free(mono);
    }

    /* stereo->mono helper */
    {
        int16_t st[8] = {1, 2, 3, 4, 5, 6, 7, 8};
        int16_t m[4];
        unsigned k = modem_stereo_to_mono(st, 4, m, 4);
        check(k == 4 && m[0] == 1 && m[1] == 3 && m[2] == 5 && m[3] == 7, "stereo->mono takes left");
    }

    /* streaming modulator matches flat modem_modulate sample-for-sample */
    {
        const char *msg = "Stream-OK";
        unsigned len = (unsigned)strlen(msg);
        unsigned frames = modem_frame_frames(len);
        int16_t *flat = malloc((size_t)frames * 2 * sizeof *flat);
        int16_t *streamed = malloc((size_t)frames * 2 * sizeof *streamed);
        unsigned got_flat = modem_modulate(&c, (const uint8_t *)msg, len, flat, frames);
        stream_sink_ctx_t sctx = { streamed, 0, frames, 0 };
        unsigned got_stream = modem_modulate_stream(&c, (const uint8_t *)msg, len,
                                                    stream_copy_sink, &sctx);
        check(got_stream == got_flat && sctx.pos == frames && sctx.calls == frames / MODEM_SYM,
              "modem_modulate_stream emits exact frame count in 1-symbol chunks");
        check(memcmp(flat, streamed, (size_t)frames * 2 * sizeof *flat) == 0,
              "modem_modulate_stream is bit-identical to modem_modulate");
        free(flat);
        free(streamed);
    }

    /* /card/modem.txt parser (BOM, comments, pipe, tab, plain, empty skip) */
    {
        const char *txt =
            "\xEF\xBB\xBF"
            "# comment line\n"
            "\n"
            "  Beacon | V1-NODE-01  \r\n"
            "WiFiKey\tSSID=Lab;PASS=43131\n"
            "Plain payload only\n"
            "EmptyAfterPipe |   \n";
        modem_msg_t msgs[MODEM_MAX_MSGS];
        int n = modem_parse_messages(txt, msgs, MODEM_MAX_MSGS);
        check(n == 3, "modem_parse_messages parses 3 valid messages");
        check(strcmp(msgs[0].label, "Beacon") == 0 && strcmp(msgs[0].text, "V1-NODE-01") == 0,
              "pipe format trims label and payload");
        check(strcmp(msgs[1].label, "WiFiKey") == 0 && strcmp(msgs[1].text, "SSID=Lab;PASS=43131") == 0,
              "tab format parses label and payload");
        check(strcmp(msgs[2].label, "Msg 3") == 0 && strcmp(msgs[2].text, "Plain payload only") == 0,
              "plain line auto-labels as Msg 3");
        check(modem_load_card("/nonexistent/v1/path", msgs, MODEM_MAX_MSGS) == -1,
              "modem_load_card returns -1 when file is absent");
    }

    printf(fails ? "modem: %d FAILED\n" : "modem: all checks OK\n", fails);
    return fails ? 1 : 0;
}
