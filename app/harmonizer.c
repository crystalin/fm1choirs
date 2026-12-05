/* SPDX-License-Identifier: MIT
 * CHOIR-1 contextual 4-part SATB auto-harmonizer and Free Poly allocator. */
#include "harmonizer.h"

/* Chord pitch-class intervals relative to root. len is 2..4. */
typedef struct {
    uint8_t len;
    int8_t iv[4];
    uint8_t has_third;   /* index of 3rd/sus in iv (1) */
    uint8_t has_seventh; /* 1 if iv[3] is a color tone (7th/9th) */
    const char *suffix;
} cq_def_t;

static const cq_def_t CQ_DEFS[HARM_NCQ] = {
    {3, {0, 4, 7, 0},  1, 0, ""},      /* MAJ */
    {3, {0, 3, 7, 0},  1, 0, "m"},     /* MIN */
    {3, {0, 3, 6, 0},  1, 0, "dim"},   /* DIM */
    {3, {0, 4, 8, 0},  1, 0, "aug"},   /* AUG */
    {3, {0, 5, 7, 0},  1, 0, "sus4"},  /* SUS4 */
    {3, {0, 2, 7, 0},  1, 0, "sus2"},  /* SUS2 */
    {4, {0, 4, 7, 11}, 1, 1, "maj7"},  /* MAJ7 */
    {4, {0, 3, 7, 10}, 1, 1, "m7"},    /* MIN7 */
    {4, {0, 4, 7, 10}, 1, 1, "7"},     /* DOM7 */
    {4, {0, 3, 6, 10}, 1, 1, "m7b5"},  /* HDIM7 */
    {4, {0, 4, 7, 2},  1, 1, "add9"},  /* ADD9 */
    {4, {0, 3, 7, 2},  1, 1, "madd9"}, /* MADD9 */
    {2, {0, 7, 0, 0},  0, 0, "5"},     /* OPEN5 */
};

static const char *const NOTE_NAMES[12] = {
    "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"
};

static const char *const STYLE_NAMES[HARM_NSTYLES] = {
    "CHORALE", "HAUNTED", "LUSH 7", "SACRED", "CHROMA", "UNISON"
};

/* Scale bitmasks (bit i = semitone i from tonic). */
static const uint16_t STYLE_SCALE[HARM_NSTYLES] = {
    0x0AB5u, /* CHORALE: Major      0,2,4,5,7,9,11 */
    0x05ADu, /* HAUNTED: Nat Minor  0,2,3,5,7,8,10 */
    0x0AB5u, /* LUSH 7:  Major      0,2,4,5,7,9,11 */
    0x06B5u, /* SACRED:  Mixolydian 0,2,4,5,7,9,10 */
    0x0FFFu, /* CHROMA:  Chromatic  all 12 */
    0x0AB5u, /* UNISON:  Major      0,2,4,5,7,9,11 */
};

typedef struct {
    int8_t deg;   /* semitones above key 0..11 */
    uint8_t qual; /* harm_qual_t */
    int16_t base; /* prior weight (higher = more idiomatic for the style) */
    uint8_t color;/* 0 = core diatonic, 1 = secondary/borrowed color */
} deg_chord_t;

static const deg_chord_t CAT_CHORALE[] = {
    {0, HARM_CQ_MAJ,  120, 0}, {9, HARM_CQ_MIN,  112, 0}, {5, HARM_CQ_MAJ,  114, 0},
    {7, HARM_CQ_MAJ,  116, 0}, {2, HARM_CQ_MIN,  104, 0}, {4, HARM_CQ_MIN,   98, 0},
    {11, HARM_CQ_DIM,  74, 0}, {7, HARM_CQ_DOM7,  96, 0}, {5, HARM_CQ_MAJ7,  88, 0},
    {2, HARM_CQ_MIN7,  86, 0}, {9, HARM_CQ_MIN7,  86, 0}, {0, HARM_CQ_SUS4,  76, 0},
    {7, HARM_CQ_SUS4,  82, 0},
    /* Borrowed & secondary dominants */
    {2, HARM_CQ_MAJ,   66, 1}, {4, HARM_CQ_MAJ,   66, 1}, {9, HARM_CQ_MAJ,   62, 1},
    {0, HARM_CQ_DOM7,  60, 1}, {5, HARM_CQ_MIN,   68, 1}, {8, HARM_CQ_MAJ,   62, 1},
    {10, HARM_CQ_MAJ,  64, 1}, {3, HARM_CQ_MAJ,   54, 1}, {0, HARM_CQ_MIN,   52, 1},
    {1, HARM_CQ_MAJ,   48, 1},
};

static const deg_chord_t CAT_HAUNTED[] = {
    {0, HARM_CQ_MIN,  122, 0}, {8, HARM_CQ_MAJ,  114, 0}, {5, HARM_CQ_MIN,  112, 0},
    {10, HARM_CQ_MAJ, 108, 0}, {3, HARM_CQ_MAJ,  106, 0}, {7, HARM_CQ_MIN,  100, 0},
    {7, HARM_CQ_MAJ,  104, 0}, {2, HARM_CQ_DIM,   82, 0}, {2, HARM_CQ_MIN,   90, 0},
    {5, HARM_CQ_MAJ,   92, 0}, {0, HARM_CQ_SUS4,  84, 0}, {8, HARM_CQ_MAJ7,  98, 0},
    {0, HARM_CQ_MADD9, 94, 0}, {5, HARM_CQ_MIN7,  90, 0}, {7, HARM_CQ_DOM7,  86, 0},
    /* Eerie modal turns */
    {1, HARM_CQ_MAJ,   74, 1}, {0, HARM_CQ_MAJ,   64, 1}, {4, HARM_CQ_MIN,   58, 1},
    {6, HARM_CQ_DIM,   52, 1}, {9, HARM_CQ_HDIM7, 60, 1}, {11, HARM_CQ_DIM,  56, 1},
};

