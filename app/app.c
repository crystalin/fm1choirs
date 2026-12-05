/* SPDX-License-Identifier: MIT
 * CHOIR-1 — standalone FM-1 vocal ensemble firmware inspired by David Li's Adult Swim Choir.
 * Compiled inside fm1-base's unity build after gfx.c and announce.c. */
#include "fastmath.h"
#include "harmonizer.h"
#include "choir_dsp.h"
#include "mouth_gfx.h"
#include "presets.h"

#define SET_MAGIC 0x43485231u /* "CHR1" */
#define SET_VER 1u

enum {
    PG_SING = 0, /* HOME */
    PG_HARM = 1, /* EDIT */
    PG_VOICE = 2,/* ENV */
    PG_VIB = 3,  /* LFO */
    PG_SPACE = 4,/* FX */
    PG_TOUCH = 5,/* GLO */
    NPAGES = 6
};

static const char *const PAGE_NAME[NPAGES] = {
    "SING", "HARMONY", "VOICE", "VIBRATO", "SPACE", "TOUCH"
};
static const uint8_t PAGE_BTN[NPAGES] = {
    B_HOME, B_EDIT, B_ENV, B_LFO, B_FX, B_GLO
};
static const char *const PRS_TGT_NAME[PRS_NTGTS] = {
    "OPEN", "VOWEL", "VIB", "PITCH", "BOTH"
};

typedef struct {
    uint32_t magic;
    uint8_t ver;
    int8_t octave;           /* -2 .. +2 */
    uint8_t cur_preset;      /* 0 .. CHOIR_NPRESETS - 1 */
    uint8_t prs_target;      /* PRS_TGT_* */
    uint8_t prs_depth;       /* 0..100 */
    int8_t prs_sens;         /* -5..+5 -> touch_sens() */
    uint8_t vel_depth;       /* 0..100 */
    uint8_t rsv;
    choir_preset_t presets[CHOIR_NPRESETS];
} settings_t;

static settings_t set;
static uint8_t set_dirty;

/* Large buffers live in .pool to keep main SRAM lean. */
static cdsp_pool_t dsp_pool PLAT_POOL;
static mgfx_state_t mgfx PLAT_POOL;
static cdsp_t dsp;
static harm_state_t harm;

/* Lock-free main-loop -> audio-ISR snapshot (single writer, single reader). */
typedef struct {
    cdsp_params_t params;
    int8_t notes[CDSP_VOICES];
    uint8_t gate_mask;
    uint8_t enabled_mask;
    uint8_t vel[CDSP_VOICES];
    uint8_t use_lag;
    float v_mod[CDSP_VOICES];
    float s_mod[CDSP_VOICES];
    float vib_mod[CDSP_VOICES];
    float p_mod[CDSP_VOICES];
} audio_snap_t;

static audio_snap_t snap_buf[2];
static volatile uint8_t snap_idx;
static volatile uint32_t snap_seq;
static uint32_t snap_applied;
static volatile uint8_t panic_req;

/* UI / interaction state. */
static struct {
    uint8_t page;
    uint32_t hud_until;
    uint32_t vowel_until;
    uint32_t msg_until;
    char msg[2][24];
    int8_t last_knob;        /* 0..3 for K1..K4 highlight */
    uint32_t knob_until;

    uint32_t keys;
    uint32_t btn;
    uint8_t vel[NKEYS];
    uint8_t prs[NKEYS];
    int32_t last_key;

    /* Long-press timers (0 = not held or already triggered) */
    uint32_t sel_t;
    uint32_t arp_t;
    uint32_t save_t;

    /* External MIDI live modulation */
    float midi_bend;         /* -2..+2 st */
    float midi_ch_at;        /* 0..1 channel aftertouch */
    float midi_cc_vowel;     /* -1..+1 (CC1 offset? mapped 0..1 override when active) */
    float midi_cc_stretch;
    uint8_t midi_has_cc1;
    uint8_t midi_has_cc11;
    uint32_t midi_in_count;

    uint32_t last_frame_ms;
    int32_t last_reharm_ok;
} ui;

/* ----------------------------------------------------------- tiny strings --- */
static void s_copy(char *d, uint32_t cap, const char *s)
{
    uint32_t i = 0u;
    if (!cap) return;
    while (i + 1u < cap && s && s[i]) {
        d[i] = s[i];
        i++;
    }
    d[i] = 0;
}

static void s_cat(char *d, uint32_t cap, const char *s)
{
    uint32_t i = 0u, j = 0u;
    if (!cap || !s) return;
    while (i < cap && d[i]) i++;
    while (i + 1u < cap && s[j]) d[i++] = s[j++];
    d[i] = 0;
}

static void s_int(int32_t v, char *b)
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    if (v < 0) *b++ = '-';
    while (n) *b++ = t[--n];
    *b = 0;
}

static const char *vowel_label(uint8_t v, uint8_t stretch)
{
    if (stretch <= 10u) return "MM";
    if (v < 13u) return "OO";
    if (v < 38u) return "OH";
    if (v < 63u) return "AH";
    if (v < 88u) return "EH";
    return "EE";
}

static inline choir_preset_t *cur_p(void)
{
    return &set.presets[set.cur_preset % CHOIR_NPRESETS];
}

/* ------------------------------------------------------- param conversion --- */
static uint8_t count_to_mask(uint8_t cnt)
{
    switch (cnt) {
    case 1: return 0x08u;
    case 2: return 0x09u;
    case 3: return 0x0Du;
    default: return 0x0Fu;
    }
}

