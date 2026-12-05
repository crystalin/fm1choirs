/* SPDX-License-Identifier: MIT
 * Unit tests for CHOIR-1 harmonizer. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "harmonizer.h"

static void check_non_crossing(const harm_out_t *o)
{
    int v;
    for (v = 0; v < 4; v++) {
        assert((o->gate_mask >> v) & 1u);
        assert(o->notes[v] >= 24 && o->notes[v] <= 103);
        assert(o->vel[v] >= 1 && o->vel[v] <= 127);
    }
    assert(o->notes[0] <= o->notes[1]);
    assert(o->notes[1] <= o->notes[2]);
    assert(o->notes[2] <= o->notes[3]);
}

static void test_all_styles_keys_and_chromatics(void)
{
    harm_state_t h;
    uint8_t style, key;
    int note;

    for (style = 0; style < HARM_NSTYLES; style++) {
        for (key = 0; key < 12; key++) {
            harm_cfg_t cfg = {HARM_MODE_CHOIR, key, style, 50, 4, 0};
            harm_init(&h, 1234u + style * 31u + key);
            harm_set_cfg(&h, &cfg);

            /* Full FM-1 keyboard range F3 (53) .. G5 (79), plus low/high octave extremes. */
            for (note = 41; note <= 91; note++) {
                harm_note_on(&h, note, 100);
                check_non_crossing(&h.out);
                assert(h.out.notes[3] == note);
                assert(h.out.chord_name[0] != '\0');
                assert(strcmp(h.out.chord_name, "---") != 0);
                harm_note_off(&h, note);
                assert(h.out.gate_mask == 0u);
            }
        }
    }
    printf("PASS: all styles x 12 keys x chromatic range (41..91)\n");
}

static void test_chord_evolution_on_repeated_note(void)
{
    harm_state_t h;
    harm_cfg_t cfg = {HARM_MODE_CHOIR, 0, HARM_STYLE_CHORALE, 65, 4, 0};
    harm_chord_t first;
    int changes = 0, i;

    harm_init(&h, 42u);
    harm_set_cfg(&h, &cfg);

    harm_note_on(&h, 72, 110); /* C5 */
    first = h.out.chord;
    harm_note_off(&h, 72);

    for (i = 0; i < 6; i++) {
        harm_chord_t prev = h.out.chord;
        harm_note_on(&h, 72, 110);
        if (h.out.chord.root != prev.root || h.out.chord.qual != prev.qual)
            changes++;
        harm_note_off(&h, 72);
    }
    assert(changes >= 4);
    (void)first;
    printf("PASS: repeated note evolves chords (%d/6 changes)\n", changes);
}

static void test_reharmonize_button(void)
{
    harm_state_t h;
    harm_cfg_t cfg = {HARM_MODE_CHOIR, 0, HARM_STYLE_LUSH7, 30, 4, 0};
    int changed_count = 0, i;

    harm_init(&h, 99u);
    harm_set_cfg(&h, &cfg);

    harm_note_on(&h, 69, 95); /* A4 */
    for (i = 0; i < 4; i++) {
        changed_count += harm_reharmonize(&h);
        check_non_crossing(&h.out);
        assert(h.out.notes[3] == 69);
    }
    assert(changed_count >= 3);
    printf("PASS: SEQ reharmonize cycles alternate chords (%d/4)\n", changed_count);
}

static void test_legato_stack_and_hold(void)
{
    harm_state_t h;
    harm_init(&h, 7u);

    harm_note_on(&h, 64, 90);  /* E4 */
    assert(h.out.notes[3] == 64);
    harm_note_on(&h, 67, 100); /* G4 */
    assert(h.out.notes[3] == 67);
    harm_note_off(&h, 67);     /* falls back to E4 */
    assert(h.out.gate_mask == 0x0Fu);
    assert(h.out.notes[3] == 64);

    harm_set_hold(&h, 1);
    harm_note_off(&h, 64);     /* stays latched */
    assert(h.out.gate_mask == 0x0Fu);
    assert(h.latched == 1u);

    harm_note_on(&h, 72, 105); /* new note glides while hold stays on */
    assert(h.out.notes[3] == 72);
    harm_note_off(&h, 72);
    assert(h.out.gate_mask == 0x0Fu);

    harm_set_hold(&h, 0);      /* releasing hold releases drone */
    assert(h.out.gate_mask == 0u);
    printf("PASS: legato stack and hold/drone latch\n");
}

