# Todo: CHOIR-1

- [x] Initialize local git repo and add `charlesvestal/fm1-base` submodule (`base/` + `base/bsp`)
- [x] Create `.gitignore`, `build.sh`, `tasks/plan.md`, and `tasks/todo.md`
- [x] Download pinned JieLi `pi32v2` Linux toolchain and 3 AC79 SDK files (`base/tools/setup_toolchain.sh --only jieli,ac79-sdk`)
- [x] Task: Implement `harmonizer` (`app/harmonizer.h`, `app/harmonizer.c`) and `tests/test_harmonizer.c`
  - Acceptance: All 6 styles × 12 keys × chromatic inputs return in-range SATB notes without crossings; repeated notes evolve when `surprise > 0`; `reharmonize` produces alternate chord; Free Poly sorts voices cleanly
  - Verify: `./tests/run_unit.sh` — PASSED
- [x] Task: Implement `choir_dsp` (`app/choir_dsp.h`, `app/choir_dsp.c`), `tests/test_dsp.c`, and `tests/render_demo.c`
  - Acceptance: Zero `double`, zero NaN/Inf under 10s rapid fuzz, distinct spectral peaks for `OO`/`AH`/`EE`, smooth Jot FDN reverb tail (~3.1s RT60 at `size=0.72`), peak bounded < int24 full-scale
  - Verify: `./tests/run_unit.sh` — PASSED (`tests/out/choir_demo.wav`: peak -4.9 dBFS, RMS -17.4 dBFS)
- [x] Task: Implement `mouth_gfx` (`app/mouth_gfx.h`, `app/mouth_gfx.c`) and `tests/test_mouth.c`
  - Acceptance: Elastic spring-damper physics stable across impulses; strip rasterizer bounds-safe across strip heights; visually convincing 4 shaded mouths in `STAGE` and `QUARTET` across 4 palettes
  - Verify: `./tests/run_unit.sh` — PASSED (previews verified in `tests/out/mouth_sheet.png`)
- [x] Task: Wire FM-1 firmware (`app/fm1.toml`, `app/words.tsv`, `app/presets.h`, `app/app.h`, `app/app.c`)
  - Acceptance: All panel buttons/encoders, `APP_TOUCH` velocity + pressure, 8 presets, key harmony LEDs, HUD overlay, USB/TRS MIDI, A/B flash storage, and `app_expect` hooks work cleanly
  - Verify: `./build.sh --host` — PASSED (0 warnings in `app/`)
- [x] Task: Run full end-to-end verification (`tests/run_sim.sh` + `./build.sh --no-ble`)
  - Acceptance: All 34 simulator assertions pass, 240×240 screenshots visually verified (`tests/out/sim_sheet.png`), `app/build/choir1.fwsc` passes soft-double/size/ramcode/MMIO checks
  - Verify: `./tests/run_unit.sh && ./tests/run_sim.sh && ./build.sh --no-ble` — PASSED (`choir1.fwsc` 616,816 B, identity `FM-1_7900`)