static void preset_to_dsp(const choir_preset_t *pr, cdsp_params_t *dp)
{
    float gn = (float)pr->glide * 0.01f;
    float an = (float)pr->attack * 0.01f;
    float rn = (float)pr->release * 0.01f;

    dp->vowel = ui.midi_has_cc1 ? ui.midi_cc_vowel : ((float)pr->vowel * 0.01f);
    dp->stretch = ui.midi_has_cc11 ? ui.midi_cc_stretch : ((float)pr->stretch * 0.01f);
    dp->glide_ms = gn * gn * 500.0f;
    dp->breath = (float)pr->breath * 0.01f;
    dp->head_size = 0.72f + ((float)pr->head_size * 0.01f) * 0.66f;
    dp->attack_ms = 8.0f + an * an * 592.0f;
    dp->release_ms = 40.0f + rn * rn * 1960.0f;
    dp->choir_lag_ms = (float)pr->choir_lag * 1.2f;
    dp->vib_depth = (float)pr->vib_depth * 0.01f;
    dp->vib_rate_hz = 2.5f + ((float)pr->vib_rate * 0.01f) * 5.5f;
    dp->humanize = (float)pr->humanize * 0.01f;
    dp->vib_delay_s = (float)pr->vib_delay * 0.014f;
    dp->rev_mix = (float)pr->rev_mix * 0.01f;
    dp->rev_size = (float)pr->rev_size * 0.01f;
    dp->rev_damp = (float)pr->rev_damp * 0.01f;
    dp->width = (float)pr->width * 0.01f;
    dp->pitch_bend = ui.midi_bend;
}

static void sync_harm_cfg(void)
{
    const choir_preset_t *pr = cur_p();
    harm_cfg_t hc;
    hc.mode = pr->mode;
    hc.key = pr->key;
    hc.style = pr->style;
    hc.surprise = pr->surprise;
    hc.voice_count = pr->voice_count;
    hc.scale_lock = pr->scale_lock;
    harm_set_cfg(&harm, &hc);
    mgfx_set_style(&mgfx, pr->layout, pr->palette);
}

static void publish_audio(void)
{
    const choir_preset_t *pr = cur_p();
    uint8_t next = (uint8_t)(snap_idx ^ 1u);
    audio_snap_t *s = &snap_buf[next];
    uint32_t v, k;
    float max_p = ui.midi_ch_at;
    float depth = (float)set.prs_depth * 0.01f;

    /* Find strongest active key pressure (in Auto-Choir) for lead & gentle backing follow. */
    for (k = 0u; k < NKEYS; k++) {
        if ((ui.keys >> k) & 1u) {
            float pf = (float)ui.prs[k] * (1.0f / 127.0f);
            if (pf > max_p) max_p = pf;
        }
    }

    preset_to_dsp(pr, &s->params);
    s->gate_mask = harm.out.gate_mask;
    s->enabled_mask = count_to_mask(pr->voice_count);
    s->use_lag = (pr->mode == HARM_MODE_CHOIR) ? 1u : 0u;

    for (v = 0u; v < CDSP_VOICES; v++) {
        float vp = max_p;
        if (pr->mode == HARM_MODE_POLY && harm.poly_raw[v] >= 0) {
            int32_t key_idx = (int32_t)harm.poly_raw[v] - (53 + 12 * set.octave);
            vp = ui.midi_ch_at;
            if (key_idx >= 0 && key_idx < NKEYS && ((ui.keys >> (uint32_t)key_idx) & 1u)) {
                float kp = (float)ui.prs[key_idx] * (1.0f / 127.0f);
                if (kp > vp) vp = kp;
            }
        } else if (pr->mode == HARM_MODE_CHOIR && v < 3u) {
            /* Backing mouths empathetically follow 75% of the lead's mouth stretch! */
            vp = max_p * 0.75f;
        }
        vp *= depth;

        s->notes[v] = harm.out.notes[v];
        s->vel[v] = harm.out.vel[v];
        s->v_mod[v] = 0.0f;
        s->s_mod[v] = 0.0f;
        s->vib_mod[v] = 0.0f;
        s->p_mod[v] = 0.0f;

        switch (set.prs_target) {
        case PRS_TGT_STRETCH:
            s->s_mod[v] = vp * 0.72f;
            break;
        case PRS_TGT_VOWEL:
            s->v_mod[v] = vp * 0.75f;
            break;
        case PRS_TGT_VIB:
            s->vib_mod[v] = vp * 0.90f;
            break;
        case PRS_TGT_PITCH:
            s->p_mod[v] = vp * 1.0f; /* +1 semitone expressive scoop */
            break;
        case PRS_TGT_STRETCH_VOW:
        default:
            s->s_mod[v] = vp * 0.62f;
            s->v_mod[v] = vp * 0.55f;
            break;
        }
    }

    __asm__ volatile("" ::: "memory");
    snap_idx = next;
    snap_seq++;
}

static uint8_t scale_vel(uint32_t raw_vel)
{
    uint32_t d = set.vel_depth; /* 0 = flat 105, 100 = full touch range */
    uint32_t v = (105u * (100u - d) + raw_vel * d) / 100u;
    if (v < 18u) v = 18u;
    if (v > 127u) v = 127u;
    return (uint8_t)v;
}

/* ----------------------------------------------------------- audio render --- */
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    if (panic_req) {
        panic_req = 0u;
        cdsp_panic(&dsp);
    }
    uint32_t seq = snap_seq;
    if (seq != snap_applied) {
        const audio_snap_t *s = &snap_buf[snap_idx];
        uint32_t v;
        cdsp_set_params(&dsp, &s->params);
        for (v = 0u; v < CDSP_VOICES; v++) {
            uint8_t g = (uint8_t)((s->gate_mask >> v) & 1u);
            uint8_t en = (uint8_t)((s->enabled_mask >> v) & 1u);
            cdsp_set_voice(&dsp, v, s->notes[v], g, en, s->vel[v], s->use_lag);
            cdsp_set_voice_expr(&dsp, v, s->v_mod[v], s->s_mod[v], s->vib_mod[v], s->p_mod[v]);
        }
        snap_applied = seq;
    }
    cdsp_render(&dsp, lr, n, master_q12);
}

void app_panic(void)
{
    harm_all_notes_off(&harm);
    panic_req = 1u;
    publish_audio();
}

/* --------------------------------------------------------------- settings --- */
static void settings_defaults(void)
{
    uint32_t i;
    set.magic = SET_MAGIC;
    set.ver = SET_VER;
    set.octave = 0;
    set.cur_preset = 0u;
    set.prs_target = PRS_TGT_STRETCH;
    set.prs_depth = 80u;
    set.prs_sens = 1;
    set.vel_depth = 65u;
    set.rsv = 0u;
    for (i = 0u; i < CHOIR_NPRESETS; i++)
        set.presets[i] = FACTORY_PRESETS[i];
}