static void test_scale_lock_and_voice_count(void)
{
    harm_state_t h;
    harm_cfg_t cfg = {HARM_MODE_CHOIR, 0, HARM_STYLE_CHORALE, 40, 2, 1};
    harm_init(&h, 11u);
    harm_set_cfg(&h, &cfg);

    harm_note_on(&h, 61, 100); /* C#4 -> snaps to C4 (60) */
    assert(h.out.notes[3] == 60);
    assert(h.out.gate_mask == 0x09u); /* Bass + Soprano */

    cfg.voice_count = 3;
    harm_set_cfg(&h, &cfg);
    assert(h.out.gate_mask == 0x0Du); /* Bass + Alto + Soprano */

    cfg.voice_count = 1;
    harm_set_cfg(&h, &cfg);
    assert(h.out.gate_mask == 0x08u); /* Soprano only */
    printf("PASS: scale lock and 1..4 voice count\n");
}

static void test_free_poly(void)
{
    harm_state_t h;
    harm_cfg_t cfg = {HARM_MODE_POLY, 0, HARM_STYLE_CHORALE, 40, 4, 0};
    harm_init(&h, 5u);
    harm_set_cfg(&h, &cfg);

    harm_note_on(&h, 48, 80);  /* C3 -> Bass (0) */
    harm_note_on(&h, 55, 85);  /* G3 -> Tenor (1) */
    harm_note_on(&h, 64, 90);  /* E4 -> Alto (2) */
    harm_note_on(&h, 72, 100); /* C5 -> Soprano (3) */
    assert(h.out.gate_mask == 0x0Fu);
    assert(h.out.notes[0] == 48);
    assert(h.out.notes[1] == 55);
    assert(h.out.notes[2] == 64);
    assert(h.out.notes[3] == 72);

    /* 5th note steals oldest (slot 0, C3). */
    harm_note_on(&h, 76, 110);
    assert(h.out.gate_mask == 0x0Fu);
    assert(h.out.notes[0] == 76);

    harm_note_off(&h, 55);
    assert(h.out.gate_mask == 0x0Du);
    printf("PASS: free poly tessitura mapping and voice stealing\n");
}

static void test_smooth_chorale_progression_print(void)
{
    static const int MEL[] = {64, 67, 69, 67, 67, 65, 64, 62, 60, 60};
    harm_state_t h;
    harm_cfg_t cfg = {HARM_MODE_CHOIR, 0, HARM_STYLE_CHORALE, 50, 4, 0};
    int i, total_move = 0;
    int8_t prev[4] = {0, 0, 0, 0};

    harm_init(&h, 2026u);
    harm_set_cfg(&h, &cfg);
    printf("Sample CHORALE in C:\n");
    for (i = 0; i < 10; i++) {
        harm_note_on(&h, MEL[i], 100);
        check_non_crossing(&h.out);
        printf("  lead=%d -> %-6s [%d %d %d %d]\n",
               MEL[i], h.out.chord_name,
               h.out.notes[0], h.out.notes[1], h.out.notes[2], h.out.notes[3]);
        if (i > 0) {
            int v;
            for (v = 0; v < 3; v++) {
                int d = h.out.notes[v] - prev[v];
                total_move += d < 0 ? -d : d;
            }
        }
        memcpy(prev, h.out.notes, 4);
    }
    /* Average backing-voice step per chord change should stay small & smooth. */
    assert(total_move < 9 * 14);
    printf("PASS: smooth voice-leading (total backing motion = %d st over 9 steps)\n", total_move);
}

int main(void)
{
    test_all_styles_keys_and_chromatics();
    test_chord_evolution_on_repeated_note();
    test_reharmonize_button();
    test_legato_stack_and_hold();
    test_scale_lock_and_voice_count();
    test_free_poly();
    test_smooth_chorale_progression_print();
    printf("ALL HARMONIZER TESTS PASSED\n");
    return 0;
}