static const deg_chord_t CAT_LUSH7[] = {
    {0, HARM_CQ_MAJ7,  122, 0}, {0, HARM_CQ_ADD9,  118, 0}, {9, HARM_CQ_MIN7,  116, 0},
    {9, HARM_CQ_MADD9, 110, 0}, {5, HARM_CQ_MAJ7,  118, 0}, {5, HARM_CQ_ADD9,  110, 0},
    {2, HARM_CQ_MIN7,  112, 0}, {2, HARM_CQ_MADD9, 104, 0}, {4, HARM_CQ_MIN7,  106, 0},
    {7, HARM_CQ_SUS4,  104, 0}, {7, HARM_CQ_DOM7,   98, 0}, {0, HARM_CQ_SUS2,   96, 0},
    {11, HARM_CQ_HDIM7, 82, 0},
    /* Lush chromatic shifts */
    {8, HARM_CQ_MAJ7,   84, 1}, {10, HARM_CQ_ADD9,  82, 1}, {3, HARM_CQ_MAJ7,   76, 1},
    {5, HARM_CQ_MIN7,   86, 1}, {1, HARM_CQ_MAJ7,   64, 1}, {6, HARM_CQ_HDIM7,  60, 1},
};

static const deg_chord_t CAT_SACRED[] = {
    {0, HARM_CQ_OPEN5, 118, 0}, {0, HARM_CQ_MAJ,   114, 0}, {5, HARM_CQ_MAJ,   112, 0},
    {5, HARM_CQ_OPEN5, 106, 0}, {10, HARM_CQ_MAJ,  110, 0}, {10, HARM_CQ_OPEN5,100, 0},
    {7, HARM_CQ_MIN,   104, 0}, {7, HARM_CQ_OPEN5, 108, 0}, {7, HARM_CQ_MAJ,   100, 0},
    {2, HARM_CQ_MIN,   106, 0}, {9, HARM_CQ_MIN,   102, 0}, {0, HARM_CQ_SUS4,   98, 0},
    {7, HARM_CQ_SUS4,   96, 0}, {5, HARM_CQ_SUS2,   92, 0}, {4, HARM_CQ_MIN,    90, 0},
    {1, HARM_CQ_MAJ,    72, 1}, {8, HARM_CQ_MAJ,    70, 1}, {3, HARM_CQ_MAJ,    66, 1},
};

/* Preferred center MIDI pitch per SATB voice (used for comfort scoring & Free Poly). */
static const int8_t VOICE_CENTER[HARM_VOICES] = {48, 57, 64, 71};
static const int8_t VOICE_LO[HARM_VOICES]     = {36, 45, 50, 55};
static const int8_t VOICE_HI[HARM_VOICES]     = {64, 71, 77, 86};

/* Comfortable choral tessitura bounds (soft penalties outside these). */
static const int8_t TESS_LO[HARM_VOICES]      = {40, 48, 53, 60};
static const int8_t TESS_HI[HARM_VOICES]      = {60, 67, 74, 81};

static inline int32_t iabs32(int32_t x) { return x < 0 ? -x : x; }

static inline int32_t mod12(int32_t x)
{
    int32_t r = x % 12;
    return r < 0 ? r + 12 : r;
}