static int settings_valid(const settings_t *s)
{
    uint32_t i;
    if (s->magic != SET_MAGIC || s->ver != SET_VER) return 0;
    if (s->octave < -2 || s->octave > 2) return 0;
    if (s->cur_preset >= CHOIR_NPRESETS) return 0;
    if (s->prs_target >= PRS_NTGTS) return 0;
    if (s->prs_depth > 100u || s->vel_depth > 100u) return 0;
    if (s->prs_sens < -5 || s->prs_sens > 5) return 0;
    for (i = 0u; i < CHOIR_NPRESETS; i++) {
        const choir_preset_t *p = &s->presets[i];
        if (p->mode >= HARM_NMODES || p->key >= 12u || p->style >= HARM_NSTYLES) return 0;
        if (p->voice_count < 1u || p->voice_count > 4u) return 0;
        if (p->layout >= MGFX_NLAYOUTS || p->palette >= MGFX_NPALS) return 0;
        if (p->vowel > 100u || p->stretch > 100u || p->rev_mix > 100u) return 0;
    }
    return 1;
}

static void settings_load(void)
{
    if (plat_store_load(OBJ_SETTINGS, &set, sizeof set) != (int)sizeof set || !settings_valid(&set))
        settings_defaults();
}

void app_init(void)
{
    settings_load();
    harm_init(&harm, 0x2026C401u);
    cdsp_init(&dsp, &dsp_pool, 0x2026C401u);
    mgfx_init(&mgfx);
    sync_harm_cfg();
    publish_audio();
}

/* ----------------------------------------------------------- announcements --- */
void app_say(const char *a, const char *b)
{
    char t[56];
    s_copy(ui.msg[0], sizeof(ui.msg[0]), a ? a : "");
    s_copy(ui.msg[1], sizeof(ui.msg[1]), b ? b : "");
    ui.msg_until = plat_ms() + 1250u;
    if (ann_on()) {
        t[0] = 0;
        s_cat(t, sizeof(t), ui.msg[0]);
        if (ui.msg[1][0]) {
            s_cat(t, sizeof(t), " ");
            s_cat(t, sizeof(t), ui.msg[1]);
        }
        ann_say(t, 0, ANN_NOW);
    }
}

static void speak_status(void)
{
    if (ann_on() && ann_where()) {
        char t[96];
        const choir_preset_t *pr = cur_p();
        t[0] = 0;
        s_cat(t, sizeof(t), APP_NAME ". ");
        s_cat(t, sizeof(t), pr->name);
        s_cat(t, sizeof(t), ". ");
        s_cat(t, sizeof(t), pr->mode == HARM_MODE_POLY ? "POLY" : harm_style_name(pr->style));
        s_cat(t, sizeof(t), ". VOWEL ");
        s_cat(t, sizeof(t), vowel_label(pr->vowel, pr->stretch));
        ann_say(t, 0, ANN_NOW);
    }
    ann_tick(plat_ms());
}

/* ------------------------------------------------------------- MIDI input --- */
static void poll_midi(void)
{
    uint32_t pkt;
    int port;
    int dirty_audio = 0;
    choir_preset_t *pr = cur_p();

    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = (pkt >> 8) & 0xFFu;
        uint32_t d1 = (pkt >> 16) & 0x7Fu;
        uint32_t d2 = (pkt >> 24) & 0x7Fu;
        uint32_t hi = st & 0xF0u;
        (void)port;
        if (st >= 0xF8u)
            continue;
        ui.midi_in_count++;

        if (hi == 0x90u && d2 > 0u) {
            harm_note_on(&harm, (int32_t)d1, scale_vel(d2));
            mgfx_impulse(&mgfx, harm.out.gate_mask, 0.55f + 0.45f * ((float)d2 * (1.0f / 127.0f)));
            dirty_audio = 1;
        } else if (hi == 0x80u || (hi == 0x90u && d2 == 0u)) {
            harm_note_off(&harm, (int32_t)d1);
            dirty_audio = 1;
        } else if (hi == 0xE0u) {
            int32_t pb = (int32_t)((d2 << 7) | d1) - 8192;
            ui.midi_bend = (float)pb * (2.0f / 8192.0f);
            dirty_audio = 1;
        } else if (hi == 0xD0u) {
            ui.midi_ch_at = (float)d1 * (1.0f / 127.0f);
            dirty_audio = 1;
        } else if (hi == 0xA0u) {
            ui.midi_ch_at = (float)d2 * (1.0f / 127.0f);
            dirty_audio = 1;
        } else if (hi == 0xB0u) {
            uint8_t pct = (uint8_t)(d2 * 100u / 127u);
            switch (d1) {
            case 1u:  /* Mod wheel -> Vowel */
                ui.midi_cc_vowel = (float)d2 * (1.0f / 127.0f);
                ui.midi_has_cc1 = 1u;
                pr->vowel = pct;
                dirty_audio = 1;
                break;
            case 2u:  /* Breath controller */
            case 11u: /* Expression -> Stretch/Openness */
                ui.midi_cc_stretch = (float)d2 * (1.0f / 127.0f);
                ui.midi_has_cc11 = 1u;
                pr->stretch = pct;
                dirty_audio = 1;
                break;
            case 5u:  /* Portamento / Glide */
                pr->glide = pct;
                dirty_audio = 1;
                break;
            case 64u: /* Sustain -> Hold/Drone */
                harm_set_hold(&harm, d2 >= 64u ? 1u : 0u);
                dirty_audio = 1;
                break;
            case 71u: /* Breath noise */
                pr->breath = pct;
                dirty_audio = 1;
                break;
            case 91u: /* Reverb mix */
                pr->rev_mix = pct;
                dirty_audio = 1;
                break;
            case 120u:
            case 123u:
                harm_all_notes_off(&harm);
                dirty_audio = 1;
                break;
            default:
                break;
            }
        }
    }
    if (dirty_audio)
        publish_audio();
}

/* ----------------------------------------------------------- knob editing --- */
static uint8_t step_u8(uint8_t cur, int32_t d, int32_t lo, int32_t hi, int32_t mul)
{
    return (uint8_t)clamp((int32_t)cur + d * mul, lo, hi);
}

