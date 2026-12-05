# Spec: CHOIR-1 (FM-1 Firmware)

A standalone firmware for the **M-VAVE FM-1** pocket synthesizer inspired by *Choir*, the interactive musical toy created by David Li (with audio design by Christian Heinrichs) for Adult Swim.

---

## Capability Map

| Module id | Responsibility | Depends on |
|---|---|---|
| `harmonizer` | 4-part SATB contextual auto-harmonizer (Markov/functional transitions + voice-leading solver), scale lock, chord re-harmonize, and Free Poly allocator | — |
| `choir_dsp` | 4-voice procedural vocal synth (glottal pulse, aspiration noise, 4-formant parallel SVF vocal tract, vowel/stretch morphing, per-singer glide/vibrato/drift/lag, ensemble chorus, stereo hall reverb) | — |
| `mouth_gfx` | Procedural 240×240 RGB565 renderer for 4 elastic shaded mouths (lips, cupid's bow, specular highlight, teeth, tongue, cavity) with spring-damper physics + auto-hiding HUD overlay | — |
| `app` | `fm1-base` integration (`app.h`, `app.c`), `APP_TOUCH` velocity/pressure sensing, encoder/button mapping, key LEDs, factory presets, A/B flash storage, USB/TRS MIDI, screen-reader cues | `harmonizer`, `choir_dsp`, `mouth_gfx` |

**Build order:** `harmonizer`, `choir_dsp`, `mouth_gfx` (independent, parallelizable, host unit-testable) → `app` (integration, host simulator, browser emulator, `.fwsc` device build).

---

## 1. Objective

Turn the M-VAVE FM-1 into an immediate, expressive, standalone vocal ensemble instrument capturing the feel of Adult Swim's *Choir*:

- Press a single key (or glide across held keys) and the front lead mouth sings while **3 backing mouths** automatically wrap evolving 4-part SATB harmonies around your melody, lagging slightly with natural human swell.
- Press harder on the stock silicone keys (`APP_TOUCH` aftertouch) or twist knobs to physically **stretch the mouths open**, morph vowels (`MM → OO → OH → AH → EH → EE`), deepen vibrato, or bend pitch.
- Switch instantly to **Free Poly** mode to play up to 4 independent vocal voices directly on the 27-key keyboard.
- See all 4 **rubbery, shaded, animated mouths** bounce and stretch on the 240×240 color TFT in real time, with subtle harmony key LEDs across the keyboard.

---

## 2. Tech Stack & Hardware Constraints

- **Target hardware:** M-VAVE FM-1 — JieLi AC7911B (`pi32v2` dual-core 32-bit RISC with hardware `float` FPU, 240–320 MHz), 1 MB SPI NOR flash (both Puya `0x856014` and newer UC25HQ80 `0xB36014`), 240×240 ST7789 TFT LCD (both original and newer panel init via `fm1-base`), 27 silicone keys (`F3..G5`) with white LEDs, 14 buttons, 7 endless encoders, analog `MASTER` volume pot, USB audio/MIDI, TRS MIDI in.
- **Firmware base:** [`charlesvestal/fm1-base`](https://github.com/charlesvestal/fm1-base) (git submodule at `base/`, MPL-2.0) on top of `felucca-bsp` (handles boot, OTA loader, USB rescue, flash safety, newer LCD sequence, USB audio, USB/TRS MIDI, `lib/touch.h`).
- **App license:** MIT (or MPL-2.0 — clean-room C99 code only, no GPL DSP code copied).
- **Language:** C99 (`float` only; **zero `double` arithmetic** — enforced at link time by `fm1-base`'s build checks).
- **Audio format:** 44,100 Hz, stereo interleaved 24-bit `int32_t`, `APP_BLOCK = 256` frames (~5.8 ms).
- **Toolchain (native on WSL2 Linux x86-64):**
  - Host simulator & unit tests: `gcc` / `clang`, `python3` (+ Pillow for font generation)
  - Device `.fwsc` firmware: JieLi Linux `pi32v2` clang toolchain (`~/.jieli/toolchain`) + 3 Apache-2.0 files from `fw-AC79_AIoT_SDK` (`~/fw-AC79_AIoT_SDK`) fetched via `base/tools/setup_toolchain.sh` or `base/tools/get_toolchain.sh`
  - Browser emulator (optional): Emscripten (`emcc`) via `--web`
- **Hardware quirk:** `APP_TOUCH` gives ADC velocity + continuous pressure on keys 0–19 (`F3..C5`), and contact velocity (no pressure) on top-row keys 20–26 (`C#5..G5`).

---

## 3. Commands

```sh
# Fetch JieLi pi32v2 toolchain + 3 AC79 SDK files (one-time)
./base/tools/setup_toolchain.sh

# Run standalone pure-C unit tests (harmonizer, choir_dsp, mouth_gfx)
./tests/run_unit.sh

# Build host simulator (no JieLi toolchain required)
./build.sh --host

# Run scripted host simulator tests (audio checks + UI screenshot capture)
./tests/run_sim.sh

# Build installable FM-1 firmware package (app/build/choir1.fwsc)
./build.sh --no-ble

# Build browser emulator (requires emcc)
./build.sh --web

# Release package (app/build/choir1-X.Y.fwsc)
./build.sh --no-ble --release 0.1
```

*(BLE MIDI is disabled initially via `--no-ble` / `ble = false` to preserve flash/RAM budget; can be enabled later with `ble = true`.)*

---

## 4. Project Structure

```text
fm1choirs/
├── SPEC.md                 # This specification
├── tasks/
│   ├── plan.md             # Implementation plan (Phase 2)
│   └── todo.md             # Discrete task checklist (Phase 3)
├── build.sh                # Wrapper invoking base/tools/build.py app ...
├── base/                   # Git submodule: charlesvestal/fm1-base (with felucca-bsp)
├── app/
│   ├── fm1.toml            # Firmware config (name, id_prefix, o2 units, metadata)
│   ├── words.tsv           # Screen-reader / site strings
│   ├── app.h               # Platform contract (APP_TOUCH, APP_BLOCK, store map)
│   ├── app.c               # Main wiring: panel, touch, MIDI, presets, state, audio hook
│   ├── presets.h           # 8 factory choir presets & stage palettes
│   ├── harmonizer.h/.c     # SATB contextual auto-harmonizer & Free Poly allocator
│   ├── choir_dsp.h/.c      # Compiled -O2: 4-voice formant synth, chorus, hall reverb
│   └── mouth_gfx.h/.c      # Procedural RGB565 elastic mouth renderer & HUD overlay
└── tests/
    ├── run_unit.sh         # Builds & runs C unit tests (gcc -Wall -Wextra -Werror)
    ├── test_harmonizer.c   # Chord transitions, SATB range, voice-leading, chromatic fallback
    ├── test_dsp.c          # Stability (no NaN/Inf), formant spectral peaks, RMS, silence floor
    ├── test_mouth.c        # Spring physics convergence, rasterizer bounds safety
    ├── render_demo.c       # Renders sample WAV clips of Auto-Choir progressions for listening
    └── run_sim.sh          # Runs fm1-base host simulator scripts + captures 240x240 PNGs
```

---

## 5. Module Specifications

### 5.1 `harmonizer` — Contextual 4-Part SATB Auto-Harmonizer

- **Voices:** Fixed 4 slots ordered `0 = Bass`, `1 = Tenor`, `2 = Alto`, `3 = Soprano (Lead)`.
  - Vocal ranges: Bass `E2–E4` (40–64), Tenor `C3–A4` (48–69), Alto `F3–E5` (53–76), Soprano `C4–A5` (60–81).
- **Auto-Choir mode:**
  - Accepts lead MIDI note (mono legato stack: newest held key leads; releasing reverts to previously held key).
  - Optional **Scale Lock** snaps incoming notes into the active key/mode scale.
  - Maintains harmonic memory: `prev_chord`, `prev2_chord`, `repeat_count`, and previous 4 MIDI pitches.
  - Candidate generation: collects all chords matching the style that contain `lead_midi % 12` as a chord tone (root, 3rd, 5th, 7th, 9th, or sus4). Out-of-key chromatic notes automatically unlock borrowed chords, secondary dominants, and chromatic mediants so no key ever clashes or goes silent.
  - Chord scoring: transition weight from `prev_chord` + novelty penalty against repeating `prev_chord` / `prev2_chord` scaled by `surprise` (0..100%). Re-triggering the same lead note (or tapping `SEQ` "Next Chord") naturally progresses to a fresh chord.
  - Voicing solver: selects `(Bass, Tenor, Alto)` below `lead_midi` minimizing:
    - Semitone motion from previous voicing
    - Parallel 5th / parallel 8ve penalties
    - Voice crossing penalty
    - Upper-voice spacing > octave penalty
    - Missing 3rd / doubled leading-tone penalty
    - Contrary-motion bonus when lead leaps ≥ 3 semitones
  - Outputs: `int8_t notes[4]`, `uint8_t active_mask` (supports 1–4 enabled mouths), human-readable chord label (e.g., `Cmaj7`, `Am`, `F#dim`, `Ab`).
- **Harmony styles (6):**
  1. `CHORALE` — Warm Bach / Adult Swim *Choir* major diatonic + smooth secondary dominants
  2. `HAUNTED` — Eerie minor / Dorian with modal interchange (`bVI`, `bVII`, sus4)
  3. `LUSH 7TH` — Rich `maj7`, `min9`, `add9`, `sus2` close choral voicings
  4. `SACRED` — Modal / Renaissance open 5ths, suspended resolutions, Phrygian/Mixolydian turns
  5. `CHROMATIC` — Neo-Riemannian / chromatic mediant surreal drifts (any note works equally)
  6. `UNISON` — All enabled voices track lead (octave-doubled bass/tenor)
- **Free Poly mode:**
  - Up to 4 independent sounding notes (oldest-released then oldest-held voice stealing).
  - Notes are pitch-sorted onto SATB slots so the lowest held key animates Bass and highest animates Soprano.

### 5.2 `choir_dsp` — 4-Voice Procedural Vocal Formant Engine

- **Compiled at `-O2`** (`o2 = ["choir_dsp.c"]`), zero `double`, zero heap allocation, reverb/chorus delay buffers placed in `PLAT_POOL` (`.pool`).
- **Per-voice signal path (×4 SATB singers):**
  1. **Control & humanization (updated every 32 samples, smoothed per-sample):**
     - Portamento / glide (lead faster; backing singers add configurable staggered **Choir Lag** 0–120 ms so mouths bloom in organically behind the lead).
     - Delayed-onset sine vibrato (slightly staggered rates per voice, e.g. 4.8 / 5.1 / 5.4 / 5.7 Hz).
     - Slow filtered random pitch drift (±3–10 cents scaled by `humanize`) and subtle amplitude shimmer.
     - Attack/Release envelope with velocity sensitivity.
  2. **Glottal excitation:**
     - Bandlimited asymmetric glottal pulse (PolyBLEP-smoothed Rosenberg/LF-style excitation) feeding a 1-pole spectral-tilt lowpass whose cutoff rises with **Openness/Stretch** and velocity (closed hum = dark warm fundamental; wide belt = rich vocal harmonics).
     - Optional subtle second detuned voice layer or shared modulated stereo ensemble chorus (controlled by `width`).
  3. **Aspiration / breath noise:**
     - Xorshift32 noise bandpass-filtered (~1.5–4 kHz), lightly amplitude-modulated by glottal phase, scaled by `breath`.
  4. **Vocal tract (4 parallel 2-pole Cytomic/TPT SVF bandpass resonators: `F1, F2, F3, F4`):**
     - Distinct SATB formant tables across 6 cardinal vowels: `MM (hum) ↔ OO (u) ↔ OH (o) ↔ AH (a) ↔ EH (e) ↔ EE (i)`.
     - **Vowel** smoothly interpolates along `OO–OH–AH–EH–EE`; **Stretch/Openness** crossfades `MM` closed nasal hum toward full open vowel + widens `F1` slightly.
     - **Head Size** scales formant frequencies (`0.72×..1.38×`).
     - Pitch-adaptive `F1` tracking (*aggiustamento*) prevents hollow tone when Soprano sings above `F1`.
     - Subtle per-voice formant offset so unison notes still sound like distinct humans.
- **Master chain:**
  - Stereo pan spread matching screen geometry (Bass slight L, Tenor slight R, Alto outer L, Soprano center-R / center).
  - Stereo modulated **4-channel Hadamard FDN hall reverb** with damping lowpass in feedback path and slow LFO delay modulation (lush, non-metallic cathedral tail).
  - DC blocker + smooth rational soft-clipper (`x / (1 + |x|/k)` or cubic `tanh` approx) + smoothed `master_q12` gain to 24-bit signed stereo output.
- **Telemetry out (for `mouth_gfx`):** lock-free per-voice snapshot of `{env_level, pitch_norm, vowel_eff, stretch_eff, active}` updated each audio block.

### 5.3 `mouth_gfx` — Procedural Elastic Mouths & HUD (240×240 RGB565)

- **Scanline-banded strip rendering** into a small RAM buffer (e.g. `240 × 24` or `240 × 32` RGB565 pixels ≈ 11–15 KB, double-buffered or `lcd_sync`'d) — keeps SRAM usage lean while supporting DMA SPI1 throughput toward 60 FPS!
- **Composition (2 layouts, cycled via `ARP`):**
  - `STAGE` (default, faithful to Adult Swim *Choir*): Large foreground **Lead (Soprano)** mouth bottom-center (~124×96 px bounding box), **3 backing mouths** (Alto, Tenor, Bass) arced behind/above in perspective (~72×56 px, subtle atmospheric depth shading).
  - `QUARTET`: 2×2 symmetrical grid of equal-sized mouths (ideal for Free Poly).
- **Elastic physics:** Each mouth tracks spring-damper state (`open`, `width`, `round`, `y_pull`, `vel_*`) driven by live DSP telemetry (`env_level`, `vowel_eff`, `stretch_eff`, `pitch_norm`) plus subtle staggered idle breathing when silent. Note changes and releases produce tactile rubbery overshoot/bounce.
- **Procedural anatomy per mouth:**
  - Soft fleshy outer skin vignette blending cleanly into backdrop (no harsh boxes).
  - Quadratic/cosine upper lip contour with cupid's bow dip; plump lower lip contour stretching down with pitch/pressure.
  - Vertical/normal-approximated lip shading + curved glossy specular highlight on lower lip + subtle shading creases at mouth corners.
  - Deep crimson-to-near-black oral cavity gradient.
  - Rounded off-white upper teeth (and lower teeth peeking at wide stretch).
  - Curved shaded pink tongue whose height/width responds to vowel (`EE/EH` raised forward, `AH/OH` lowered, `OO` tucked).
  - Dimmed/closed dormant appearance when a backing voice is muted (1–4 voice count).
- **Palettes (4 selectable mood presets):** `STUDIO` (Adult Swim moody slate-teal + natural rosy flesh), `VELVET` (deep plum/burgundy + warm peach), `NOIR` (charcoal + pale crimson), `PASTEL` (soft twilight lavender + coral).
- **HUD:**
  - Idle/playing: minimalist corner badge showing current chord (`Cmaj7`), key/mode (`C CHOIR` / `POLY`), and active vowel (`AH`) — toggleable or ultra-subtle.
  - Parameter overlay: appears along the bottom ~62 px for 2.5 s when a page button or encoder moves, showing page name, 4 labeled knob value bars (`K1–K4`), and active preset/vowel.

### 5.4 `app` — Panel Controls, Presets, Storage & MIDI

**Always-active encoders:**
- `PRESET`: Cycle 8 presets (loads voice/harmony/reverb/palette; remembers edits)
- `ALGO`: Real-time **Vowel** morph (`MM/OO/OH/AH/EH/EE`)
- `SELECT`: Quick-switch **Harmony Style** (or chord invert/voice count when held)

**Page buttons (`K1–K4`):**

| Button | Page | K1 | K2 | K3 | K4 |
|---|---|---|---|---|---|
| `HOME` | Sing | Vowel | Stretch / Open | Glide | Breath |
| `EDIT` | Harmony | Mode (`CHOIR`/`POLY`) | Key (`C..B`) | Style (`CHORALE..UNISON`) | Surprise |
| `ENV` | Voice | Head Size | Attack | Release | Choir Lag |
| `LFO` | Vibrato | Depth | Rate | Humanize | Vib Delay |
| `FX` | Space | Reverb Mix | Reverb Size | Warmth / Damp | Width / Chorus |
| `GLO` | Touch & UI | Pressure Target | Pressure Depth | Sensitivity | Vel Depth |

*(Pressure targets: `STRETCH`, `VOWEL`, `VIBRATO`, `PITCH`, `STRETCH+VOW`.)*

**Action buttons:**
- `OCT-` / `OCT+`: Octave shift `-2..+2` (LEDs show offset)
- `PLAY`: **Hold / Drone** toggle (latches current chord; playing a new key glides to the next harmonized chord)
- `SEL`: Short press toggles **Auto-Choir ↔ Free Poly**; long press (0.6 s) toggles **Scale Lock**
- `SEQ`: **Re-harmonize** held note immediately (cycles to next best chord while staying on the same melody note)
- `ARP`: Cycle **active mouths** (`4 → 3 → 2 → 1 → 4`); long press cycles **Layout** (`STAGE`/`QUARTET`)
- `REC`: Cycle **Stage Palette** (`STUDIO`/`VELVET`/`NOIR`/`PASTEL`)
- `SAVE`: Save settings & user presets to flash (`OBJ_SETTINGS`); hold 1.5 s resets active preset to factory default

**Key LEDs:**
- Auto-Choir: held lead key full brightness; auto-harmonized chord tones mapped into the visible 27-key range lit softly (`plat_glow`).
- Free Poly: sounding keys lit.

**Factory presets (8):**
1. `ADULT SWIM` — Classic warm `AH/OH` SATB, `CHORALE`, lush hall, `STUDIO` palette
2. `GLASS CATHEDRAL` — Pure breathy `OO`, `LUSH 7TH`, huge reverb, `PASTEL`
3. `ELASTIC GHOSTS` — Dark nasal `OH/MM`, `HAUNTED`, slow glide & heavy drift, `NOIR`
4. `SACRED STONE` — Open resonant `AH`, `SACRED`, long decay, `VELVET`
5. `FEVER DREAM` — Bright `EE/EH`, `CHROMATIC`, quick wobble, `VELVET`
6. `HUMMING ROOM` — Soft closed `MM/OO`, `LUSH 7TH`, gentle lag, `STUDIO`
7. `TINY CHERUBS` — High head-size (`1.32×`), `CHORALE`, bright shimmer, `PASTEL`
8. `POLY QUARTET` — Free Poly `AH/OH`, immediate attack, `QUARTET` layout, `STUDIO`

**MIDI (USB & TRS In, USB Out):**
- In: Note On/Off, Pitch Bend (±2 st), Channel & Poly Aftertouch, CC1 (Vowel), CC2/CC11 (Stretch), CC5 (Glide), CC64 (Sustain/Hold), CC71 (Breath), CC91 (Reverb Mix), CC123 (All Notes Off).
- Out (USB): Played note(s) with velocity & aftertouch (channel 1).

**Flash storage (`APP_STORE_MAP`):**
- `OBJ_SETTINGS` at `0xFC000u` (magic `0x43485231u` `"CHR1"`, version byte, global touch/octave prefs + 8 preset slots), `OBJ_PANEL` at `0xDC000u`. Never touches `0xE0000–0xFBFFF` (OTA staging).

---

## 6. Code Style

Plain C99, 4-space indentation, snake_case identifiers prefixed by module (`harm_`, `cdsp_`, `mgfx_`), `float` literals with explicit `f` suffix (no `double`), `fastmath.h` on device / standard `<math.h>` wrappers in host tests, static/caller-owned state (zero `malloc`).

```c
/* Cytomic/TPT 2-pole bandpass SVF, float-only (zero double) */
static inline float svf_bandpass_step(cdsp_svf_t *f, float x)
{
    float v3 = x - f->ic2eq;
    float v1 = f->a1 * f->ic1eq + f->a2 * v3;
    float v2 = f->ic2eq + f->a2 * f->ic1eq + f->a3 * v3;
    f->ic1eq = 2.0f * v1 - f->ic1eq;
    f->ic2eq = 2.0f * v2 - f->ic2eq;
    return v1 * f->gain;
}
```

---

## 7. Testing Strategy

- **Unit tests (`tests/run_unit.sh`, compiled with `-Wall -Wextra -Werror -Wdouble-promotion -Wfloat-conversion`):**
  - `test_harmonizer`: verifies all 6 styles across all 12 keys & chromatic notes produce valid in-range SATB notes, no voice crossings, lead always matches melody (in Auto-Choir), repeated note triggers chord evolution when `surprise > 0`, `SEQ` re-harmonize produces an alternate chord, Free Poly assigns pitch-sorted voices with clean voice stealing.
  - `test_dsp`: verifies zero NaN/Inf across extreme parameters and 60s continuous fuzzing, silent floor when idle, bounded peak (no int24 wrap/clipping), distinct spectral energy shift when sweeping `OO → AH → EE` (DFT check at target F1/F2 bands), stereo width & reverb tail decay.
  - `test_mouth`: verifies spring-damper stability/convergence across impulse steps, rasterizer pixel-bound safety across arbitrary strip heights and extreme mouth openness/width values.
- **Audio audition script (`tests/render_demo.c`):** renders short 44.1 kHz WAV files (e.g. melody with Auto-Choir evolution, vowel sweep with pressure stretch) for direct ear-check / spectral inspection.
- **Host simulator tests (`tests/run_sim.sh`):** boots full `app` through `fm1-base`'s host simulator (`key K down VEL PRESS`, encoder turns, button taps, hold/re-harmonize, save/reload), validates `app_expect(...)` assertions, and exports 240×240 PNG screenshots across idle, singing (`OO`, `AH`, `EE`), quartet layout, and HUD overlay states so we can visually inspect every screen.
- **Firmware build verification (`./build.sh --no-ble`):** confirms clean `.fwsc` packaging, **0 soft-double symbols**, flash/SRAM/pool/stack budget checks, and MMIO/ROM checks pass.

---

## 8. Boundaries

- **Always:**
  - Keep every math operation strictly `float` (`-Wdouble-promotion` clean); use `fastmath.h` in firmware builds.
  - Run `./tests/run_unit.sh` after module changes and `./tests/run_sim.sh` + `./build.sh --no-ble` before declaring firmware complete.
  - Keep `base/` untouched as a clean upstream submodule (MPL-2.0).
  - Validate newer FM-1 compatibility (`UC25HQ80` flash & newer LCD sequence stay enabled via `fm1-base`).
  - Keep `0xE0000–0xFBFFF` strictly reserved for the OTA update loader.
- **Ask first:**
  - Enabling `ble = true` or `cpu2 = true` (changes flash/power/licensing surface).
  - Modifying anything inside `base/` or changing the flash storage map once saved data exists.
  - Choosing an official public `id_prefix` before publishing to The Firmware Hub (we'll pick a safe dev prefix initially and flag it).
  - Flashing directly to a connected physical FM-1 over USB.
- **Never:**
  - Copy GPL-licensed DSP/firmware code into `app/` without explicit permission and license switch.
  - Allocate dynamic memory (`malloc`/`calloc`) in audio or frame loops.
  - Use hardware MMIO registers directly inside `app/` (all hardware access goes through `plat.h`).
  - Remove failing tests or bypass `fm1-base`'s soft-double / size / stack build checks.

---

## 9. Success Criteria

1. `./tests/run_unit.sh` exits `0` with zero warnings (`-Werror -Wdouble-promotion`).
2. `./build.sh --host` and `./tests/run_sim.sh` exit `0`, producing verifiable 240×240 PNG screenshots of idle, singing vowel shapes (`OO`, `AH`, `EE`), `QUARTET` mode, and the auto-hiding HUD overlay.
3. Host-rendered WAV clips show clearly intelligible, warm, non-metallic vocal vowels (`OO/OH/AH/EE`), lush stereo reverb tail, zero clicks/zipper noise, zero NaN/clipping, and musical evolving 4-part harmonies on repeated/stepped melodies.
4. `./build.sh --no-ble` produces a valid installable `app/build/choir1.fwsc` passing all `fm1-base` checks (no soft-double, RAM/flash/pool/stack limits respected, both Puya & `UC25HQ80` flash supported).
5. Touch expressivity (`APP_TOUCH`) visibly and audibly modulates mouth stretch/vowel/vibrato/pitch in host simulator tests (`key K down VEL PRESS`).
6. *(Bonus if `emcc` is available or requested)* `./build.sh --web` produces a playable browser emulator bundle.

---

## 10. Assumptions Made

1. **No remote git repo yet:** `/home/crystalin/projects/fm1choirs` is empty; we'll run `git init` locally (no upstream `master` to pull yet) unless you point us to an existing remote.
2. **Hardware panel clarification:** Actual FM-1 hardware has 7 endless encoders (`SELECT`, `ALGO`, `PRESET`, `K1–K4`), 14 buttons, and 1 analog `MASTER` pot (no physical pitch/mod wheels), so real-time vowel/stretch control maps to `ALGO` + `K1/K2` + stock key pressure (`APP_TOUCH`) + external MIDI CC/bend.
3. **BLE MIDI off by default (`--no-ble`):** Keeps the build smaller and avoids pulling closed JieLi BLE libs for v0.1; trivial to enable later.
4. **License for `app/`:** Clean-room **MIT** (compatible with `fm1-base`'s file-level MPL-2.0).
5. **Dev package ID:** Using a temporary unused `id_prefix` for local dev builds (check against The Firmware Hub before public release).
6. **Clean-room procedural synthesis:** Inspired by Adult Swim *Choir*'s mechanics and vibe using original C99 formant DSP + Markov/voice-leading harmonizer + procedural shaded 2.5D mouths (no copyrighted assets or extracted weights from Adult Swim).
