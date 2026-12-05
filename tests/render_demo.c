/* SPDX-License-Identifier: MIT
 * Renders a stereo 16-bit 44.1 kHz WAV clip of CHOIR-1 playing an Adult Swim Choir-style
 * phrase with contextual SATB harmonies, mouth-stretch aftertouch, and vowel sweeps. */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include "harmonizer.h"
#include "choir_dsp.h"

static cdsp_pool_t g_pool;
static cdsp_t g_dsp;
static harm_state_t g_harm;

static void write_u16(FILE *f, uint16_t v)
{
    uint8_t b[2] = {(uint8_t)(v & 0xFFu), (uint8_t)((v >> 8) & 0xFFu)};
    fwrite(b, 1, 2, f);
}

static void write_u32(FILE *f, uint32_t v)
{
    uint8_t b[4] = {
        (uint8_t)(v & 0xFFu), (uint8_t)((v >> 8) & 0xFFu),
        (uint8_t)((v >> 16) & 0xFFu), (uint8_t)((v >> 24) & 0xFFu)
    };
    fwrite(b, 1, 4, f);
}

static void sync_voices(void)
{
    uint32_t v;
    for (v = 0u; v < 4u; v++) {
        uint8_t g = (uint8_t)((g_harm.out.gate_mask >> v) & 1u);
        cdsp_set_voice(&g_dsp, v, g_harm.out.notes[v], g, 1u, g_harm.out.vel[v], 1);
    }
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "tests/out/choir_demo.wav";
    static const int MEL[] = {64, 67, 69, 67, 67, 65, 64, 62, 60, 60};
    const int n_notes = (int)(sizeof(MEL) / sizeof(MEL[0]));
    const uint32_t frames_per_note = 44100u; /* 1.0 s per note */
    const uint32_t tail_frames = 44100u * 3u;
    const uint32_t total_frames = (uint32_t)n_notes * frames_per_note + tail_frames;
    int32_t blk[256 * 2];
    int16_t pcm[256 * 2];
    uint32_t pos = 0u;
    int cur_idx = -1;
    cdsp_params_t p;
    harm_cfg_t hc = {HARM_MODE_CHOIR, 0, HARM_STYLE_CHORALE, 55, 4, 0};

    FILE *f = fopen(path, "wb");
    if (!f) {
        perror("fopen");
        return 1;
    }

    /* WAV header (44.1 kHz, stereo, 16-bit PCM). */
    fwrite("RIFF", 1, 4, f);
    write_u32(f, 36u + total_frames * 4u);
    fwrite("WAVEfmt ", 1, 8, f);
    write_u32(f, 16u);
    write_u16(f, 1u); /* PCM */
    write_u16(f, 2u); /* stereo */
    write_u32(f, 44100u);
    write_u32(f, 44100u * 4u);
    write_u16(f, 4u);
    write_u16(f, 16u);
    fwrite("data", 1, 4, f);
    write_u32(f, total_frames * 4u);

    harm_init(&g_harm, 2026u);
    harm_set_cfg(&g_harm, &hc);
    cdsp_init(&g_dsp, &g_pool, 2026u);
    cdsp_default_params(&p);
    p.rev_mix = 0.50f;
    p.rev_size = 0.78f;
    p.choir_lag_ms = 58.0f;
    p.glide_ms = 85.0f;
    cdsp_set_params(&g_dsp, &p);

    while (pos < total_frames) {
        uint32_t n = total_frames - pos;
        if (n > 256u) n = 256u;

        int idx = (int)(pos / frames_per_note);
        if (idx < n_notes && idx != cur_idx) {
            cur_idx = idx;
            harm_note_on(&g_harm, MEL[idx], 106u);
            sync_voices();
            printf("t=%.2fs  lead=%d  chord=%-6s [%d %d %d %d]\n",
                   (double)pos / 44100.0, MEL[idx], g_harm.out.chord_name,
                   g_harm.out.notes[0], g_harm.out.notes[1], g_harm.out.notes[2], g_harm.out.notes[3]);
        } else if (idx >= n_notes && cur_idx != n_notes) {
            cur_idx = n_notes;
            harm_all_notes_off(&g_harm);
            sync_voices();
        }

        /* Expressive vowel sweep (OO -> AH -> EE -> OH) and swell stretch per note. */
        float t_all = (float)pos / (float)((uint32_t)n_notes * frames_per_note);
        if (t_all > 1.0f) t_all = 1.0f;
        p.vowel = 0.12f + 0.65f * (t_all < 0.6f ? t_all / 0.6f : (1.0f - t_all) / 0.4f);
        float in_note = (float)(pos % frames_per_note) / (float)frames_per_note;
        float press = in_note < 0.5f ? in_note * 2.0f : (1.0f - in_note) * 2.0f;
        p.stretch = 0.42f + 0.52f * press;
        cdsp_set_params(&g_dsp, &p);

        cdsp_render(&g_dsp, blk, n, 3800u);
        for (uint32_t i = 0u; i < n * 2u; i++) {
            int32_t s = blk[i] >> 8; /* 24-bit -> 16-bit */
            if (s > 32767) s = 32767;
            if (s < -32768) s = -32768;
            pcm[i] = (int16_t)s;
        }
        fwrite(pcm, sizeof(int16_t), n * 2u, f);
        pos += n;
    }

    fclose(f);
    printf("Wrote %s (%u frames, %.1fs)\n", path, total_frames, (double)total_frames / 44100.0);
    return 0;
}