static void knob_edit(int k, int32_t d)
{
    choir_preset_t *pr = cur_p();
    int32_t now = (int32_t)plat_ms();
    int sync_h = 0;

    ui.last_knob = (int8_t)k;
    ui.knob_until = (uint32_t)now + 700u;
    ui.hud_until = (uint32_t)now + 2600u;

    switch (ui.page) {
    case PG_SING:
        if (k == 0) { pr->vowel = step_u8(pr->vowel, d, 0, 100, 3); ui.midi_has_cc1 = 0u; }
        else if (k == 1) { pr->stretch = step_u8(pr->stretch, d, 0, 100, 3); ui.midi_has_cc11 = 0u; }
        else if (k == 2) pr->glide = step_u8(pr->glide, d, 0, 100, 3);
        else pr->breath = step_u8(pr->breath, d, 0, 100, 3);
        break;
    case PG_HARM:
        if (k == 0) { pr->mode = (uint8_t)((pr->mode + (d > 0 ? 1 : HARM_NMODES - 1)) % HARM_NMODES); sync_h = 1; }
        else if (k == 1) { pr->key = (uint8_t)((pr->key + (d % 12) + 12) % 12); sync_h = 1; }
        else if (k == 2) { pr->style = (uint8_t)((pr->style + (d % HARM_NSTYLES) + HARM_NSTYLES) % HARM_NSTYLES); sync_h = 1; }
        else { pr->surprise = step_u8(pr->surprise, d, 0, 100, 4); sync_h = 1; }
        break;
    case PG_VOICE:
        if (k == 0) pr->head_size = step_u8(pr->head_size, d, 0, 100, 3);
        else if (k == 1) pr->attack = step_u8(pr->attack, d, 0, 100, 3);
        else if (k == 2) pr->release = step_u8(pr->release, d, 0, 100, 3);
        else pr->choir_lag = step_u8(pr->choir_lag, d, 0, 100, 4);
        break;
    case PG_VIB:
        if (k == 0) pr->vib_depth = step_u8(pr->vib_depth, d, 0, 100, 3);
        else if (k == 1) pr->vib_rate = step_u8(pr->vib_rate, d, 0, 100, 3);
        else if (k == 2) pr->humanize = step_u8(pr->humanize, d, 0, 100, 3);
        else pr->vib_delay = step_u8(pr->vib_delay, d, 0, 100, 4);
        break;
    case PG_SPACE:
        if (k == 0) pr->rev_mix = step_u8(pr->rev_mix, d, 0, 100, 3);
        else if (k == 1) pr->rev_size = step_u8(pr->rev_size, d, 0, 100, 3);
        else if (k == 2) pr->rev_damp = step_u8(pr->rev_damp, d, 0, 100, 3);
        else pr->width = step_u8(pr->width, d, 0, 100, 3);
        break;
    case PG_TOUCH:
        if (k == 0) set.prs_target = (uint8_t)((set.prs_target + (d % PRS_NTGTS) + PRS_NTGTS) % PRS_NTGTS);
        else if (k == 1) set.prs_depth = step_u8(set.prs_depth, d, 0, 100, 4);
        else if (k == 2) {
            set.prs_sens = (int8_t)clamp(set.prs_sens + d, -5, 5);
            touch_sens(set.prs_sens);
        } else {
            set.vel_depth = step_u8(set.vel_depth, d, 0, 100, 4);
        }
        break;
    default:
        break;
    }

    set_dirty = 1u;
    if (sync_h)
        sync_harm_cfg();
    publish_audio();
}

