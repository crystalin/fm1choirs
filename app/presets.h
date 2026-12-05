/* SPDX-License-Identifier: MIT
 * CHOIR-1 preset schema and 8 factory choir presets. */
#pragma once
#include <stdint.h>
#include "harmonizer.h"
#include "mouth_gfx.h"

#define CHOIR_NPRESETS 8u

enum {
    PRS_TGT_STRETCH = 0,     /* pressure opens/stretches mouth & harmonic brightness */
    PRS_TGT_VOWEL = 1,       /* pressure shifts vowel forward toward EE */
    PRS_TGT_VIB = 2,         /* pressure deepens vibrato */
    PRS_TGT_PITCH = 3,       /* pressure bends pitch up gently (+1 st max) */
    PRS_TGT_STRETCH_VOW = 4, /* pressure stretches mouth AND sweeps vowel */
    PRS_NTGTS = 5
};

/* Compact integer preset (0..100 normalized fields -> trivial persistence & encoder edits). */
typedef struct {
    char name[14];
    /* Sing (HOME) */
    uint8_t vowel;       /* 0..100: OO..OH..AH..EH..EE */
    uint8_t stretch;     /* 0..100: closed MM hum..wide open belt */
    uint8_t glide;       /* 0..100 -> 0..500 ms */
    uint8_t breath;      /* 0..100 */
    /* Harmony (EDIT) */
    uint8_t mode;        /* HARM_MODE_CHOIR / HARM_MODE_POLY */
    uint8_t key;         /* 0..11 (C..B) */
    uint8_t style;       /* HARM_STYLE_* */
    uint8_t surprise;    /* 0..100 */
    uint8_t voice_count; /* 1..4 */
    uint8_t scale_lock;  /* 0/1 */
    /* Voice (ENV) */
    uint8_t head_size;   /* 0..100 -> 0.72..1.38 (50 = 1.00) */
    uint8_t attack;      /* 0..100 -> 8..600 ms */
    uint8_t release;     /* 0..100 -> 40..2000 ms */
    uint8_t choir_lag;   /* 0..100 -> 0..120 ms */
    /* Vibrato (LFO) */
    uint8_t vib_depth;   /* 0..100 */
    uint8_t vib_rate;    /* 0..100 -> 2.5..8.0 Hz */
    uint8_t humanize;    /* 0..100 */
    uint8_t vib_delay;   /* 0..100 -> 0..1.4 s */
    /* Space (FX) */
    uint8_t rev_mix;     /* 0..100 */
    uint8_t rev_size;    /* 0..100 */
    uint8_t rev_damp;    /* 0..100 */
    uint8_t width;       /* 0..100 */
    /* Visual stage */
    uint8_t layout;      /* MGFX_LAYOUT_* */
    uint8_t palette;     /* MGFX_PAL_* */
} choir_preset_t;

static const choir_preset_t FACTORY_PRESETS[CHOIR_NPRESETS] = {
    {
        "ADULT SWIM",
        44, 76, 36, 22,
        HARM_MODE_CHOIR, 0, HARM_STYLE_CHORALE, 55, 4, 0,
        42, 26, 36, 44,
        34, 49, 44, 28,
        50, 76, 52, 58,
        MGFX_LAYOUT_STAGE, MGFX_PAL_STUDIO
    },
    {
        "GLASS HALL",
        8, 70, 50, 32,
        HARM_MODE_CHOIR, 5, HARM_STYLE_LUSH7, 62, 4, 0,
        46, 42, 56, 58,
        28, 44, 48, 40,
        66, 90, 42, 72,
        MGFX_LAYOUT_STAGE, MGFX_PAL_PASTEL
    },
    {
        "ELASTIC GHOST",
        28, 62, 58, 28,
        HARM_MODE_CHOIR, 9, HARM_STYLE_HAUNTED, 66, 4, 0,
        38, 38, 52, 56,
        46, 42, 70, 32,
        60, 84, 62, 64,
        MGFX_LAYOUT_STAGE, MGFX_PAL_NOIR
    },
    {
        "SACRED STONE",
        52, 82, 24, 16,
        HARM_MODE_CHOIR, 2, HARM_STYLE_SACRED, 45, 4, 0,
        40, 32, 60, 34,
        22, 40, 38, 46,
        64, 88, 58, 52,
        MGFX_LAYOUT_STAGE, MGFX_PAL_VELVET
    },
    {
        "FEVER DREAM",
        82, 86, 54, 24,
        HARM_MODE_CHOIR, 0, HARM_STYLE_CHROMATIC, 78, 4, 0,
        50, 28, 44, 48,
        54, 60, 62, 18,
        54, 78, 38, 76,
        MGFX_LAYOUT_STAGE, MGFX_PAL_VELVET
    },
    {
        "HUMMING ROOM",
        18, 20, 44, 34,
        HARM_MODE_CHOIR, 3, HARM_STYLE_LUSH7, 50, 4, 0,
        42, 40, 46, 52,
        24, 45, 50, 36,
        46, 66, 70, 48,
        MGFX_LAYOUT_STAGE, MGFX_PAL_STUDIO
    },
    {
        "TINY CHERUBS",
        48, 78, 28, 20,
        HARM_MODE_CHOIR, 7, HARM_STYLE_CHORALE, 48, 4, 0,
        82, 22, 34, 30,
        36, 58, 40, 24,
        54, 80, 34, 66,
        MGFX_LAYOUT_STAGE, MGFX_PAL_PASTEL
    },
    {
        "POLY QUARTET",
        46, 74, 14, 18,
        HARM_MODE_POLY, 0, HARM_STYLE_CHORALE, 40, 4, 0,
        42, 14, 28, 0,
        30, 50, 34, 34,
        44, 70, 50, 56,
        MGFX_LAYOUT_QUARTET, MGFX_PAL_STUDIO
    }
};