static uint32_t xorshift32(uint32_t *s)
{
    uint32_t x = *s;
    if (x == 0u)
        x = 0xA3C59AC3u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

static uint16_t chord_pc_mask(harm_chord_t c)
{
    const cq_def_t *d = &CQ_DEFS[c.qual];
    uint16_t m = 0u;
    uint32_t i;
    for (i = 0u; i < d->len; i++)
        m |= (uint16_t)(1u << mod12((int32_t)c.root + d->iv[i]));
    return m;
}

static int popcount12(uint16_t m)
{
    int n = 0;
    uint32_t i;
    for (i = 0u; i < 12u; i++)
        n += (int)((m >> i) & 1u);
    return n;
}

static int chord_contains_pc(harm_chord_t c, int32_t pc)
{
    return (chord_pc_mask(c) >> mod12(pc)) & 1u;
}

static void str_copy(char *dst, uint32_t cap, const char *src)
{
    uint32_t i = 0u;
    if (!cap)
        return;
    while (i + 1u < cap && src[i]) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static void str_append(char *dst, uint32_t cap, const char *src)
{
    uint32_t i = 0u, j = 0u;
    if (!cap)
        return;
    while (i < cap && dst[i])
        i++;
    while (i + 1u < cap && src[j]) {
        dst[i++] = src[j++];
    }
    dst[i] = '\0';
}

const char *harm_style_name(uint8_t style)
{
    return style < HARM_NSTYLES ? STYLE_NAMES[style] : STYLE_NAMES[0];
}

const char *harm_key_name(uint8_t key)
{
    return NOTE_NAMES[key % 12u];
}

void harm_format_chord(harm_chord_t c, char *buf, uint32_t cap)
{
    if (c.root < 0 || c.root >= 12 || c.qual >= HARM_NCQ) {
        str_copy(buf, cap, "---");
        return;
    }
    str_copy(buf, cap, NOTE_NAMES[c.root]);
    str_append(buf, cap, CQ_DEFS[c.qual].suffix);
}

int32_t harm_quantize_note(int32_t midi_note, uint8_t key, uint8_t style)
{
    uint16_t mask = STYLE_SCALE[style < HARM_NSTYLES ? style : 0u];
    int32_t rel = mod12(midi_note - (int32_t)(key % 12u));
    int32_t d;
    if ((mask >> rel) & 1u)
        return midi_note;
    for (d = 1; d <= 6; d++) {
        if ((mask >> mod12(rel - d)) & 1u)
            return midi_note - d >= 0 ? midi_note - d : midi_note + d;
        if ((mask >> mod12(rel + d)) & 1u)
            return midi_note + d <= 127 ? midi_note + d : midi_note - d;
    }
    return midi_note;
}

static uint8_t voice_enable_mask(uint8_t count)
{
    /* Always enable Soprano (bit 3). Order added: Bass (0), Alto (2), Tenor (1). */
    switch (count) {
    case 1: return 0x08u; /* S */
    case 2: return 0x09u; /* B + S */
    case 3: return 0x0Du; /* B + A + S */
    default: return 0x0Fu; /* B + T + A + S */
    }
}

/* Functional transition bonus from prev -> cand. */
static int32_t transition_score(harm_chord_t prev, harm_chord_t cand, uint8_t style, int32_t lead_step)
{
    int32_t droot = mod12((int32_t)cand.root - (int32_t)prev.root);
    int common = popcount12((uint16_t)(chord_pc_mask(prev) & chord_pc_mask(cand)));
    int32_t s = 0;

    if (style == HARM_STYLE_CHROMATIC) {
        /* Neo-Riemannian / chromatic mediant sweetness: common tones + third/semitone roots. */
        static const int16_t NR_BONUS[12] = {
            -25, 22, 10, 32, 34, 24, -6, 20, 34, 32, 14, 22
        };
        s += NR_BONUS[droot] + common * 16;
        if (cand.root == prev.root && cand.qual != prev.qual)
            s += 28; /* Parallel P transform (C <-> Cm) */
        return s;
    }

    /* Classic functional root movement weights (in semitones up from prev root). */
    static const int16_t FUNC_BONUS[12] = {
        -10, /* 0: same root (quality change ok, exact repeat penalized separately) */
          8, /* 1: half step up */
         24, /* 2: whole step up (IV->V, bVI->bVII, bVII->I) */
         20, /* 3: minor 3rd up (i->bIII, vi->I) */
         18, /* 4: major 3rd up (I->iii, bVI->I) */
         36, /* 5: fourth up / fifth down (V->I, ii->V, vi->ii, I->IV) */
        -14, /* 6: tritone */
         26, /* 7: fifth up / fourth down (I->V, IV->I) */
         22, /* 8: minor 6th / maj 3rd down (I->bVI, V->bIII) */
         28, /* 9: minor 3rd down (I->vi, IV->ii, V->iii) */
         18, /* 10: whole step down (I->bVII, V->IV) */
         10  /* 11: half step down (I->vii, bII->I) */
    };
    s += FUNC_BONUS[droot];
    s += common * 9;

    /* Reward resolution of dom7/dim/sus4 by fifth down or same-root sus resolution. */
    if ((prev.qual == HARM_CQ_DOM7 || prev.qual == HARM_CQ_DIM || prev.qual == HARM_CQ_HDIM7)
        && (droot == 5 || droot == 1))
        s += 28;
    if (prev.qual == HARM_CQ_SUS4 && droot == 0 && (cand.qual == HARM_CQ_MAJ || cand.qual == HARM_CQ_MIN))
        s += 32;
    if (lead_step == 0 && cand.root != prev.root)
        s += 18; /* Re-harmonizing a repeated note feels great when root moves */

    return s;
}

typedef struct {
    harm_chord_t chord;
    int32_t score;
} cand_t;

#define MAX_CANDS 72

static int add_cand(cand_t *list, int n, harm_chord_t c, int32_t score)
{
    int i;
    for (i = 0; i < n; i++) {
        if (list[i].chord.root == c.root && list[i].chord.qual == c.qual) {
            if (score > list[i].score)
                list[i].score = score;
            return n;
        }
    }
    if (n < MAX_CANDS) {
        list[n].chord = c;
        list[n].score = score;
        n++;
    }
    return n;
}

static void sort_cands(cand_t *list, int n)
{
    int i, j;
    for (i = 1; i < n; i++) {
        cand_t k = list[i];
        j = i - 1;
        while (j >= 0 && list[j].score < k.score) {
            list[j + 1] = list[j];
            j--;
        }
        list[j + 1] = k;
    }
}

static int gather_candidates(harm_state_t *h, int32_t lead_pc, int32_t lead_step,
                             int force_change, cand_t *out)
{
    const deg_chord_t *cat = 0;
    int cat_len = 0;
    int n = 0, i;
    int32_t surp = (int32_t)h->cfg.surprise; /* 0..100 */
    int32_t key = (int32_t)(h->cfg.key % 12u);

    if (h->cfg.style == HARM_STYLE_CHROMATIC) {
        static const uint8_t CHROM_QUALS[] = {
            HARM_CQ_MAJ, HARM_CQ_MIN, HARM_CQ_MAJ7, HARM_CQ_MIN7, HARM_CQ_SUS4, HARM_CQ_ADD9
        };
        int r, q;
        for (r = 0; r < 12; r++) {
            for (q = 0; q < 6; q++) {
                harm_chord_t c;
                c.root = (int8_t)r;
                c.qual = CHROM_QUALS[q];
                if (!chord_contains_pc(c, lead_pc))
                    continue;
                int32_t sc = (q < 2) ? 105 : 96;
                if (mod12(r - key) == 0)
                    sc += 6;
                if (h->has_prev)
                    sc += transition_score(h->prev_chord, c, h->cfg.style, lead_step);
                n = add_cand(out, n, c, sc);
            }
        }
    } else {
        switch (h->cfg.style) {
        case HARM_STYLE_HAUNTED:
            cat = CAT_HAUNTED;
            cat_len = (int)(sizeof(CAT_HAUNTED) / sizeof(CAT_HAUNTED[0]));
            break;
        case HARM_STYLE_LUSH7:
            cat = CAT_LUSH7;
            cat_len = (int)(sizeof(CAT_LUSH7) / sizeof(CAT_LUSH7[0]));
            break;
        case HARM_STYLE_SACRED:
            cat = CAT_SACRED;
            cat_len = (int)(sizeof(CAT_SACRED) / sizeof(CAT_SACRED[0]));
            break;
        default:
            cat = CAT_CHORALE;
            cat_len = (int)(sizeof(CAT_CHORALE) / sizeof(CAT_CHORALE[0]));
            break;
        }
        for (i = 0; i < cat_len; i++) {
            harm_chord_t c;
            c.root = (int8_t)mod12(key + cat[i].deg);
            c.qual = cat[i].qual;
            if (!chord_contains_pc(c, lead_pc))
                continue;
            int32_t sc = cat[i].base;
            if (cat[i].color)
                sc += (surp * 34) / 100 - 8; /* surprise unlocks richer borrowings */
            if (h->has_prev)
                sc += transition_score(h->prev_chord, c, h->cfg.style, lead_step);
            n = add_cand(out, n, c, sc);
        }
        /* Universal chromatic fallback if an accidental yielded fewer than 2 choices. */
        if (n < 2) {
            static const uint8_t FB_QUALS[] = {HARM_CQ_MAJ, HARM_CQ_MIN, HARM_CQ_DOM7, HARM_CQ_MAJ7, HARM_CQ_DIM};
            int r, q;
            for (r = 0; r < 12; r++) {
                for (q = 0; q < 5; q++) {
                    harm_chord_t c;
                    c.root = (int8_t)r;
                    c.qual = FB_QUALS[q];
                    if (!chord_contains_pc(c, lead_pc))
                        continue;
                    int32_t sc = (q < 2) ? 72 : 60;
                    if (h->has_prev)
                        sc += transition_score(h->prev_chord, c, h->cfg.style, lead_step);
                    n = add_cand(out, n, c, sc);
                }
            }
        }
    }

    /* Apply history novelty penalty and controlled surprise jitter. */
    for (i = 0; i < n; i++) {
        harm_chord_t c = out[i].chord;
        if (h->has_prev && c.root == h->prev_chord.root && c.qual == h->prev_chord.qual) {
            if (force_change)
                out[i].score -= 500;
            else if (lead_step == 0)
                out[i].score -= 22 + (surp * 110) / 100; /* strong evolution on repeated note */
            else
                out[i].score -= (surp * 65) / 100;
        } else if (h->has_prev && h->prev2_chord.root >= 0
                   && c.root == h->prev2_chord.root && c.qual == h->prev2_chord.qual) {
            out[i].score -= 12 + (surp * 42) / 100; /* avoid A-B-A-B ping-pong */
        }
        /* Slight extra penalty on identical root with only quality tweak during force_change */
        if (force_change && h->has_prev && c.root == h->prev_chord.root)
            out[i].score -= 18;

        if (!force_change && surp > 0) {
            int32_t jitter = (int32_t)(xorshift32(&h->rng) % (uint32_t)(1 + (surp * 28) / 100));
            out[i].score += jitter;
        }
    }

    sort_cands(out, n);
    return n;
}

/* Fill MIDI pitch options belonging to chord c within [lo, hi]. */
static int chord_pitches_in_range(harm_chord_t c, int32_t lo, int32_t hi, int8_t *dst, int cap)
{
    uint16_t mask = chord_pc_mask(c);
    int n = 0;
    int32_t p;
    if (lo < 24)
        lo = 24;
    if (hi > 108)
        hi = 108;
    for (p = lo; p <= hi && n < cap; p++) {
        if ((mask >> mod12(p)) & 1u)
            dst[n++] = (int8_t)p;
    }
    return n;
}

/* Check parallel perfect 5th or octave between two voices moving in the same direction. */
static int is_parallel_perfect(int32_t p0, int32_t p1, int32_t n0, int32_t n1)
{
    int32_t m0 = n0 - p0;
    int32_t m1 = n1 - p1;
    int32_t iv_prev, iv_now;
    if (m0 == 0 || m1 == 0)
        return 0;
    if ((m0 > 0) != (m1 > 0))
        return 0;
    iv_prev = mod12(iabs32(p1 - p0));
    iv_now = mod12(iabs32(n1 - n0));
    if (iv_prev == 7 && iv_now == 7)
        return 1;
    if (iv_prev == 0 && iv_now == 0)
        return 1;
    return 0;
}

static void solve_voicing(const harm_state_t *h, harm_chord_t c, int32_t lead, int8_t out_notes[HARM_VOICES])
{
    int8_t opts_a[20], opts_t[20], opts_b[20];
    int na, nt, nb, ia, it, ib;
    const cq_def_t *d = &CQ_DEFS[c.qual];
    int32_t third_pc = d->has_third ? mod12((int32_t)c.root + d->iv[1]) : -1;
    int32_t fifth_pc = d->len >= 3 ? mod12((int32_t)c.root + d->iv[2]) : mod12((int32_t)c.root + d->iv[1]);
    int32_t sev_pc = d->has_seventh ? mod12((int32_t)c.root + d->iv[3]) : -1;
    int32_t lead_pc = mod12(lead);
    int32_t lead_tone_pc = mod12((int32_t)h->cfg.key + 11);
    int32_t best_cost = 0x3FFFFFFF;
    int8_t best[4];

    /* Narrow candidate ranges around lead while supporting low keys down to C2 (36). */
    int32_t a_hi = lead - 1;
    int32_t a_lo = lead - 14;
    if (a_lo < 42)
        a_lo = 42;
    if (a_hi < a_lo)
        a_lo = a_hi - 12;

    int32_t t_hi = lead - 4;
    int32_t t_lo = lead - 22;
    if (t_lo < 38)
        t_lo = 38;
    if (t_hi < t_lo)
        t_lo = t_hi - 12;

    int32_t b_hi = lead - 8;
    int32_t b_lo = 36; /* C2 */
    if (b_hi > 62)
        b_hi = 62;
    if (b_hi < b_lo)
        b_lo = b_hi - 12;
    if (b_lo < 28)
        b_lo = 28;

    na = chord_pitches_in_range(c, a_lo, a_hi, opts_a, 20);
    nt = chord_pitches_in_range(c, t_lo, t_hi, opts_t, 20);
    nb = chord_pitches_in_range(c, b_lo, b_hi, opts_b, 20);

    /* Fallback if lead is extremely low (< C2+8): non-crossing stacked notes >= 24. */
    best[3] = (int8_t)lead;
    best[2] = (int8_t)(lead - 4 >= 24 ? lead - 4 : 24);
    best[1] = (int8_t)(best[2] - 4 >= 24 ? best[2] - 4 : 24);
    best[0] = (int8_t)(best[1] - 4 >= 24 ? best[1] - 4 : 24);

    if (na == 0 || nt == 0 || nb == 0) {
        int v;
        for (v = 0; v < 4; v++)
            out_notes[v] = best[v];
        return;
    }

    int32_t lead_move = h->has_prev ? (lead - (int32_t)h->prev_notes[3]) : 0;

    for (ib = 0; ib < nb; ib++) {
        int32_t b = opts_b[ib];
        int32_t b_pc = mod12(b);
        int32_t c_b = 0;

        /* Prefer root in bass, allow 1st inversion (3rd) smoothly, lightly discourage 2nd inversion. */
        if (b_pc == c.root)
            c_b -= 16;
        else if (b_pc == third_pc)
            c_b += 6;
        else if (b_pc == fifth_pc)
            c_b += 20;
        else
            c_b += 26;

        /* Bass tessitura comfort. */
        if (b < TESS_LO[0]) c_b += (TESS_LO[0] - b) * 4;
        if (b > TESS_HI[0]) c_b += (b - TESS_HI[0]) * 4;
        c_b += iabs32(b - VOICE_CENTER[0]);

        if (h->has_prev) {
            int32_t dm = b - (int32_t)h->prev_notes[0];
            int32_t am = iabs32(dm);
            c_b += am * 4 + (am * am) / 4;
            /* Contrary motion bonus against leaping lead. */
            if (iabs32(lead_move) >= 3 && dm != 0 && ((lead_move > 0) != (dm > 0)))
                c_b -= 10;
            if (is_parallel_perfect(h->prev_notes[0], h->prev_notes[3], b, lead))
                c_b += 42;
        }

        if (c_b >= best_cost + 40)
            continue;

        for (it = 0; it < nt; it++) {
            int32_t t = opts_t[it];
            if (t < b)
                continue;
            int32_t gap_bt = t - b;
            if (gap_bt > 19) /* keep bass-tenor connected (<= twelfth+fifth) */
                continue;
            int32_t c_bt = c_b;
            if (t == b) c_bt += 35;
            if (gap_bt < 4 && b < 48) c_bt += 24; /* avoid muddy low clusters */
            if (gap_bt > 15) c_bt += (gap_bt - 15) * 4;
            if (t < TESS_LO[1]) c_bt += (TESS_LO[1] - t) * 4;
            if (t > TESS_HI[1]) c_bt += (t - TESS_HI[1]) * 4;

            if (h->has_prev) {
                int32_t am = iabs32(t - (int32_t)h->prev_notes[1]);
                c_bt += am * 6 + (am * am) / 3;
                if (is_parallel_perfect(h->prev_notes[0], h->prev_notes[1], b, t))
                    c_bt += 36;
                if (is_parallel_perfect(h->prev_notes[1], h->prev_notes[3], t, lead))
                    c_bt += 36;
            }

            if (c_bt >= best_cost + 40)
                continue;

            int32_t t_pc = mod12(t);
            for (ia = 0; ia < na; ia++) {
                int32_t a = opts_a[ia];
                if (a < t || a > lead)
                    continue;
                int32_t gap_ta = a - t;
                int32_t gap_as = lead - a;
                int32_t cost = c_bt;

                if (a == t) cost += 35;
                if (a == lead) cost += 45;
                /* Classical SATB upper-voice spacing: keep adjacent upper intervals <= octave. */
                if (gap_ta > 12) cost += (gap_ta - 12) * 14;
                if (gap_as > 12) cost += (gap_as - 12) * 14;
                /* Slight love for warm, balanced upper spreads (3..9 st). */
                if (gap_ta < 3 && h->cfg.style != HARM_STYLE_LUSH7) cost += 8;
                if (gap_as < 3 && h->cfg.style != HARM_STYLE_LUSH7) cost += 6;

                if (a < TESS_LO[2]) cost += (TESS_LO[2] - a) * 4;
                if (a > TESS_HI[2]) cost += (a - TESS_HI[2]) * 4;

                /* Chord-tone coverage check. */
                int32_t a_pc = mod12(a);
                uint16_t used = (uint16_t)((1u << b_pc) | (1u << t_pc) | (1u << a_pc) | (1u << lead_pc));
                if (!((used >> c.root) & 1u)) cost += 60;
                if (third_pc >= 0 && !((used >> third_pc) & 1u)) cost += 54;
                if (fifth_pc >= 0 && !((used >> fifth_pc) & 1u)) cost += (d->has_seventh ? 12 : 28);
                if (sev_pc >= 0 && !((used >> sev_pc) & 1u)) cost += 42;

                /* Avoid doubling the leading tone in major/chorale styles. */
                if (h->cfg.style == HARM_STYLE_CHORALE || h->cfg.style == HARM_STYLE_LUSH7) {
                    int lt = (b_pc == lead_tone_pc) + (t_pc == lead_tone_pc)
                             + (a_pc == lead_tone_pc) + (lead_pc == lead_tone_pc);
                    if (lt >= 2)
                        cost += 28 * (lt - 1);
                }

                /* Prefer doubling the root over the 3rd in triads. */
                if (!d->has_seventh && d->len == 3) {
                    int n_root = (b_pc == c.root) + (t_pc == c.root) + (a_pc == c.root) + (lead_pc == c.root);
                    int n_third = (b_pc == third_pc) + (t_pc == third_pc) + (a_pc == third_pc) + (lead_pc == third_pc);
                    if (n_root == 2) cost -= 8;
                    if (n_third >= 2) cost += 10;
                }

                if (h->has_prev) {
                    int32_t am = iabs32(a - (int32_t)h->prev_notes[2]);
                    cost += am * 6 + (am * am) / 3;
                    if (is_parallel_perfect(h->prev_notes[0], h->prev_notes[2], b, a))
                        cost += 34;
                    if (is_parallel_perfect(h->prev_notes[1], h->prev_notes[2], t, a))
                        cost += 34;
                    if (is_parallel_perfect(h->prev_notes[2], h->prev_notes[3], a, lead))
                        cost += 38;
                    /* Slight penalty if a voice leaps past an adjacent voice's previous pitch (overlap). */
                    if (t > h->prev_notes[2] || a < h->prev_notes[1])
                        cost += 12;
                }

                if (cost < best_cost) {
                    best_cost = cost;
                    best[0] = (int8_t)b;
                    best[1] = (int8_t)t;
                    best[2] = (int8_t)a;
                    best[3] = (int8_t)lead;
                }
            }
        }
    }

    out_notes[0] = best[0];
    out_notes[1] = best[1];
    out_notes[2] = best[2];
    out_notes[3] = best[3];
}

static void apply_choir_lead(harm_state_t *h, int32_t lead, uint8_t vel, int force_change)
{
    int v;
    int8_t voiced[HARM_VOICES];
    harm_chord_t chosen;
    uint8_t emask = voice_enable_mask(h->cfg.voice_count);

    if (lead < 24) lead = 24;
    if (lead > 103) lead = 103;

    if (h->cfg.style == HARM_STYLE_UNISON) {
        int32_t low = lead - 12;
        if (low < 36) low = lead;
        voiced[0] = (int8_t)low;
        voiced[1] = (int8_t)(lead >= 64 ? lead - 12 : lead);
        voiced[2] = (int8_t)lead;
        voiced[3] = (int8_t)lead;
        chosen.root = (int8_t)mod12(lead);
        chosen.qual = HARM_CQ_OPEN5;
        str_copy(h->out.chord_name, sizeof(h->out.chord_name), NOTE_NAMES[chosen.root]);
        str_append(h->out.chord_name, sizeof(h->out.chord_name), " uni");
    } else {
        cand_t cands[MAX_CANDS];
        int32_t lead_pc = mod12(lead);
        int32_t lead_step = h->has_prev ? (lead - (int32_t)h->prev_lead) : 12;
        int n = gather_candidates(h, lead_pc, lead_step, force_change, cands);
        int pick = 0;

        if (n <= 0) {
            chosen.root = (int8_t)lead_pc;
            chosen.qual = HARM_CQ_MAJ;
        } else if (force_change) {
            /* Walk distinct top chords when user taps SEQ repeatedly. */
            pick = (int)(h->reharm_rank % (uint8_t)(n > 6 ? 6 : n));
            if (h->has_prev && n > 1
                && cands[pick].chord.root == h->prev_chord.root
                && cands[pick].chord.qual == h->prev_chord.qual) {
                pick = (pick + 1) % n;
            }
            chosen = cands[pick].chord;
            h->reharm_rank++;
        } else {
            chosen = cands[0].chord;
            h->reharm_rank = 0u;
        }
        solve_voicing(h, chosen, lead, voiced);
        harm_format_chord(chosen, h->out.chord_name, sizeof(h->out.chord_name));
    }

    if (h->has_prev && (chosen.root != h->prev_chord.root || chosen.qual != h->prev_chord.qual))
        h->prev2_chord = h->prev_chord;
    h->prev_chord = chosen;
    h->prev_lead = (int8_t)lead;
    h->has_prev = 1u;
    h->active_lead = (int8_t)lead;
    h->out.chord = chosen;
    h->out.lead_vel = vel ? vel : 100u;
    h->out.gate_mask = emask;

    for (v = 0; v < (int)HARM_VOICES; v++) {
        h->prev_notes[v] = voiced[v];
        if ((emask >> v) & 1u) {
            h->out.notes[v] = voiced[v];
            /* Backing voices slightly softer than lead so melody stays proud. */
            h->out.vel[v] = (v == 3) ? h->out.lead_vel
                                     : (uint8_t)((uint32_t)h->out.lead_vel * 84u / 100u);
            if (h->out.vel[v] == 0u)
                h->out.vel[v] = 1u;
        } else {
            h->out.notes[v] = -1;
            h->out.vel[v] = 0u;
        }
    }
}

void harm_init(harm_state_t *h, uint32_t seed)
{
    uint32_t i;
    h->cfg.mode = HARM_MODE_CHOIR;
    h->cfg.key = 0u; /* C */
    h->cfg.style = HARM_STYLE_CHORALE;
    h->cfg.surprise = 45u;
    h->cfg.voice_count = 4u;
    h->cfg.scale_lock = 0u;

    h->stack_len = 0u;
    h->active_lead = -1;
    h->prev_chord.root = -1;
    h->prev_chord.qual = HARM_CQ_MAJ;
    h->prev2_chord.root = -1;
    h->prev2_chord.qual = HARM_CQ_MAJ;
    h->prev_lead = 60;
    h->has_prev = 0u;
    h->reharm_rank = 0u;
    h->rng = seed ? seed : 0x51C01A4Du;
    h->poly_clock = 0u;
    h->hold = 0u;
    h->latched = 0u;

    h->out.gate_mask = 0u;
    h->out.lead_vel = 100u;
    h->out.chord.root = -1;
    h->out.chord.qual = HARM_CQ_MAJ;
    str_copy(h->out.chord_name, sizeof(h->out.chord_name), "---");
    for (i = 0u; i < HARM_VOICES; i++) {
        h->out.notes[i] = -1;
        h->out.vel[i] = 0u;
        h->prev_notes[i] = VOICE_CENTER[i];
        h->poly_raw[i] = -1;
        h->poly_held[i] = 0u;
        h->poly_age[i] = 0u;
    }
}

void harm_all_notes_off(harm_state_t *h)
{
    uint32_t i;
    h->stack_len = 0u;
    h->active_lead = -1;
    h->latched = 0u;
    h->out.gate_mask = 0u;
    for (i = 0u; i < HARM_VOICES; i++) {
        h->out.notes[i] = -1;
        h->poly_held[i] = 0u;
        h->poly_raw[i] = -1;
    }
}

void harm_set_cfg(harm_state_t *h, const harm_cfg_t *cfg)
{
    uint8_t prev_mode = h->cfg.mode;
    uint8_t prev_key = h->cfg.key;
    uint8_t prev_style = h->cfg.style;
    uint8_t prev_cnt = h->cfg.voice_count;

    h->cfg = *cfg;
    h->cfg.key %= 12u;
    if (h->cfg.mode >= HARM_NMODES) h->cfg.mode = HARM_MODE_CHOIR;
    if (h->cfg.style >= HARM_NSTYLES) h->cfg.style = HARM_STYLE_CHORALE;
    if (h->cfg.surprise > 100u) h->cfg.surprise = 100u;
    if (h->cfg.voice_count < 1u) h->cfg.voice_count = 1u;
    if (h->cfg.voice_count > HARM_VOICES) h->cfg.voice_count = HARM_VOICES;
    h->cfg.scale_lock = h->cfg.scale_lock ? 1u : 0u;

    if (prev_mode != h->cfg.mode) {
        harm_all_notes_off(h);
        str_copy(h->out.chord_name, sizeof(h->out.chord_name),
                 h->cfg.mode == HARM_MODE_POLY ? "POLY" : "---");
        return;
    }

    if (h->cfg.mode == HARM_MODE_CHOIR && h->out.gate_mask && h->active_lead >= 0) {
        if (prev_key != h->cfg.key || prev_style != h->cfg.style) {
            apply_choir_lead(h, h->active_lead, h->out.lead_vel, 0);
        } else if (prev_cnt != h->cfg.voice_count) {
            uint8_t emask = voice_enable_mask(h->cfg.voice_count);
            uint32_t v;
            h->out.gate_mask = emask;
            for (v = 0u; v < HARM_VOICES; v++) {
                if ((emask >> v) & 1u) {
                    h->out.notes[v] = h->prev_notes[v];
                    h->out.vel[v] = (v == 3u) ? h->out.lead_vel
                                              : (uint8_t)((uint32_t)h->out.lead_vel * 84u / 100u);
                    if (h->out.vel[v] == 0u) h->out.vel[v] = 1u;
                } else {
                    h->out.notes[v] = -1;
                }
            }
        }
    }
}

void harm_set_hold(harm_state_t *h, uint8_t on)
{
    uint32_t i;
    on = on ? 1u : 0u;
    if (h->hold == on)
        return;
    h->hold = on;
    if (!on && h->latched) {
        h->latched = 0u;
        if (h->cfg.mode == HARM_MODE_CHOIR) {
            if (h->stack_len == 0u) {
                h->active_lead = -1;
                h->out.gate_mask = 0u;
            }
        } else {
            for (i = 0u; i < HARM_VOICES; i++) {
                if (!h->poly_held[i]) {
                    h->out.gate_mask &= (uint8_t)~(1u << i);
                    h->poly_raw[i] = -1;
                }
            }
        }
    }
}

static void poly_note_on(harm_state_t *h, int32_t raw_note, uint8_t vel)
{
    int32_t q = h->cfg.scale_lock ? harm_quantize_note(raw_note, h->cfg.key, h->cfg.style) : raw_note;
    uint32_t i;
    int slot = -1;
    int32_t best_dist = 0x7FFFFFFF;
    uint8_t emask = voice_enable_mask(h->cfg.voice_count);

    if (q < 24) q = 24;
    if (q > 103) q = 103;
    if (vel == 0u) vel = 1u;

    /* If we were latched with no physical keys held, start a fresh chord on the next press. */
    if (h->hold && h->latched) {
        int any_held = 0;
        for (i = 0u; i < HARM_VOICES; i++)
            if (h->poly_held[i]) any_held = 1;
        if (!any_held) {
            h->out.gate_mask = 0u;
            for (i = 0u; i < HARM_VOICES; i++)
                h->poly_raw[i] = -1;
            h->latched = 0u;
        }
    }

    /* Retrigger if same note already assigned. */
    for (i = 0u; i < HARM_VOICES; i++) {
        if (((emask >> i) & 1u) && h->poly_raw[i] == raw_note && ((h->out.gate_mask >> i) & 1u)) {
            slot = (int)i;
            break;
        }
    }
    /* Otherwise pick free enabled slot closest to natural SATB tessitura center. */
    if (slot < 0) {
        for (i = 0u; i < HARM_VOICES; i++) {
            if (!((emask >> i) & 1u)) continue;
            if ((h->out.gate_mask >> i) & 1u) continue;
            int32_t dist = iabs32(q - VOICE_CENTER[i]);
            if (q < VOICE_LO[i] || q > VOICE_HI[i]) dist += 12;
            if (dist < best_dist) {
                best_dist = dist;
                slot = (int)i;
            }
        }
    }
    /* Otherwise steal oldest unheld enabled voice, then oldest held enabled voice. */
    if (slot < 0) {
        uint32_t oldest = 0xFFFFFFFFu;
        for (i = 0u; i < HARM_VOICES; i++) {
            if (!((emask >> i) & 1u) || h->poly_held[i]) continue;
            if (h->poly_age[i] < oldest) {
                oldest = h->poly_age[i];
                slot = (int)i;
            }
        }
    }
    if (slot < 0) {
        uint32_t oldest = 0xFFFFFFFFu;
        for (i = 0u; i < HARM_VOICES; i++) {
            if (!((emask >> i) & 1u)) continue;
            if (h->poly_age[i] < oldest) {
                oldest = h->poly_age[i];
                slot = (int)i;
            }
        }
    }
    if (slot < 0)
        slot = 3;

    h->poly_raw[slot] = (int8_t)raw_note;
    h->poly_held[slot] = 1u;
    h->poly_age[slot] = ++h->poly_clock;
    h->out.notes[slot] = (int8_t)q;
    h->out.vel[slot] = vel;
    h->out.gate_mask |= (uint8_t)(1u << slot);
    h->out.chord.root = -1;
    str_copy(h->out.chord_name, sizeof(h->out.chord_name), "POLY");
}

static void poly_note_off(harm_state_t *h, int32_t raw_note)
{
    uint32_t i;
    int any_held = 0;
    for (i = 0u; i < HARM_VOICES; i++) {
        if (h->poly_raw[i] == raw_note) {
            h->poly_held[i] = 0u;
            if (!h->hold) {
                h->out.gate_mask &= (uint8_t)~(1u << i);
                h->poly_raw[i] = -1;
            }
        }
        if (h->poly_held[i])
            any_held = 1;
    }
    if (h->hold && !any_held && h->out.gate_mask)
        h->latched = 1u;
}

void harm_note_on(harm_state_t *h, int32_t midi_note, uint8_t vel)
{
    uint32_t i;
    int32_t q;
    if (midi_note < 0 || midi_note > 127)
        return;
    if (vel == 0u) {
        harm_note_off(h, midi_note);
        return;
    }
    if (h->cfg.mode == HARM_MODE_POLY) {
        poly_note_on(h, midi_note, vel);
        return;
    }

    /* Remove duplicate if already on stack, then push to top (last-note priority). */
    for (i = 0u; i < h->stack_len; i++) {
        if (h->stack_raw[i] == midi_note) {
            uint32_t j;
            for (j = i; j + 1u < h->stack_len; j++) {
                h->stack_raw[j] = h->stack_raw[j + 1u];
                h->stack_vel[j] = h->stack_vel[j + 1u];
            }
            h->stack_len--;
            break;
        }
    }
    if (h->stack_len == HARM_MAX_STACK) {
        for (i = 0u; i + 1u < HARM_MAX_STACK; i++) {
            h->stack_raw[i] = h->stack_raw[i + 1u];
            h->stack_vel[i] = h->stack_vel[i + 1u];
        }
        h->stack_len--;
    }
    h->stack_raw[h->stack_len] = (int8_t)midi_note;
    h->stack_vel[h->stack_len] = vel;
    h->stack_len++;
    h->latched = 0u;

    q = h->cfg.scale_lock ? harm_quantize_note(midi_note, h->cfg.key, h->cfg.style) : midi_note;
    apply_choir_lead(h, q, vel, 0);
}

void harm_note_off(harm_state_t *h, int32_t midi_note)
{
    uint32_t i;
    int was_top = 0;
    if (midi_note < 0 || midi_note > 127)
        return;
    if (h->cfg.mode == HARM_MODE_POLY) {
        poly_note_off(h, midi_note);
        return;
    }

    for (i = 0u; i < h->stack_len; i++) {
        if (h->stack_raw[i] == midi_note) {
            uint32_t j;
            was_top = (i + 1u == h->stack_len);
            for (j = i; j + 1u < h->stack_len; j++) {
                h->stack_raw[j] = h->stack_raw[j + 1u];
                h->stack_vel[j] = h->stack_vel[j + 1u];
            }
            h->stack_len--;
            break;
        }
    }

    if (h->stack_len == 0u) {
        if (h->hold && h->out.gate_mask) {
            h->latched = 1u;
        } else {
            h->active_lead = -1;
            h->out.gate_mask = 0u;
        }
    } else if (was_top) {
        int32_t raw = h->stack_raw[h->stack_len - 1u];
        uint8_t vel = h->stack_vel[h->stack_len - 1u];
        int32_t q = h->cfg.scale_lock ? harm_quantize_note(raw, h->cfg.key, h->cfg.style) : raw;
        apply_choir_lead(h, q, vel, 0);
    }
}

int harm_reharmonize(harm_state_t *h)
{
    harm_chord_t before = h->out.chord;
    if (h->cfg.mode != HARM_MODE_CHOIR || !h->out.gate_mask || h->active_lead < 0)
        return 0;
    if (h->cfg.style == HARM_STYLE_UNISON)
        return 0;
    apply_choir_lead(h, h->active_lead, h->out.lead_vel, 1);
    return (h->out.chord.root != before.root || h->out.chord.qual != before.qual) ? 1 : 0;
}