static void knob_info(int page, int k, const char **lbl, char *val, uint32_t cap, int32_t *pct)
{
    const choir_preset_t *pr = cur_p();
    char nb[12];
    val[0] = 0;
    *pct = 0;
    *lbl = "";

    switch (page) {
    case PG_SING:
        if (k == 0) { *lbl = "VOWEL"; s_copy(val, cap, vowel_label(pr->vowel, pr->stretch)); *pct = pr->vowel; }
        else if (k == 1) { *lbl = "OPEN"; s_int(pr->stretch, nb); s_copy(val, cap, nb); s_cat(val, cap, "%"); *pct = pr->stretch; }
        else if (k == 2) {
            int32_t ms = ((int32_t)pr->glide * (int32_t)pr->glide * 500) / 10000;
            *lbl = "GLIDE"; s_int(ms, nb); s_copy(val, cap, nb); s_cat(val, cap, "MS"); *pct = pr->glide;
        } else { *lbl = "BREATH"; s_int(pr->breath, nb); s_copy(val, cap, nb); s_cat(val, cap, "%"); *pct = pr->breath; }
        break;
    case PG_HARM:
        if (k == 0) {
            *lbl = "MODE";
            s_copy(val, cap, pr->mode == HARM_MODE_POLY ? "POLY" : "CHOIR");
            *pct = pr->mode == HARM_MODE_POLY ? 100 : 35;
        } else if (k == 1) {
            *lbl = "KEY"; s_copy(val, cap, harm_key_name(pr->key)); *pct = (int32_t)pr->key * 100 / 11;
        } else if (k == 2) {
            *lbl = "STYLE"; s_copy(val, cap, harm_style_name(pr->style)); *pct = (int32_t)pr->style * 100 / (HARM_NSTYLES - 1);
        } else {
            *lbl = "MOTION"; s_int(pr->surprise, nb); s_copy(val, cap, nb); s_cat(val, cap, "%"); *pct = pr->surprise;
        }
        break;
    case PG_VOICE:
        if (k == 0) {
            int32_t hm = 72 + ((int32_t)pr->head_size * 66) / 100;
            *lbl = "HEAD"; s_int(hm, nb); s_copy(val, cap, nb); s_cat(val, cap, "%"); *pct = pr->head_size;
        } else if (k == 1) {
            int32_t ms = 8 + ((int32_t)pr->attack * (int32_t)pr->attack * 592) / 10000;
            *lbl = "ATTACK"; s_int(ms, nb); s_copy(val, cap, nb); s_cat(val, cap, "MS"); *pct = pr->attack;
        } else if (k == 2) {
            int32_t ms = 40 + ((int32_t)pr->release * (int32_t)pr->release * 1960) / 10000;
            *lbl = "REL"; s_int(ms, nb); s_copy(val, cap, nb); s_cat(val, cap, "MS"); *pct = pr->release;
        } else {
            int32_t ms = ((int32_t)pr->choir_lag * 120) / 100;
            *lbl = "LAG"; s_int(ms, nb); s_copy(val, cap, nb); s_cat(val, cap, "MS"); *pct = pr->choir_lag;
        }
        break;
    case PG_VIB:
        if (k == 0) { *lbl = "DEPTH"; s_int(pr->vib_depth, nb); s_copy(val, cap, nb); s_cat(val, cap, "%"); *pct = pr->vib_depth; }
        else if (k == 1) {
            int32_t hz10 = 25 + ((int32_t)pr->vib_rate * 55) / 100;
            *lbl = "RATE"; s_int(hz10 / 10, nb); s_copy(val, cap, nb); s_cat(val, cap, ".");
            s_int(hz10 % 10, nb); s_cat(val, cap, nb); *pct = pr->vib_rate;
        } else if (k == 2) { *lbl = "HUMAN"; s_int(pr->humanize, nb); s_copy(val, cap, nb); s_cat(val, cap, "%"); *pct = pr->humanize; }
        else {
            int32_t d10 = ((int32_t)pr->vib_delay * 14) / 100;
            *lbl = "DELAY"; s_int(d10 / 10, nb); s_copy(val, cap, nb); s_cat(val, cap, ".");
            s_int(d10 % 10, nb); s_cat(val, cap, nb); s_cat(val, cap, "S"); *pct = pr->vib_delay;
        }
        break;
    case PG_SPACE:
        if (k == 0) { *lbl = "REVERB"; s_int(pr->rev_mix, nb); s_copy(val, cap, nb); s_cat(val, cap, "%"); *pct = pr->rev_mix; }
        else if (k == 1) { *lbl = "SIZE"; s_int(pr->rev_size, nb); s_copy(val, cap, nb); s_cat(val, cap, "%"); *pct = pr->rev_size; }
        else if (k == 2) { *lbl = "WARMTH"; s_int(pr->rev_damp, nb); s_copy(val, cap, nb); s_cat(val, cap, "%"); *pct = pr->rev_damp; }
        else { *lbl = "WIDTH"; s_int(pr->width, nb); s_copy(val, cap, nb); s_cat(val, cap, "%"); *pct = pr->width; }
        break;
    case PG_TOUCH:
        if (k == 0) {
            *lbl = "PRESS"; s_copy(val, cap, PRS_TGT_NAME[set.prs_target]);
            *pct = (int32_t)set.prs_target * 100 / (PRS_NTGTS - 1);
        } else if (k == 1) {
            *lbl = "DEPTH"; s_int(set.prs_depth, nb); s_copy(val, cap, nb); s_cat(val, cap, "%"); *pct = set.prs_depth;
        } else if (k == 2) {
            *lbl = "SENS";
            if (set.prs_sens > 0) s_copy(val, cap, "+");
            s_int(set.prs_sens, nb); s_cat(val, cap, nb);
            *pct = (set.prs_sens + 5) * 10;
        } else {
            *lbl = "VELOC"; s_int(set.vel_depth, nb); s_copy(val, cap, nb); s_cat(val, cap, "%"); *pct = set.vel_depth;
        }
        break;
    default:
        break;
    }
}

/* ----------------------------------------------------------- panel & LEDs --- */
static void update_lights(uint32_t btn, uint32_t held_keys)
{
    uint32_t lit_btn = 0u, dim_btn = 0u;
    uint32_t lit_keys = held_keys;
    uint32_t dim_keys = 0u;
    int32_t base = 53 + 12 * set.octave;
    uint32_t v;

    /* Active page button bright; SAVE bright if dirty; PLAY green when Hold latched. */
    lit_btn |= (1u << PAGE_BTN[ui.page]);
    if (set_dirty) lit_btn |= (1u << B_SAVE);
    if (harm.hold) lit_btn |= LED_PLAY_GREEN;
    if (cur_p()->mode == HARM_MODE_POLY) lit_btn |= (1u << B_SEL);
    if (set.octave < 0) lit_btn |= (1u << B_OCTDN);
    if (set.octave > 0) lit_btn |= (1u << B_OCTUP);
    lit_btn |= (btn & ((1u << NB) - 1u));

    /* All other buttons subtly glow in the dark for legibility. */
    dim_btn = ((1u << NB) - 1u) & ~lit_btn;

    /* Show auto-harmonized chord tones softly across the 27 white/black key LEDs! */
    if (harm.out.gate_mask) {
        for (v = 0u; v < HARM_VOICES; v++) {
            int32_t n;
            if (!((harm.out.gate_mask >> v) & 1u)) continue;
            n = harm.out.notes[v];
            if (n < 0) continue;
            /* Fold bass/low notes up an octave if outside visible range so user still sees the harmony tone. */
            while (n < base) n += 12;
            while (n >= base + NKEYS) n -= 12;
            if (n >= base && n < base + NKEYS) {
                uint32_t bit = 1u << (uint32_t)(n - base);
                if (v == 3u && harm.latched)
                    lit_keys |= bit;
                else if (!(lit_keys & bit))
                    dim_keys |= bit;
            }
        }
    }

    plat_lights(lit_btn, lit_keys, dim_btn, dim_keys, 2);
}

