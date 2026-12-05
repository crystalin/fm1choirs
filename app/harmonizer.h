/* SPDX-License-Identifier: MIT
 * CHOIR-1 contextual 4-part SATB auto-harmonizer and Free Poly allocator.
 * Pure C99, integer + float only (zero double, zero heap allocation). */
#pragma once
#include <stdint.h>

#define HARM_VOICES 4u
#define HARM_MAX_STACK 16u

enum {
    HARM_MODE_CHOIR = 0,
    HARM_MODE_POLY = 1,
    HARM_NMODES = 2
};

enum {
    HARM_STYLE_CHORALE = 0,
    HARM_STYLE_HAUNTED = 1,
    HARM_STYLE_LUSH7 = 2,
    HARM_STYLE_SACRED = 3,
    HARM_STYLE_CHROMATIC = 4,
    HARM_STYLE_UNISON = 5,
    HARM_NSTYLES = 6
};

typedef enum {
    HARM_CQ_MAJ = 0,
    HARM_CQ_MIN,
    HARM_CQ_DIM,
    HARM_CQ_AUG,
    HARM_CQ_SUS4,
    HARM_CQ_SUS2,
    HARM_CQ_MAJ7,
    HARM_CQ_MIN7,
    HARM_CQ_DOM7,
    HARM_CQ_HDIM7,
    HARM_CQ_ADD9,
    HARM_CQ_MADD9,
    HARM_CQ_OPEN5,
    HARM_NCQ
} harm_qual_t;

typedef struct {
    int8_t root;      /* absolute pitch class 0..11, or -1 if none */
    uint8_t qual;     /* harm_qual_t */
} harm_chord_t;

typedef struct {
    uint8_t mode;        /* HARM_MODE_CHOIR / HARM_MODE_POLY */
    uint8_t key;         /* tonic 0..11 (0 = C) */
    uint8_t style;       /* HARM_STYLE_* */
    uint8_t surprise;    /* 0..100: chord novelty / evolution tendency */
    uint8_t voice_count; /* 1..4 active mouths (lead always included) */
    uint8_t scale_lock;  /* 0 = chromatic, 1 = snap lead to style scale */
} harm_cfg_t;

typedef struct {
    int8_t notes[HARM_VOICES]; /* MIDI note per slot: 0=Bass, 1=Tenor, 2=Alto, 3=Soprano(Lead); -1=off */
    uint8_t gate_mask;         /* bit v = voice v currently gated on */
    uint8_t vel[HARM_VOICES];  /* 1..127 velocity per voice */
    uint8_t lead_vel;          /* last lead velocity */
    harm_chord_t chord;        /* current harmony chord (Auto-Choir) */
    char chord_name[12];       /* e.g. "Cmaj7", "Am", "F#dim", "POLY" */
} harm_out_t;

typedef struct {
    harm_cfg_t cfg;
    harm_out_t out;

    /* Auto-Choir legato key stack (raw MIDI notes before scale lock) */
    int8_t stack_raw[HARM_MAX_STACK];
    uint8_t stack_vel[HARM_MAX_STACK];
    uint8_t stack_len;
    int8_t active_lead;        /* quantized active lead MIDI note, -1 if silent */

    /* Harmonic history for contextual transitions */
    harm_chord_t prev_chord;
    harm_chord_t prev2_chord;
    int8_t prev_notes[HARM_VOICES];
    int8_t prev_lead;
    uint8_t has_prev;
    uint8_t reharm_rank;       /* cycles ranked candidates on repeated reharmonize */
    uint32_t rng;              /* deterministic xorshift32 for subtle surprise */

    /* Free Poly voice tracking */
    int8_t poly_raw[HARM_VOICES];
    uint8_t poly_held[HARM_VOICES];
    uint32_t poly_age[HARM_VOICES];
    uint32_t poly_clock;

    /* Hold / drone latch */
    uint8_t hold;
    uint8_t latched;           /* 1 while held only by hold latch */
} harm_state_t;

void harm_init(harm_state_t *h, uint32_t seed);
void harm_set_cfg(harm_state_t *h, const harm_cfg_t *cfg);
void harm_set_hold(harm_state_t *h, uint8_t on);
void harm_all_notes_off(harm_state_t *h);

/* Note events (raw MIDI 0..127, vel 1..127). */
void harm_note_on(harm_state_t *h, int32_t midi_note, uint8_t vel);
void harm_note_off(harm_state_t *h, int32_t midi_note);

/* Cycle to the next best harmonization for the currently active lead note. Returns 1 if changed. */
int harm_reharmonize(harm_state_t *h);

/* Utility helpers. */
int32_t harm_quantize_note(int32_t midi_note, uint8_t key, uint8_t style);
void harm_format_chord(harm_chord_t c, char *buf, uint32_t cap);
const char *harm_style_name(uint8_t style);
const char *harm_key_name(uint8_t key);
