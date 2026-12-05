/* SPDX-License-Identifier: MIT
 * Unit tests + PPM preview generator for CHOIR-1 procedural elastic mouth renderer. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "mouth_gfx.h"

static void save_ppm(const char *path, const uint16_t *fb)
{
    FILE *f = fopen(path, "wb");
    int i;
    assert(f != NULL);
    fprintf(f, "P6\n%d %d\n255\n", MGFX_W, MGFX_H);
    for (i = 0; i < MGFX_W * MGFX_H; i++) {
        uint16_t c = fb[i];
        uint8_t rgb[3] = {
            (uint8_t)((c >> 8) & 0xF8u),
            (uint8_t)((c >> 3) & 0xFCu),
            (uint8_t)((c << 3) & 0xF8u)
        };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static void render_full(const mgfx_state_t *g, uint16_t *fb, int strip_h)
{
    int y;
    for (y = 0; y < MGFX_H; y += strip_h) {
        int h = MGFX_H - y < strip_h ? MGFX_H - y : strip_h;
        mgfx_render_band(g, fb + y * MGFX_W, y, h, 0);
    }
}

static void test_spring_convergence_and_impulse(void)
{
    mgfx_state_t g;
    cdsp_voice_telem_t t[4];
    int i;
    memset(t, 0, sizeof(t));
    for (i = 0; i < 4; i++) {
        t[i].enabled = 1u;
        t[i].env = 0.9f;
        t[i].vowel_eff = 0.5f;   /* AH */
        t[i].stretch_eff = 0.95f;
        t[i].pitch_norm = 0.7f;
        t[i].gated = 1u;
    }

    mgfx_init(&g);
    mgfx_impulse(&g, 0x0Fu, 1.5f);
    for (i = 0; i < 120; i++) /* 2 seconds at 60 fps */
        mgfx_step(&g, t, 1.0f / 60.0f);

    for (i = 0; i < 4; i++) {
        assert(isfinite(g.m[i].open.pos));
        assert(g.m[i].open.pos > 0.65f && g.m[i].open.pos <= 1.18f);
        assert(fabsf(g.m[i].open.vel) < 0.05f);
    }

    /* Release back to silence -> lips close cleanly. */
    for (i = 0; i < 4; i++) {
        t[i].env = 0.0f;
        t[i].gated = 0u;
    }
    for (i = 0; i < 120; i++)
        mgfx_step(&g, t, 1.0f / 60.0f);
    for (i = 0; i < 4; i++) {
        assert(g.m[i].open.pos < 0.08f);
    }
    printf("PASS: elastic spring convergence and impulse stability\n");
}

static void test_strip_equivalence_and_swap(void)
{
    static uint16_t fb_full[MGFX_W * MGFX_H];
    static uint16_t fb_strip[MGFX_W * MGFX_H];
    static uint16_t fb_be[MGFX_W * MGFX_H];
    mgfx_state_t g;
    cdsp_voice_telem_t t[4];
    int i;
    memset(t, 0, sizeof(t));
    for (i = 0; i < 4; i++) {
        t[i].enabled = 1u; t[i].env = 0.85f; t[i].vowel_eff = 0.5f;
        t[i].stretch_eff = 0.9f; t[i].pitch_norm = 0.6f; t[i].gated = 1u;
    }
    mgfx_init(&g);
    for (i = 0; i < 40; i++) mgfx_step(&g, t, 1.0f / 60.0f);
    mgfx_prepare_frame(&g);

    render_full(&g, fb_full, 240);
    render_full(&g, fb_strip, 17); /* awkward non-divisor strip height */
    assert(memcmp(fb_full, fb_strip, sizeof(fb_full)) == 0);

    mgfx_render_band(&g, fb_be, 0, 240, 1);
    for (i = 0; i < MGFX_W * MGFX_H; i++) {
        uint16_t sw = (uint16_t)((fb_full[i] >> 8) | (fb_full[i] << 8));
        assert(fb_be[i] == sw);
    }
    printf("PASS: strip equivalence (h=240 vs h=17) and RGB565 BE swap\n");
}

static void export_previews(void)
{
    static uint16_t fb[MGFX_W * MGFX_H];
    mgfx_state_t g;
    cdsp_voice_telem_t t[4];
    int i;

    struct { const char *name; uint8_t lay, pal; float env, vow, str, pitch; } shots[] = {
        {"tests/out/mouth_idle.ppm",    MGFX_LAYOUT_STAGE,   MGFX_PAL_STUDIO, 0.0f,  0.50f, 0.70f, 0.3f},
        {"tests/out/mouth_ah.ppm",      MGFX_LAYOUT_STAGE,   MGFX_PAL_STUDIO, 0.95f, 0.50f, 0.96f, 0.78f},
        {"tests/out/mouth_oo.ppm",      MGFX_LAYOUT_STAGE,   MGFX_PAL_PASTEL, 0.90f, 0.00f, 0.88f, 0.55f},
        {"tests/out/mouth_ee.ppm",      MGFX_LAYOUT_STAGE,   MGFX_PAL_VELVET, 0.92f, 1.00f, 0.90f, 0.82f},
        {"tests/out/mouth_quartet.ppm", MGFX_LAYOUT_QUARTET, MGFX_PAL_NOIR,   0.88f, 0.42f, 0.85f, 0.60f},
    };
    size_t s;
    for (s = 0; s < sizeof(shots) / sizeof(shots[0]); s++) {
        mgfx_init(&g);
        mgfx_set_style(&g, shots[s].lay, shots[s].pal);
        memset(t, 0, sizeof(t));
        for (i = 0; i < 4; i++) {
            t[i].enabled = 1u;
            t[i].env = shots[s].env * (i == 3 ? 1.0f : (0.68f + 0.09f * (float)i));
            t[i].vowel_eff = shots[s].vow;
            t[i].stretch_eff = shots[s].str;
            t[i].pitch_norm = shots[s].pitch * (0.55f + 0.15f * (float)i);
            t[i].gated = shots[s].env > 0.05f ? 1u : 0u;
        }
        for (i = 0; i < 50; i++) mgfx_step(&g, t, 1.0f / 60.0f);
        mgfx_prepare_frame(&g);
        render_full(&g, fb, 120);
        save_ppm(shots[s].name, fb);
    }
    printf("PASS: exported 5 preview PPM frames to tests/out/\n");
}

int main(void)
{
    test_spring_convergence_and_impulse();
    test_strip_equivalence_and_swap();
    export_previews();
    printf("ALL MOUTH_GFX TESTS PASSED\n");
    return 0;
}