static void input(void)
{
    uint32_t keys, btn = plat_buttons(), k, now = plat_ms();
    int32_t e;
    int dirty_audio = 0;
    choir_preset_t *pr = cur_p();

    poll_midi();
    touch_poll();
    keys = touch_keys();

    /* 27 silicone keys (0 = F3 = MIDI 53). */
    for (k = 0u; k < NKEYS; k++) {
        uint32_t bit = 1u << k;
        int32_t note = 53 + (int32_t)k + 12 * set.octave;
        if ((keys & bit) && !(ui.keys & bit)) {
            uint8_t rv = touch_vel(k);
            uint8_t sv = scale_vel(rv);
            if (rv == 0u) rv = 96u;
            ui.vel[k] = rv;
            ui.prs[k] = touch_pressure(k);
            ui.last_key = (int32_t)k;
            harm_note_on(&harm, note, sv);
            mgfx_impulse(&mgfx, harm.out.gate_mask, 0.45f + 0.55f * ((float)rv * (1.0f / 127.0f)));
            plat_midi_send(0x09u | (0x90u << 8) | ((uint32_t)note << 16) | ((uint32_t)rv << 24), TO_USB);
            dirty_audio = 1;
        } else if (!(keys & bit) && (ui.keys & bit)) {
            ui.prs[k] = 0u;
            harm_note_off(&harm, note);
            plat_midi_send(0x08u | (0x80u << 8) | ((uint32_t)note << 16), TO_USB);
            dirty_audio = 1;
        } else if ((keys & bit)) {
            uint8_t p_now = touch_pressure(k);
            if (p_now != ui.prs[k]) {
                ui.prs[k] = p_now;
                plat_midi_send(0x0Au | (0xA0u << 8) | ((uint32_t)note << 16) | ((uint32_t)p_now << 24), TO_USB);
                dirty_audio = 1;
            }
        }
    }

    /* Buttons (rising edge). */
    for (k = 0u; k < NB; k++) {
        uint32_t bit = 1u << k;
        int pg;
        if (!(btn & bit) || (ui.btn & bit))
            continue;

        for (pg = 0; pg < NPAGES; pg++) {
            if (PAGE_BTN[pg] == k) {
                ui.page = (uint8_t)pg;
                ui.hud_until = now + 2600u;
                ui.last_knob = -1;
                if (ann_on()) ann_say(PAGE_NAME[pg], 0, ANN_NOW);
                break;
            }
        }
        if (pg < NPAGES)
            continue;

        if (k == B_OCTDN || k == B_OCTUP) {
            int32_t no = clamp(set.octave + (k == B_OCTUP ? 1 : -1), -2, 2);
            if (no != set.octave) {
                char ot[4];
                harm_all_notes_off(&harm);
                set.octave = (int8_t)no;
                set_dirty = 1u;
                ot[0] = no < 0 ? '-' : '+';
                ot[1] = (char)('0' + (no < 0 ? -no : no));
                ot[2] = 0;
                app_say("OCTAVE", ot);
                dirty_audio = 1;
            }
        } else if (k == B_PLAY) {
            harm_set_hold(&harm, (uint8_t)!harm.hold);
            app_say("HOLD", harm.hold ? "ON" : "OFF");
            dirty_audio = 1;
        } else if (k == B_SEQ) {
            ui.last_reharm_ok = harm_reharmonize(&harm);
            if (ui.last_reharm_ok) {
                mgfx_impulse(&mgfx, 0x07u, 0.85f); /* bounce the 3 backing mouths! */
                app_say("CHORD", harm.out.chord_name);
                dirty_audio = 1;
            }
        } else if (k == B_REC) {
            pr->palette = (uint8_t)((pr->palette + 1u) % MGFX_NPALS);
            mgfx_set_style(&mgfx, pr->layout, pr->palette);
            set_dirty = 1u;
            app_say("STAGE", mgfx_palette_name(pr->palette));
        } else if (k == B_SEL) {
            ui.sel_t = now ? now : 1u;
        } else if (k == B_ARP) {
            ui.arp_t = now ? now : 1u;
        } else if (k == B_SAVE) {
            ui.save_t = now ? now : 1u;
        }
    }

    /* Long/short press: SEL (short = CHOIR/POLY, hold 0.6s = Scale Lock). */
    if (ui.sel_t) {
        if ((btn >> B_SEL) & 1u) {
            if (now - ui.sel_t >= 600u) {
                ui.sel_t = 0u;
                pr->scale_lock ^= 1u;
                set_dirty = 1u;
                sync_harm_cfg();
                app_say("SCALE LOCK", pr->scale_lock ? "ON" : "OFF");
                dirty_audio = 1;
            }
        } else {
            ui.sel_t = 0u;
            pr->mode = (uint8_t)(pr->mode == HARM_MODE_CHOIR ? HARM_MODE_POLY : HARM_MODE_CHOIR);
            set_dirty = 1u;
            sync_harm_cfg();
            app_say("MODE", pr->mode == HARM_MODE_POLY ? "FREE POLY" : "AUTO CHOIR");
            dirty_audio = 1;
        }
    }

    /* Long/short press: ARP (short = active mouths 4->3->2->1->4, hold 0.6s = Layout STAGE/QUARTET). */
    if (ui.arp_t) {
        if ((btn >> B_ARP) & 1u) {
            if (now - ui.arp_t >= 600u) {
                ui.arp_t = 0u;
                pr->layout = (uint8_t)((pr->layout + 1u) % MGFX_NLAYOUTS);
                mgfx_set_style(&mgfx, pr->layout, pr->palette);
                set_dirty = 1u;
                app_say("LAYOUT", mgfx_layout_name(pr->layout));
            }
        } else {
            char vt[4];
            ui.arp_t = 0u;
            pr->voice_count = pr->voice_count <= 1u ? 4u : (uint8_t)(pr->voice_count - 1u);
            set_dirty = 1u;
            sync_harm_cfg();
            s_int(pr->voice_count, vt);
            app_say("MOUTHS", vt);
            dirty_audio = 1;
        }
    }

    /* Long/short press: SAVE (short = save flash, hold 1.5s = reset current preset to factory). */
    if (ui.save_t) {
        if ((btn >> B_SAVE) & 1u) {
            if (now - ui.save_t >= 1500u) {
                ui.save_t = 0u;
                set.presets[set.cur_preset] = FACTORY_PRESETS[set.cur_preset];
                set_dirty = 1u;
                sync_harm_cfg();
                mgfx_impulse(&mgfx, 0x0Fu, 0.7f);
                app_say("RESET", cur_p()->name);
                dirty_audio = 1;
            }
        } else {
            ui.save_t = 0u;
            if (plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0) {
                set_dirty = 0u;
                app_say("SAVED", cur_p()->name);
            } else {
                app_say("SAVE", "FAILED");
            }
        }
    }

    /* Encoders: PRESET, ALGO (always vowel), SELECT (always style), K1..K4 (current page). */
    if ((e = plat_enc(EN_PRESET)) != 0) {
        int32_t np = ((int32_t)set.cur_preset + (e % (int32_t)CHOIR_NPRESETS) + (int32_t)CHOIR_NPRESETS)
                   % (int32_t)CHOIR_NPRESETS;
        set.cur_preset = (uint8_t)np;
        ui.midi_has_cc1 = 0u;
        ui.midi_has_cc11 = 0u;
        set_dirty = 1u;
        sync_harm_cfg();
        mgfx_impulse(&mgfx, 0x0Fu, 0.6f);
        app_say("PRESET", cur_p()->name);
        dirty_audio = 1;
    }
    if ((e = plat_enc(EN_ALGO)) != 0) {
        pr = cur_p();
        pr->vowel = step_u8(pr->vowel, e, 0, 100, 3);
        ui.midi_has_cc1 = 0u;
        ui.vowel_until = now + 1400u;
        set_dirty = 1u;
        dirty_audio = 1;
    }
    if ((e = plat_enc(EN_SELECT)) != 0) {
        pr = cur_p();
        pr->style = (uint8_t)(((int32_t)pr->style + (e % (int32_t)HARM_NSTYLES) + (int32_t)HARM_NSTYLES)
                              % (int32_t)HARM_NSTYLES);
        set_dirty = 1u;
        sync_harm_cfg();
        app_say("STYLE", harm_style_name(pr->style));
        dirty_audio = 1;
    }
    for (k = 0u; k < 4u; k++) {
        if ((e = plat_enc((int)(EN_K1 + k))) != 0)
            knob_edit((int)k, e);
    }

    ui.keys = keys;
    ui.btn = btn;
    if (dirty_audio)
        publish_audio();
    update_lights(btn, keys);
}

