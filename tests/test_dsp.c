/* SPDX-License-Identifier: MIT
 * Unit tests for CHOIR-1 vocal DSP engine (stability, headroom, formant peaks, reverb tail). */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "choir_dsp.h"

static cdsp_pool_t g_pool;
static cdsp_t g_dsp;

/* Compute spectral energy magnitude around target frequency (Hz) via single-bin DFT. */
static float band_energy(const int32_t *lr, uint32_t n, float freq_hz)
{
    float re = 0.0f, im = 0.0f;
    float w = 2.0f * 3.14159265f * freq_hz / CDSP_SR;
    uint32_t i;
    for (i = 0u; i < n; i++) {
        float x = (float)(lr[2u * i] + lr[2u * i + 1u]) * (0.5f / 8388608.0f);
        /* Hann window to limit leakage */
        float win = 0.5f - 0.5f * cosf(2.0f * 3.14159265f * (float)i / (float)n);
        float ang = w * (float)i;
        re += x * win * cosf(ang);
        im -= x * win * sinf(ang);
    }
    return sqrtf(re * re + im * im) / (float)n;
}

static float max_band_energy(const int32_t *lr, uint32_t n, float f_lo, float f_hi, float step)
{
    float best = 0.0f, f;
    for (f = f_lo; f <= f_hi; f += step) {
        float e = band_energy(lr, n, f);
        if (e > best) best = e;
    }
    return best;
}

static void test_silence_floor(void)
{
    int32_t buf[256 * 2];
    int b, i;
    cdsp_init(&g_dsp, &g_pool, 1u);
    for (b = 0; b < 40; b++) {
        cdsp_render(&g_dsp, buf, 256u, 4096u);
        for (i = 0; i < 512; i++)
            assert(buf[i] == 0);
    }
    printf("PASS: idle silence floor exact zero\n");
}

static void test_headroom_and_no_nan(void)
{
    int32_t buf[256 * 2];
    cdsp_params_t p;
    int b, i;
    int32_t peak = 0;
    float sum_sq = 0.0f;
    uint32_t total = 0u;

    cdsp_init(&g_dsp, &g_pool, 77u);
    cdsp_default_params(&p);
    p.rev_mix = 0.85f;
    p.rev_size = 0.98f;
    p.stretch = 1.0f;
    p.breath = 0.6f;
    p.width = 1.0f;
    cdsp_set_params(&g_dsp, &p);

    /* Blast all 4 voices at velocity 127 while sweeping vowel & head size. */
    cdsp_set_voice(&g_dsp, 0, 48, 1, 1, 127, 0);
    cdsp_set_voice(&g_dsp, 1, 55, 1, 1, 127, 0);
    cdsp_set_voice(&g_dsp, 2, 64, 1, 1, 127, 0);
    cdsp_set_voice(&g_dsp, 3, 72, 1, 1, 127, 0);

    for (b = 0; b < 250; b++) {
        p.vowel = 0.5f + 0.5f * sinf((float)b * 0.09f);
        p.head_size = 1.0f + 0.35f * cosf((float)b * 0.07f);
        p.pitch_bend = 2.0f * sinf((float)b * 0.05f);
        cdsp_set_params(&g_dsp, &p);
        cdsp_set_voice_expr(&g_dsp, 3, 0.3f, 0.4f, 0.5f, 0.5f);
        cdsp_render(&g_dsp, buf, 256u, 4096u);
        for (i = 0; i < 512; i++) {
            int32_t a = buf[i] < 0 ? -buf[i] : buf[i];
            assert(a < 8388607); /* strictly inside signed 24-bit */
            if (a > peak) peak = a;
            float xf = (float)buf[i] * (1.0f / 8388608.0f);
            sum_sq += xf * xf;
            total++;
        }
    }
    /* Verify no NaN inside internal states. */
    for (i = 0; i < 4; i++) {
        assert(isfinite(g_dsp.v[i].env));
        assert(isfinite(g_dsp.fdn_lp[i]));
        assert(isfinite(g_dsp.v[i].fm[0].ic1eq));
        assert(isfinite(g_dsp.v[i].fm[1].ic1eq));
    }
    float rms = sqrtf(sum_sq / (float)total);
    printf("  extreme sweep stats: peak=%d / 8388607, rms=%.4f\n", peak, (double)rms);
    assert(rms > 0.08f && rms < 0.88f);
    printf("PASS: extreme sweep headroom (peak=%d / 8388607, rms=%.3f, zero NaN)\n", peak, (double)rms);
}

