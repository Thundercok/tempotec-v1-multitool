#include "toolbox.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failed = 0;

static void check(int ok, const char *msg)
{
    if (ok)
        printf("PASS %s\n", msg);
    else {
        printf("FAIL %s\n", msg);
        failed++;
    }
}

int main(void)
{
    /* 1. SHA-256 NIST FIPS 180-4 test vectors (one-shot, streaming, and >4 MiB file) */
    char hex[65];
    v1_sha256_hex((const uint8_t *)"", 0, hex);
    check(strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") == 0,
          "SHA-256 empty string");
    v1_sha256_hex((const uint8_t *)"abc", 3, hex);
    check(strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0,
          "SHA-256 'abc'");
    {
        const char *m448 = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
        v1_sha256_ctx_t ctx;
        v1_sha256_init(&ctx);
        /* Feed in unaligned chunks: 1, 7, 19, rest */
        v1_sha256_update(&ctx, (const uint8_t *)m448, 1);
        v1_sha256_update(&ctx, (const uint8_t *)m448 + 1, 7);
        v1_sha256_update(&ctx, (const uint8_t *)m448 + 8, 19);
        v1_sha256_update(&ctx, (const uint8_t *)m448 + 27, strlen(m448) - 27);
        v1_sha256_final_hex(&ctx, hex);
        check(strcmp(hex, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1") == 0,
              "SHA-256 streaming unaligned 448-bit NIST vector");

        uint8_t a_blk[1000];
        memset(a_blk, 'a', sizeof a_blk);
        v1_sha256_init(&ctx);
        for (int i = 0; i < 1000; i++)
            v1_sha256_update(&ctx, a_blk, sizeof a_blk);
        v1_sha256_final_hex(&ctx, hex);
        check(strcmp(hex, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0") == 0,
              "SHA-256 streaming 1,000,000 'a' NIST vector");

        /* Streaming file hash > 4 MiB (5 MiB: 4 MiB 'A' + 1 MiB 'B') */
        const char *tmp_big = "/tmp/v1_test_sha256_5mib.bin";
        FILE *bf = fopen(tmp_big, "wb");
        check(bf != NULL, "create 5 MiB temp file for streaming SHA-256");
        if (bf) {
            uint8_t blk_a[4096], blk_b[4096];
            memset(blk_a, 'A', sizeof blk_a);
            memset(blk_b, 'B', sizeof blk_b);
            v1_sha256_ctx_t c_full, c_4m;
            v1_sha256_init(&c_full);
            v1_sha256_init(&c_4m);
            for (int i = 0; i < 1024; i++) {
                fwrite(blk_a, 1, sizeof blk_a, bf);
                v1_sha256_update(&c_full, blk_a, sizeof blk_a);
                v1_sha256_update(&c_4m, blk_a, sizeof blk_a);
            }
            for (int i = 0; i < 256; i++) {
                fwrite(blk_b, 1, sizeof blk_b, bf);
                v1_sha256_update(&c_full, blk_b, sizeof blk_b);
            }
            fclose(bf);
            char exp_full[65], exp_4m[65], got_file[65];
            v1_sha256_final_hex(&c_full, exp_full);
            v1_sha256_final_hex(&c_4m, exp_4m);
            int rc = v1_sha256_file_hex(tmp_big, got_file);
            remove(tmp_big);
            check(rc == 0 && strcmp(got_file, exp_full) == 0 && strcmp(got_file, exp_4m) != 0,
                  "v1_sha256_file_hex streams full 5 MiB file without 4 MiB truncation");
        }
    }

    /* 2. Hex/ASCII 8-byte LCD line formatter */
    const uint8_t hdr[8] = { 'f', 'L', 'a', 'C', 0x00, 0x00, 0x00, 0x22 };
    char line[80];
    v1_hex_format_line(0x10, hdr, 8, line, sizeof line);
    check(strstr(line, "00000010") != NULL && strstr(line, "66 4C 61 43") != NULL &&
              strstr(line, "|fLaC...\"|") != NULL,
          "Hex/ASCII line formats offset, hex, and printable ASCII");

    /* 3. Base32 + RFC 6238 TOTP (SHA-1 test vector: "12345678901234567890" at T=59 -> 287082) */
    uint8_t secret[32];
    int slen = v1_base32_decode("GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ", secret, sizeof secret);
    check(slen == 20 && memcmp(secret, "12345678901234567890", 20) == 0,
          "Base32 decodes RFC test secret");
    check(v1_totp_generate(secret, (size_t)slen, 59ULL, 30u) == 287082,
          "RFC 6238 TOTP at t=59 -> 287082");
    check(v1_totp_generate(secret, (size_t)slen, 1111111109ULL, 30u) == 81804,
          "RFC 6238 TOTP at t=1111111109 -> 081804");
    check(v1_base32_decode("INVALID!01", secret, sizeof secret) == -1,
          "Base32 rejects invalid chars");

    /* 4. Audio-to-IR 19 kHz NEC / NEC16 / SIRC12 half-carrier stereo modulator */
    unsigned nf = v1_ir_nec_frames(48000u);
    check(nf > 2000u && nf < 6000u, "NEC IR frame budget at 48 kHz");
    int16_t *ir = calloc((size_t)nf * 2u, sizeof(int16_t));
    unsigned written = v1_ir_nec_modulate(0x00, 0x45, 48000u, ir, nf);
    int anti_phase_ok = written > 1000u;
    int nonzero = 0;
    for (unsigned i = 0; i < written; i++) {
        if (ir[i * 2] != -ir[i * 2 + 1])
            anti_phase_ok = 0;
        if (ir[i * 2] != 0)
            nonzero++;
    }
    free(ir);
    check(anti_phase_ok && nonzero > 500, "NEC Audio-to-IR emits inverted L/R 19 kHz bursts");

    check(v1_ir_preset_count() == 24, "IR blaster ships 24 built-in TV and projector presets");
    check(v1_ir_preset_count_cat(V1_IR_CAT_TV) == 14 &&
          v1_ir_preset_count_cat(V1_IR_CAT_PROJ) == 10,
          "IR library splits cleanly into 14 TV and 10 Projector presets");
    check(v1_ir_preset_index_in_cat(V1_IR_CAT_PROJ, 0) == 14 &&
          strcmp(v1_ir_preset_get(14)->name, "Epson Power") == 0,
          "Projector category resolves first entry to Epson Power (NEC16 5583:90)");

    const v1_ir_preset_t *tv_pwr = v1_ir_preset_get(0);
    const v1_ir_preset_t *sam_pwr = v1_ir_preset_get(5);
    const v1_ir_preset_t *sony_pwr = v1_ir_preset_get(8);
    const v1_ir_preset_t *philips_pwr = v1_ir_preset_get(13);
    const v1_ir_preset_t *epson_pwr = v1_ir_preset_get(14);
    check(tv_pwr && tv_pwr->audio_hz == 19000u && tv_pwr->optical_hz == 38000u,
          "Default LG TV Power preset uses 19 kHz stereo -> 38 kHz optical NEC");

    /* Verify 96 kHz oversampled 19 kHz carrier zero-crossing frequency during 9 ms NEC leader */
    unsigned nf96 = v1_ir_preset_frames(tv_pwr, 96000u);
    int16_t *ir96 = calloc((size_t)nf96 * 2u, sizeof(int16_t));
    unsigned w96 = v1_ir_modulate_preset(tv_pwr, 96000u, ir96, nf96);
    unsigned leader96 = (unsigned)((96000ULL * 9000ULL) / 1000000ULL);
    int zc = 0, anti96 = (w96 > leader96);
    for (unsigned i = 1; i < leader96 && i < w96; i++) {
        if (ir96[i * 2] != -ir96[i * 2 + 1])
            anti96 = 0;
        if ((ir96[(i - 1) * 2] <= 0 && ir96[i * 2] > 0) ||
            (ir96[(i - 1) * 2] >= 0 && ir96[i * 2] < 0))
            zc++;
    }
    free(ir96);
    /* 19 kHz for 9 ms = 171 full cycles = ~342 zero crossings */
    check(anti96 && zc >= 330 && zc <= 355,
          "96 kHz oversampled NEC leader measures 19 kHz differential carrier (~342 half-cycles/9ms)");

    unsigned sam_cap = v1_ir_preset_frames(sam_pwr, 48000u);
    int16_t *sam_buf = calloc((size_t)sam_cap * 2u, sizeof(int16_t));
    unsigned sam_w = v1_ir_modulate_preset(sam_pwr, 48000u, sam_buf, sam_cap);
    free(sam_buf);
    check(sam_w > 2000u, "Samsung NEC16 extended address preset modulates cleanly");

    unsigned eps_cap = v1_ir_preset_frames(epson_pwr, 48000u);
    int16_t *eps_buf = calloc((size_t)eps_cap * 2u, sizeof(int16_t));
    unsigned eps_w = v1_ir_modulate_preset(epson_pwr, 48000u, eps_buf, eps_cap);
    free(eps_buf);
    check(eps_w > 2000u, "Epson Projector NEC16 0x5583:0x90 preset modulates cleanly");

    unsigned sony_cap = v1_ir_preset_frames(sony_pwr, 48000u);
    int16_t *sony_buf = calloc((size_t)sony_cap * 2u, sizeof(int16_t));
    unsigned sony_w = v1_ir_modulate_preset(sony_pwr, 48000u, sony_buf, sony_cap);
    free(sony_buf);
    check(sony_w > 4000u, "Sony SIRC-12 3-repeat burst modulates cleanly");

    /* Philips RC-5 18 kHz inverted-phase stereo Manchester modulation */
    unsigned rc5_cap = v1_ir_preset_frames(philips_pwr, 48000u);
    int16_t *rc5_buf = calloc((size_t)rc5_cap * 2u, sizeof(int16_t));
    unsigned rc5_w = v1_ir_modulate_preset(philips_pwr, 48000u, rc5_buf, rc5_cap);
    int rc5_anti = (rc5_w > 4000u), rc5_nz = 0;
    for (unsigned i = 0; i < rc5_w; i++) {
        if (rc5_buf[i * 2] != -rc5_buf[i * 2 + 1])
            rc5_anti = 0;
        if (rc5_buf[i * 2] != 0)
            rc5_nz++;
    }
    free(rc5_buf);
    check(rc5_anti && rc5_nz > 500,
          "Philips RC-5 18 kHz stereo -> 36 kHz optical Manchester burst modulates cleanly");

    uint8_t env[32];
    v1_ir_burst_envelope(tv_pwr, env, 32u);
    check(env[0] == 100 && env[4] < 20 && env[31] > 50,
          "IR burst envelope captures NEC leader mark, leader space, and stop pulse");
    v1_ir_burst_envelope(philips_pwr, env, 32u);
    check(env[0] < 30 && env[1] >= 80,
          "IR burst envelope captures RC-5 Manchester space-then-mark start bit");

    /* 5. Signal generator (Sine / Square / Pink) */
    v1_siggen_t g;
    int16_t buf[256 * 2];
    v1_siggen_init(&g, V1_SIG_SINE, 48000u, 1000u, 16000);
    v1_siggen_fill(&g, buf, 256u);
    int peak = 0;
    for (int i = 0; i < 256; i++) {
        int v = buf[i * 2] < 0 ? -buf[i * 2] : buf[i * 2];
        if (v > peak) peak = v;
    }
    check(peak >= 15900 && peak <= 16000, "Signal generator sine reaches target amplitude");

    v1_siggen_init(&g, V1_SIG_SQUARE, 48000u, 1000u, 12000);
    v1_siggen_fill(&g, buf, 64u);
    check(buf[0] == 12000 && buf[24 * 2] == -12000, "Signal generator square alternates +/- amp");

    v1_siggen_init(&g, V1_SIG_PINK, 48000u, 1000u, 10000);
    v1_siggen_fill(&g, buf, 256u);
    int pink_nz = 0;
    for (int i = 0; i < 256; i++)
        if (buf[i * 2] != 0) pink_nz++;
    check(pink_nz > 200, "Signal generator pink noise produces non-zero broadband samples");

    /* 6. SigGen L/R phase inversion check (R == -L) and 20 Hz - 20 kHz log sweep */
    v1_siggen_init(&g, V1_SIG_SINE, 48000u, 1000u, 14000);
    v1_siggen_set_phase_invert(&g, 1);
    v1_siggen_fill(&g, buf, 128u);
    int inv_ok = 1;
    for (int i = 0; i < 128; i++)
        if (buf[i * 2] != -buf[i * 2 + 1]) inv_ok = 0;
    check(inv_ok, "SigGen phase invert produces exact R == -L anti-phase stereo");

    v1_siggen_init(&g, V1_SIG_SINE, 48000u, 1000u, 14000);
    v1_siggen_set_phase_invert(&g, 2); /* Left Only */
    v1_siggen_fill(&g, buf, 64u);
    int l_only_ok = 1, l_nz = 0;
    for (int i = 0; i < 64; i++) {
        if (buf[i * 2 + 1] != 0) l_only_ok = 0;
        if (buf[i * 2] != 0) l_nz++;
    }
    check(l_only_ok && l_nz > 50, "SigGen Left-Only routing mutes Right channel for IEM isolation");

    v1_siggen_init(&g, V1_SIG_SINE, 48000u, 1000u, 14000);
    v1_siggen_set_phase_invert(&g, 3); /* Right Only */
    v1_siggen_fill(&g, buf, 64u);
    int r_only_ok = 1, r_nz = 0;
    for (int i = 0; i < 64; i++) {
        if (buf[i * 2] != 0) r_only_ok = 0;
        if (buf[i * 2 + 1] != 0) r_nz++;
    }
    check(r_only_ok && r_nz > 50, "SigGen Right-Only routing mutes Left channel for IEM isolation");

    v1_siggen_init(&g, V1_SIG_SWEEP, 48000u, 20u, 14000);
    v1_siggen_set_sweep(&g, 20u, 20000u, 100u);
    int16_t *sw = calloc(4800u * 2u, sizeof(int16_t));
    v1_siggen_fill(&g, sw, 4800u);
    int zc_early = 0, zc_late = 0;
    for (int i = 1; i < 600; i++)
        if ((sw[(i - 1) * 2] <= 0 && sw[i * 2] > 0) || (sw[(i - 1) * 2] >= 0 && sw[i * 2] < 0))
            zc_early++;
    for (int i = 4200; i < 4800; i++)
        if ((sw[(i - 1) * 2] <= 0 && sw[i * 2] > 0) || (sw[(i - 1) * 2] >= 0 && sw[i * 2] < 0))
            zc_late++;
    free(sw);
    check(zc_late > zc_early * 5 && zc_late > 100,
          "SigGen 20Hz-20kHz log sweep rises dramatically in zero-crossing density");

    /* 7. IR Power-Off Sweep ("TV-B-Gone") & Flipper .ir parser */
    int sw_idx[32];
    int n_all_pwr = v1_ir_sweep_power_indices(V1_IR_CAT_ALL, sw_idx, 32);
    int n_tv_pwr = v1_ir_sweep_power_indices(V1_IR_CAT_TV, sw_idx, 32);
    int n_proj_pwr = v1_ir_sweep_power_indices(V1_IR_CAT_PROJ, sw_idx, 32);
    check(n_all_pwr == n_tv_pwr + n_proj_pwr && n_tv_pwr >= 6 && n_proj_pwr >= 5,
          "IR Power-Off Sweep collects all TV + Projector power presets");

    const char *flipper_txt =
        "Filetype: IR signals file\n"
        "Version: 1\n"
        "#\n"
        "name: Lab_TV_Power\n"
        "type: parsed\n"
        "protocol: NEC\n"
        "address: 04 00 00 00\n"
        "command: 08 00 00 00\n"
        "#\n"
        "name: Epson_Ext_Power\n"
        "type: parsed\n"
        "protocol: NECext\n"
        "address: 83 55 00 00\n"
        "command: 90 00 00 00\n"
        "#\n"
        "name: Sony_Mute\n"
        "type: parsed\n"
        "protocol: SIRC\n"
        "address: 01 00 00 00\n"
        "command: 14 00 00 00\n"
        "#\n"
        "name: Philips_Pwr\n"
        "type: parsed\n"
        "protocol: RC5\n"
        "address: 00 00 00 00\n"
        "command: 0C 00 00 00\n";
    v1_ir_custom_t custom[8];
    int n_custom = v1_ir_parse_flipper(flipper_txt, custom, 8);
    check(n_custom == 4 &&
          strcmp(custom[0].name, "Lab TV Power") == 0 && custom[0].proto == V1_IR_NEC &&
          custom[0].address == 0x04 && custom[0].command == 0x08 &&
          custom[1].proto == V1_IR_NEC_EXT && custom[1].address == 0x5583 &&
          custom[2].proto == V1_IR_SIRC12 && custom[3].proto == V1_IR_RC5,
          "Flipper .ir parser decodes NEC, NECext, SIRC, and RC5 signals");
    v1_ir_preset_t adapted;
    v1_ir_custom_as_preset(&custom[1], &adapted);
    check(adapted.audio_hz == 19000u && adapted.optical_hz == 38000u && adapted.address == 0x5583,
          "Custom .ir adapter builds valid carrier preset");

    /* 8. Offline ISO/IEC 18004 QR Code Version 3-L (29x29) encoder */
    uint8_t qr1[V1_QR_SIZE * V1_QR_SIZE];
    uint8_t qr2[V1_QR_SIZE * V1_QR_SIZE];
    int qdim = v1_qr_encode("WIFI:S:V1-Lab;T:WPA;P:thundercock;;", qr1);
    int qdim2 = v1_qr_encode("WIFI:S:V1-Lab;T:WPA;P:thundercock;;", qr2);
    int finder_ok = (qdim == V1_QR_SIZE) &&
        qr1[0 * V1_QR_SIZE + 0] == 1 && qr1[1 * V1_QR_SIZE + 1] == 0 && qr1[3 * V1_QR_SIZE + 3] == 1 &&
        qr1[0 * V1_QR_SIZE + (V1_QR_SIZE - 1)] == 1 &&
        qr1[(V1_QR_SIZE - 1) * V1_QR_SIZE + 0] == 1 &&
        qr1[22 * V1_QR_SIZE + 22] == 1; /* alignment pattern center at (22,22) */
    check(finder_ok && qdim2 == V1_QR_SIZE && memcmp(qr1, qr2, sizeof qr1) == 0,
          "QR v3-L encoder draws 29x29 finder/alignment patterns deterministically");
    check(v1_qr_encode("", qr1) == 0 &&
          v1_qr_encode("012345678901234567890123456789012345678901234567890123456789", qr1) == 0,
          "QR v3-L encoder rejects empty and >53-byte payloads safely");

    /* 9. Clock validity & /card/vault.txt parser */
    check(v1_totp_clock_valid(0) == 0 &&
          v1_totp_clock_valid(1699999999LL) == 0 &&
          v1_totp_clock_valid(1700000000LL) == 1 &&
          v1_totp_clock_valid(1760000000LL) == 1,
          "TOTP clock validator flags pre-2023 unsynced epochs and accepts real timestamps");

    const char *vault_txt =
        "# comment line\n"
        "\n"
        "GitHub | jbsw y3dp-ehpk 3pxp | GitHub Inc\n"
        "BadEntry | NOT!VALID!BASE32\n"
        "HomeLab\tMFRGGZDFMZTWQ2LK\tWireGuard\tWIFI:T:WPA;S:Lab;P:12345678;;\tLab Wi-Fi\n"
        "otpauth://totp/Cloud%3Aops?secret=GEZDGNBVGY3TQOJQ&issuer=Cloud%20Ops\n";
    v1_vault_entry_t vent[8];
    int n_v = v1_vault_parse(vault_txt, vent, 8);
    check(n_v == 3 &&
          strcmp(vent[0].label, "GitHub") == 0 &&
          strcmp(vent[0].b32_secret, "JBSWY3DPEHPK3PXP") == 0 &&
          strcmp(vent[0].issuer, "GitHub Inc") == 0 &&
          strncmp(vent[0].qr_payload, "otpauth://totp/GitHub?secret=", 29) == 0 &&
          strcmp(vent[1].label, "HomeLab") == 0 &&
          strcmp(vent[1].qr_title, "Lab Wi-Fi") == 0 &&
          strcmp(vent[1].qr_payload, "WIFI:T:WPA;S:Lab;P:12345678;;") == 0 &&
          strcmp(vent[2].label, "Cloud:ops") == 0 &&
          strcmp(vent[2].issuer, "Cloud Ops") == 0 &&
          strcmp(vent[2].b32_secret, "GEZDGNBVGY3TQOJQ") == 0,
          "vault.txt parser handles pipe, tab, otpauth:// URI, comments, and skips invalid Base32");

    {   /* non-ASCII names: %-encoded UTF-8 is kept, and a cut never splits a letter */
        const char *u =
            "otpauth://totp/Ng%C3%A2n%20h%C3%A0ng?secret=GEZDGNBVGY3TQOJQ&issuer=Ng%C3%A2n%20h%C3%A0ng\n"
            "xxxNg\xc3\xa2n h\xc3\xa0ng \xc4\x91i\xe1\xbb\x87n t\xe1\xbb\xad c\xe1\xbb\xa7" "a t\xc3\xb4i | GEZDGNBVGY3TQOJQ\n"
            "otpauth://totp/x?secret=GEZDGNBVGY3TQOJQ&issuer=%01%7F\n";
        int nu = v1_vault_parse(u, vent, 8);
        check(nu == 3 && strcmp(vent[0].label, "Ng\xc3\xa2n h\xc3\xa0ng") == 0 &&
                  strcmp(vent[0].issuer, "Ng\xc3\xa2n h\xc3\xa0ng") == 0,
              "vault: %-encoded UTF-8 label and issuer kept as letters");
        int whole = nu >= 2;
        for (int i = 0; i < nu && i < 2; i++) {
            const char *f[2] = {vent[i].label, vent[i].issuer};
            for (int k = 0; k < 2; k++) {
                size_t l = strlen(f[k]), j = l;
                while (j > 0 && ((unsigned char)f[k][j - 1] & 0xC0) == 0x80) j--;
                if (j > 0 && (unsigned char)f[k][j - 1] >= 0xC0) {
                    unsigned char c = (unsigned char)f[k][j - 1];
                    size_t need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
                    if (l - (j - 1) != need) whole = 0;
                }
            }
        }
        check(whole && strncmp(vent[1].label, "xxxNg\xc3\xa2n h\xc3\xa0ng", 13) == 0,
              "vault: a long UTF-8 label is cut between letters");
        check(nu == 3 && strchr(vent[2].issuer, 1) == NULL && strchr(vent[2].issuer, 0x7f) == NULL,
              "vault: control bytes in an issuer are not kept");
    }

    check(v1_vault_load_card("/nonexistent_v1_card_dir", vent, 8) == -1,
          "v1_vault_load_card returns -1 when vault.txt is missing");
    FILE *vf = fopen("/tmp/v1_test_vault.txt", "wb");
    if (vf) {
        fclose(vf);
    }
    if (system("mkdir -p /tmp/v1_vault_card_test") == 0) {
        FILE *cf = fopen("/tmp/v1_vault_card_test/vault.txt", "wb");
        if (cf) {
            fputs(vault_txt, cf);
            fclose(cf);
        }
        v1_vault_entry_t loaded[8];
        int n_loaded = v1_vault_load_card("/tmp/v1_vault_card_test", loaded, 8);
        check(n_loaded == 3 && strcmp(loaded[0].label, "GitHub") == 0,
              "v1_vault_load_card loads <card_root>/vault.txt cleanly");
        (void)remove("/tmp/v1_vault_card_test/vault.txt");
    }
    (void)remove("/tmp/v1_test_vault.txt");

    /* 10. Rescue ISO / .img filename validation & /card/iso/ scanner */
    check(v1_iso_validate_name("alpine-rescue-3.20.iso") == 1 &&
          v1_iso_validate_name("memtest86.IMG") == 1 &&
          v1_iso_validate_name("../escape.iso") == 0 &&
          v1_iso_validate_name("bad;cmd.iso") == 0 &&
          v1_iso_validate_name(".hidden.iso") == 0 &&
          v1_iso_validate_name("readme.txt") == 0,
          "Rescue ISO name validator enforces strict .iso/.img basenames without traversal");

    if (system("mkdir -p /tmp/v1_iso_card_test/iso") == 0) {
        FILE *f1 = fopen("/tmp/v1_iso_card_test/iso/alpine-rescue.iso", "wb");
        if (f1) { fputs("CD001", f1); fclose(f1); }
        FILE *f2 = fopen("/tmp/v1_iso_card_test/iso/boot.img", "wb");
        if (f2) { fputs("MBR", f2); fclose(f2); }
        FILE *f3 = fopen("/tmp/v1_iso_card_test/iso/ignore.txt", "wb");
        if (f3) { fputs("txt", f3); fclose(f3); }
        v1_iso_entry_t isos[8];
        int n_iso = v1_iso_scan_dir("/tmp/v1_iso_card_test", isos, 8);
        check(n_iso == 2 &&
              strcmp(isos[0].name, "alpine-rescue.iso") == 0 && isos[0].is_iso == 1 &&
              strcmp(isos[1].name, "boot.img") == 0 && isos[1].is_iso == 0,
              "v1_iso_scan_dir sorts valid .iso/.img images and skips non-images");
        (void)remove("/tmp/v1_iso_card_test/iso/alpine-rescue.iso");
        (void)remove("/tmp/v1_iso_card_test/iso/boot.img");
        (void)remove("/tmp/v1_iso_card_test/iso/ignore.txt");
    }

    if (failed) {
        printf("toolbox: %d failed\n", failed);
        return 1;
    }
    printf("toolbox: all checks OK.\n");
    return 0;
}