void app_input_only(void) { input(); }

/* --------------------------------------------------------------- drawing --- */
static void draw_top_overlay(int32_t by, int32_t bh, uint32_t now, uint16_t accent)
{
    const choir_preset_t *pr = cur_p();
    char rbuf[24];
    int32_t rw;

    if (ui.msg_until && now < ui.msg_until) {
        /* Centered sleek toast pill. */
        char line[48];
        int32_t tw, px, pw;
        line[0] = 0;
        s_copy(line, sizeof(line), ui.msg[0]);
        if (ui.msg[1][0]) {
            s_cat(line, sizeof(line), " ");
            s_cat(line, sizeof(line), ui.msg[1]);
        }
        tw = text_w(&FONT_XS, line);
        pw = tw + 18;
        if (pw > 228) pw = 228;
        px = (240 - pw) / 2;
        mgfx_darken_rect(cv_px, by, bh, px, 4, pw, 19, 8, 10, 14, 212, 1);
        cv_rect(px, 4, pw, 1, accent);
        cv_text(px + (pw - tw) / 2, 6, &FONT_XS, line, C_WHITE);
        return;
    }

    /* Minimal chord / title pill (top-left). */
    const char *ltxt = (harm.out.gate_mask && pr->mode == HARM_MODE_CHOIR)
                       ? harm.out.chord_name
                       : (harm.out.gate_mask ? "POLY" : APP_NAME);
    uint16_t lcol = harm.out.gate_mask ? accent : RGB(190, 198, 206);
    int32_t lw = text_w(&FONT_B, ltxt);
    mgfx_darken_rect(cv_px, by, bh, 5, 4, lw + 12, 20, 6, 8, 12, 138, 1);
    cv_text(11, 5, &FONT_B, ltxt, lcol);

    /* Minimal key / style / flags badge (top-right). */
    rbuf[0] = 0;
    if (pr->mode == HARM_MODE_POLY) {
        s_copy(rbuf, sizeof(rbuf), "POLY");
    } else {
        s_copy(rbuf, sizeof(rbuf), harm_key_name(pr->key));
        s_cat(rbuf, sizeof(rbuf), " ");
        s_cat(rbuf, sizeof(rbuf), harm_style_name(pr->style));
    }
    if (pr->scale_lock) s_cat(rbuf, sizeof(rbuf), " L");
    if (harm.hold) s_cat(rbuf, sizeof(rbuf), " H");
    rw = text_w(&FONT_XS, rbuf);
    mgfx_darken_rect(cv_px, by, bh, 235 - (rw + 10), 5, rw + 10, 17, 6, 8, 12, 142, 1);
    cv_text(235 - rw - 5, 6, &FONT_XS, rbuf, harm.hold ? RGB(130, 240, 162) : RGB(188, 196, 206));
}