static void test_vowel_formant_separation(void)
{
    /* Verify OO (0.0), AH (0.5), EE (1.0) produce clearly distinct F1/F2 spectral peaks
     * on Bass singing C3 (~130.8 Hz) dry with vibrato/reverb/breath off. */
    const uint32_t N = 4096u;
    int32_t *buf = (int32_t *)malloc(N * 2u * sizeof(int32_t));
    int32_t warm[256 * 2];
    cdsp_params_t p;
    assert(buf != NULL);

    float ratios_hi_mid[3];
    float vowels[3] = {0.0f, 0.5f, 1.0f}; /* OO, AH, EE */
    int vi, b;

    for (vi = 0; vi < 3; vi++) {
        cdsp_init(&g_dsp, &g_pool, 10u);
        cdsp_default_params(&p);
        p.vowel = vowels[vi];
        p.stretch = 1.0f;
        p.breath = 0.0f;
        p.vib_depth = 0.0f;
        p.humanize = 0.0f;
        p.rev_mix = 0.0f;
        p.width = 0.0f;
        p.attack_ms = 10.0f;
        cdsp_set_params(&g_dsp, &p);
        cdsp_set_voice(&g_dsp, 0, 48, 1, 1, 120, 0); /* Bass C3 = 130.8 Hz */

        for (b = 0; b < 45; b++)
            cdsp_render(&g_dsp, warm, 256u, 4096u);
        cdsp_render(&g_dsp, buf, N, 4096u);

        float e_lo  = max_band_energy(buf, N, 220.0f, 440.0f, 15.0f);   /* OO/EE F1 */
        float e_mid = max_band_energy(buf, N, 520.0f, 1180.0f, 20.0f);  /* AH F1/F2 */
        float e_hi  = max_band_energy(buf, N, 1700.0f, 2300.0f, 25.0f); /* EE F2 */
        printf("  vowel=%.1f: lo(F1)=%.4f  mid(AH)=%.4f  hi(EE-F2)=%.4f\n",
               (double)vowels[vi], (double)e_lo, (double)e_mid, (double)e_hi);
        ratios_hi_mid[vi] = e_hi / (e_lo + 1e-6f);
        if (vi == 1) {
            /* AH has stronger mid (520..1180 Hz) energy than low (220..440 Hz). */
            assert(e_mid > e_lo * 1.1f);
        }
    }
    /* EE must have significantly stronger upper F2 (1700..2300 Hz) relative to F1 than OO! */
    assert(ratios_hi_mid[2] > ratios_hi_mid[0] * 2.5f);
    free(buf);
    printf("PASS: distinct vowel formant spectra (OO vs AH vs EE)\n");
}

static void test_reverb_tail_and_decay(void)
{
    int32_t buf[256 * 2];
    cdsp_params_t p;
    int b, i;
    float e_early = 0.0f, e_mid = 0.0f, e_late = 0.0f;

    cdsp_init(&g_dsp, &g_pool, 55u);
    cdsp_default_params(&p);
    p.attack_ms = 12.0f;
    p.release_ms = 40.0f;
    p.rev_mix = 0.65f;
    p.rev_size = 0.72f;
    cdsp_set_params(&g_dsp, &p);

    cdsp_set_voice(&g_dsp, 3, 69, 1, 1, 115, 0);
    for (b = 0; b < 35; b++)
        cdsp_render(&g_dsp, buf, 256u, 4096u);
    cdsp_set_voice(&g_dsp, 3, 69, 0, 1, 0, 0);

    /* Measure tail at ~0.3s, ~1.5s, and ~8.0s after note off. */
    for (b = 0; b < 1400; b++) {
        cdsp_render(&g_dsp, buf, 256u, 4096u);
        float block_e = 0.0f;
        for (i = 0; i < 512; i++) {
            float x = (float)buf[i] * (1.0f / 8388608.0f);
            block_e += x * x;
        }
        if (b == 55) e_early = sqrtf(block_e / 512.0f);
        if (b == 260) e_mid = sqrtf(block_e / 512.0f);
        if (b == 1390) e_late = sqrtf(block_e / 512.0f);
    }
    printf("  reverb tail rms: early=%.5f  mid=%.5f  late=%.6f\n",
           (double)e_early, (double)e_mid, (double)e_late);
    assert(e_early > 0.005f);   /* lush tail still present well past 40ms release */
    assert(e_mid < e_early);    /* monotonically decaying */
    assert(e_late < e_mid * 0.25f); /* never blows up or hangs */
    printf("PASS: stereo FDN reverb tail decays smoothly (%.4f -> %.4f -> %.5f)\n",
           (double)e_early, (double)e_mid, (double)e_late);
}

static void test_fuzz_60s(void)
{
    /* Fast stability fuzz: 10 seconds across wild rapid parameter jumps + choir lag. */
    int32_t buf[256 * 2];
    cdsp_params_t p;
    uint32_t s = 0xDEADBEEFu;
    int b, i;
    cdsp_init(&g_dsp, &g_pool, 999u);
    cdsp_default_params(&p);

    for (b = 0; b < 1720; b++) { /* ~10 seconds */
        if ((b % 11) == 0) {
            s ^= s << 13; s ^= s >> 17; s ^= s << 5;
            p.vowel = (float)(s & 255u) / 255.0f;
            p.stretch = (float)((s >> 8) & 255u) / 255.0f;
            p.head_size = 0.72f + 0.66f * ((float)((s >> 16) & 255u) / 255.0f);
            p.rev_size = (float)((s >> 24) & 255u) / 255.0f;
            cdsp_set_params(&g_dsp, &p);
            cdsp_set_voice(&g_dsp, (uint32_t)(b & 3), 36 + (int)(s % 52u), (uint8_t)((s >> 3) & 1u), 1, 110, 1);
        }
        cdsp_render(&g_dsp, buf, 256u, 4096u);
        for (i = 0; i < 512; i++) {
            assert(buf[i] > -8388608 && buf[i] < 8388608);
        }
    }
    for (i = 0; i < 4; i++)
        assert(isfinite(g_dsp.fdn_lp[i]) && isfinite(g_dsp.v[i].env));
    printf("PASS: 10s rapid parameter/note fuzz clean\n");
}

int main(void)
{
    test_silence_floor();
    test_headroom_and_no_nan();
    test_vowel_formant_separation();
    test_reverb_tail_and_decay();
    test_fuzz_60s();
    printf("ALL DSP TESTS PASSED\n");
    return 0;
}
