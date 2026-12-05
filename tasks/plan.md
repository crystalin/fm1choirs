# Plan: CHOIR-1 (FM-1 Firmware)

Implements [SPEC.md](../SPEC.md) on top of `charlesvestal/fm1-base` (`base/` submodule, MPL-2.0).

## Architecture & Module Dependencies

```text
harmonizer.h/.c ──┐
choir_dsp.h/.c  ──┼──▶ app/app.c + app/app.h + app/presets.h ──▶ fm1-base (device / host / web)
mouth_gfx.h/.c  ──┘
```

All three core modules are pure C99, zero `double`, zero `malloc`, no hardware MMIO, and compile standalone on host `gcc` (with `-Wall -Wextra -Werror -Wdouble-promotion -Wfloat-conversion`) as well as under `fm1-base` (`pi32v2` clang 4.0.1 for device, `cc` for host simulator, `emcc` for browser emulator).

### Compilation split inside `fm1-base`
- **Separate `-O2` units (`fm1.toml`: `o2 = [...]`):**
  - `harmonizer.c` — chord transition scoring and SATB voice-leading search
  - `choir_dsp.c` — 4-voice glottal + 4-formant SVF vocal synth, chorus, and 4-ch Hadamard FDN hall reverb
  - `mouth_gfx.c` — per-pixel shaded procedural elastic mouth strip rasterizer & spring physics
- **Unity build (`app.c` after `fm1-base` platform, `-Os`):**
  - Panel/encoder/button handling, `APP_TOUCH` velocity + pressure reading, MIDI in/out, key LED glow, 8 factory presets, A/B flash persistence, `cv_text` HUD overlay over `mouth_gfx` strips, screen-reader cues (`app_say` / `ann_say`).

### RAM / Pool Budget (FM-1)
- `APP_CANVAS_PX = 240 * 120` (57.6 KB in `.pool`) — entire 240×240 screen renders in 2 DMA passes (`y=0..119`, `y=120..239`).
- `choir_dsp` pool buffers (`PLAT_POOL` or caller-supplied static pool struct):
  - 4-ch FDN hall reverb delay lines (~1487 + 1907 + 2381 + 2903 = ~8,678 floats ≈ 34.7 KB) + 2 stereo pre-diffuser allpasses (~1,024 floats ≈ 4 KB)
  - Stereo modulated ensemble chorus delay line (~2,048 floats ≈ 8 KB)
  - Total DSP delay RAM ≈ 47 KB in `.pool` (well within `.pool` capacity; if tighter on device linker check, switch reverb/chorus delay storage to `int16_t` Q15 to halve to ~23.5 KB).

### Key Technical Decisions & Risks
1. **RGB565 byte order:** `fm1-base`'s `cv_px` stores big-endian (`swap16`) RGB565. `mouth_gfx` will write byte-swapped pixels directly into a caller-supplied `uint16_t *` strip (with a flag or helper macro `MGFX_PACK_BE` for raw RGB565 in unit tests).
2. **Audio warmth & intelligibility:** Plain saw+bandpass sounds buzzy/thin. We use:
   - Differentiable Rosenberg-style asymmetric glottal pulse (bandlimited via PolyBLEP at glottal closure discontinuity) + dynamic 1-pole spectral tilt lowpass driven by openness/velocity.
   - Glottal-modulated aspiration noise (`1.5–4 kHz` bandpass) injected into the vocal tract.
   - 4 parallel Cytomic/TPT SVF bandpass resonators (`F1..F4`) with accurate SATB formant frequencies/bandwidths/gains across `MM, OO, OH, AH, EH, EE`, per-voice formant micro-offset, and pitch-adaptive `F1` tracking (*aggiustamento*).
   - Subtle modulated ensemble chorus + 4-ch Hadamard FDN cathedral reverb with damping LP in feedback.
3. **Musicality of Auto-Choir:** Pre-computed transition weights per style (`CHORALE`, `HAUNTED`, `LUSH 7TH`, `SACRED`, `CHROMATIC`, `UNISON`) across diatonic + borrowed/secondary-dominant/chromatic-mediant chords; novelty penalty scaled by `surprise` so repeated melody notes keep evolving; SATB voicing solver penalizing crossings, parallel 5ths/8ves, awkward spacing, and missing 3rds while rewarding contrary motion.
4. **Device math safety:** Use `fastmath.h` exclusively (`fm_sinf`, `fm_cosf`, `fm_tanf`, `fm_tanhf`, `fm_exp2f`, `fm_sqrtf`, `fm_flush`). Never link `libm` or trigger soft-double helpers.
5. **Dual-core / CPU headroom:** Start single-core (simpler, lower power). 4 voices × 4 SVFs + 1 control update / 32 samples + 4-ch FDN at `-O2` should run well inside 5.8 ms (`APP_BLOCK = 256`). Measure with host benchmark and verify linker/stack checks.
6. **Newer FM-1 hardware:** `fm1-base` (`felucca-bsp`) supports both Puya (`0x856014`) and `UC25HQ80` (`0xB36014`) flash chips and newer ST7789 init automatically. Keep `0xE0000–0xFBFFF` untouched.

## Execution Phases & Verification Checkpoints

1. **Setup:** Repo init, `base/` submodule, `.gitignore`, `build.sh`, JieLi `pi32v2` toolchain + 3 AC79 SDK files in `base/.toolchain/`.
   - *Checkpoint:* `base/.toolchain/jieli/toolchain/pi32v2/bin/clang` exists; Pillow + `raqm` confirmed.
2. **Core Module 1 (`harmonizer`):** Implement `app/harmonizer.h/.c` + `tests/test_harmonizer.c`.
   - *Checkpoint:* Compiles with `-Wall -Wextra -Werror -Wdouble-promotion`, all assertions pass.
3. **Core Module 2 (`choir_dsp`):** Implement `app/choir_dsp.h/.c` + `tests/test_dsp.c` + `tests/render_demo.c`.
   - *Checkpoint:* Unit tests pass (no NaN/Inf, spectral formant peaks verified for `OO/AH/EE`, decay, silence floor, headroom); demo WAVs rendered and analyzed.
4. **Core Module 3 (`mouth_gfx`):** Implement `app/mouth_gfx.h/.c` + `tests/test_mouth.c`.
   - *Checkpoint:* Physics convergence & bounds tests pass; sample 240×240 PNG frames exported and visually inspected via `read_file`.
5. **App Integration (`app`):** Create `app/fm1.toml`, `app/words.tsv`, `app/presets.h`, `app/app.h`, `app/app.c`.
   - *Checkpoint:* `./build.sh --host` builds cleanly.
6. **Full Verification:** Run `tests/run_unit.sh`, `tests/run_sim.sh` (verify screenshots visually + `app_expect` state assertions + touch pressure/velocity + save/reload), and `./build.sh --no-ble` (`.fwsc` package + soft-double/size/stack checks).