static void draw_bottom_overlay(int32_t by, int32_t bh, uint32_t now, uint16_t accent)
{
    const choir_preset_t *pr = cur_p();
    int show_hud = (ui.hud_until && now < ui.hud_until);
    int show_vow = (!show_hud && ui.vowel_until && now < ui.vowel_until);

    if (show_vow) {
        /* Compact floating vowel morph bar (OO - OH - AH - EH - EE) when ALGO turns. */
        static const char *const VN[5] = {"OO", "OH", "AH", "EH", "EE"};
        int32_t i, bar_y = 208 - by;
        int32_t cx = 24 + ((int32_t)pr->vowel * 192) / 100;
        mgfx_darken_rect(cv_px, by, bh, 12, 202, 216, 32, 8, 10, 14, 198, 1);
        cv_rect(12, 202 - by, 216, 1, accent);
        for (i = 0; i < 5; i++) {
            int32_t lx = 24 + i * 48 - text_w(&FONT_XS, VN[i]) / 2;
            cv_text(lx, bar_y, &FONT_XS, VN[i], RGB(180, 186, 196));
        }
        cv_rect(24, bar_y + 15, 192, 3, RGB(58, 64, 74));
        cv_rect(24, bar_y + 15, cx - 24, 3, accent);
        cv_rect(cx - 3, bar_y + 12, 6, 9, C_WHITE);
        return;
    }

    if (!show_hud) {
        /* Tiny unobtrusive bottom-right vowel chip when playing fullscreen mouths. */
        if (harm.out.gate_mask || pr->voice_count < 4u) {
            char chip[14];
            char nb[4];
            int32_t cw;
            s_copy(chip, sizeof(chip), vowel_label(pr->vowel, pr->stretch));
            if (pr->voice_count < 4u) {
                s_cat(chip, sizeof(chip), " x");
                s_int(pr->voice_count, nb);
                s_cat(chip, sizeof(chip), nb);
            }
            cw = text_w(&FONT_XS, chip);
            mgfx_darken_rect(cv_px, by, bh, 235 - (cw + 10), 218, cw + 10, 17, 6, 8, 12, 136, 1);
            cv_text(235 - cw - 5, 219 - by, &FONT_XS, chip, RGB(214, 218, 224));
        }
        return;
    }

    /* Full translucent parameter deck: y = 176..240 (local row 56..120 inside bottom strip). */
    const int32_t top = 176;
    const int32_t ly = top - by;
    int32_t i;
    char ptag[20];
    char nb[4];

    mgfx_darken_rect(cv_px, by, bh, 0, top, 240, 240 - top, 7, 9, 13, 214, 1);
    cv_rect(0, ly, 240, 1, accent);

    /* Deck header: page name, 6 tiny page dots, preset number & name. */
    cv_text(8, ly + 3, &FONT_XS, PAGE_NAME[ui.page], accent);
    for (i = 0; i < NPAGES; i++)
        cv_rect(76 + i * 7, ly + 8, 4, 4, i == ui.page ? accent : RGB(68, 74, 84));
    s_int(set.cur_preset + 1, nb);
    s_copy(ptag, sizeof(ptag), nb);
    s_cat(ptag, sizeof(ptag), " ");
    s_cat(ptag, sizeof(ptag), pr->name);
    cv_text(233 - text_w(&FONT_XS, ptag), ly + 3, &FONT_XS, ptag, RGB(180, 188, 198));
    cv_rect(6, ly + 19, 228, 1, RGB(44, 48, 56));

    /* 4 knob columns (K1..K4): FONT_T micro label + FONT_XS value + accent bar. */
    for (i = 0; i < 4; i++) {
        const char *lbl;
        char val[16];
        int32_t pct;
        int32_t cx = 6 + i * 58;
        int32_t bw = 52;
        int active = (ui.last_knob == i && now < ui.knob_until);
        int32_t fill;

        knob_info(ui.page, i, &lbl, val, sizeof(val), &pct);
        pct = clamp(pct, 0, 100);
        fill = (pct * bw) / 100;

        cv_text(cx + (bw - text_w(&FONT_T, lbl)) / 2, ly + 22, &FONT_T, lbl,
                active ? C_WHITE : RGB(154, 162, 174));
        cv_text(cx + (bw - text_w(&FONT_XS, val)) / 2, ly + 35, &FONT_XS, val,
                active ? accent : C_WHITE);
        cv_rect(cx, ly + 53, bw, 5, RGB(42, 46, 54));
        if (fill > 0)
            cv_rect(cx, ly + 53, fill, 5, active ? C_WHITE : accent);
    }
}

static void draw_frame(uint32_t now)
{
    uint16_t accent = mgfx_accent_rgb565(cur_p()->palette);

    mgfx_prepare_frame(&mgfx);

    /* Strip 0: top half (y = 0..119) */
    lcd_sync();
    cv_w = 240u; cv_h = 120u; cv_oy = 0; cv_y0 = 0; cv_y1 = 120;
    mgfx_render_band(&mgfx, cv_px, 0, 120, 1);
    draw_top_overlay(0, 120, now, accent);
    cv_blit(0, 0);

    /* Strip 1: bottom half (y = 120..239) — CPU draws while top DMA may still transfer?
     * cv_px is shared so wait cleanly via lcd_sync right before writing strip 1. */
    lcd_sync();
    cv_w = 240u; cv_h = 120u; cv_oy = 0; cv_y0 = 0; cv_y1 = 120;
    mgfx_render_band(&mgfx, cv_px, 120, 120, 1);
    draw_bottom_overlay(120, 120, now, accent);
    cv_blit(0, 120);
}

void app_ui_init(void)
{
    touch_sens(set.prs_sens);
    touch_on(1);
    ui.page = PG_SING;
    ui.last_knob = -1;
    ui.last_frame_ms = plat_ms();
    mgfx_set_style(&mgfx, cur_p()->layout, cur_p()->palette);
    lcd_fill(0, 0, 240, 240, C_BLACK);
    draw_frame(plat_ms());
}

void app_frame(void)
{
    uint32_t now = plat_ms();
    uint32_t elapsed = now - ui.last_frame_ms;
    float dt = elapsed > 0u ? (float)elapsed * 0.001f : (1.0f / 60.0f);
    cdsp_voice_telem_t telem_copy[CDSP_VOICES];
    uint32_t i;

    ui.last_frame_ms = now;
    input();
    speak_status();

    for (i = 0u; i < CDSP_VOICES; i++)
        telem_copy[i] = dsp.telem[i];
    mgfx_step(&mgfx, telem_copy, dt);
    draw_frame(now);
}

/* -------------------------------------------------- host simulator checks --- */
#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    const choir_preset_t *pr = cur_p();
    if (!strcmp(what, "octave"))      *got = set.octave;
    else if (!strcmp(what, "preset")) *got = (int)set.cur_preset;
    else if (!strcmp(what, "vowel"))  *got = (int)pr->vowel;
    else if (!strcmp(what, "stretch"))*got = (int)pr->stretch;
    else if (!strcmp(what, "mode"))   *got = (int)pr->mode;
    else if (!strcmp(what, "style"))  *got = (int)pr->style;
    else if (!strcmp(what, "key"))    *got = (int)pr->key;
    else if (!strcmp(what, "scale"))  *got = (int)pr->scale_lock;
    else if (!strcmp(what, "mouths")) *got = (int)pr->voice_count;
    else if (!strcmp(what, "layout")) *got = (int)pr->layout;
    else if (!strcmp(what, "palette"))*got = (int)pr->palette;
    else if (!strcmp(what, "page"))   *got = (int)ui.page;
    else if (!strcmp(what, "hold"))   *got = (int)harm.hold;
    else if (!strcmp(what, "gates"))  *got = (int)harm.out.gate_mask;
    else if (!strcmp(what, "lead"))   *got = (int)harm.out.notes[3];
    else if (!strcmp(what, "chord_root")) *got = (int)harm.out.chord.root;
    else if (!strcmp(what, "reharm")) *got = (int)ui.last_reharm_ok;
    else if (!strcmp(what, "dirty"))  *got = (int)set_dirty;
    else if (!strcmp(what, "vel"))    *got = (int)ui.vel[ui.last_key];
    else if (!strcmp(what, "prs"))    *got = (int)ui.prs[ui.last_key];
    else if (!strcmp(what, "open_pct")) *got = (int)(mgfx.m[3].open.pos * 100.0f);
    else return 0;
    return 1;
}
#endif
