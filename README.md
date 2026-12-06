# CHOIR-1

A standalone firmware for the **M-VAVE FM-1** pocket synthesizer inspired by *Choir*, the interactive musical toy created by David Li (with audio by Christian Heinrichs) for Adult Swim.

Built clean-room in float-only C99 on top of [`charlesvestal/fm1-base`](https://github.com/charlesvestal/fm1-base) (MPL-2.0) / `felucca-bsp`. Supports both FM-1 flash revisions (`P25Q80H` `0x856014` and `UC25HQ80` `0xB36014`) and newer ST7789 display panels.

![CHOIR-1 singing](docs/img/screen-singing.png)

**[Install directly in your browser on The Firmware Hub →](https://thefirmwarehub.com/firmware/davidschoirs/)** (Chrome/Edge over USB Web MIDI, no toolchain required)

## Features

- **4-Voice Contextual Auto-Harmonizer (`app/harmonizer.c`):** Hold a melody note on the 27-key silicone keyboard and 3 SATB backing mouths wrap smooth, voice-led chords around it. Repeating a note evolves the progression using functional transition weights and history penalties. Six styles: `CHORALE`, `HAUNTED`, `LUSH 7`, `SACRED`, `CHROMA` (Neo-Riemannian mediant drifts), and `UNISON`, plus chromatic borrowed-chord fallback and optional Scale Lock.
- **Free Poly Mode:** Toggle instantaneously (`SEL`) to play up to 4 independent voices directly across the SATB slots.
- **Procedural Vocal Formant Engine (`app/choir_dsp.c`):** Differentiated Rosenberg/PolyBLEP glottal pulse with effort-driven spectral tilt, glottal-modulated aspiration noise, 4 parallel Cytomic TPT SVF formant resonators (`MM ↔ OO ↔ OH ↔ AH ↔ EH ↔ EE`) with pitch-adaptive `F1` tracking (*aggiustamento*), staggered backing-voice lag, delayed vibrato, organic pitch drift/shimmer, stereo ensemble chorus, and a modulated 4-channel Hadamard FDN hall reverb.
- **Elastic Animated Mouths (`app/mouth_gfx.c`):** Four procedural 240×240 RGB565 shaded floating heads with cupid's bow lips, glossy lower-lip specular sheen, curved ivory teeth, shaded tongue, and underdamped spring-damper physics. Two layouts (`STAGE`, `QUARTET`) and four palettes (`STUDIO`, `VELVET`, `NOIR`, `PASTEL`).
- **Stock Key Touch Expressivity:** Uses `fm1-base`'s `APP_TOUCH` sensing—keys `F3–C5` report velocity and continuous aftertouch pressure (stretching the mouths open, morphing vowels, deepening vibrato, or scooping pitch); top-row keys `C#5–G5` report contact velocity.
- **Harmony Key LEDs:** Lead key lights bright; auto-harmonized chord tones glow dim across the keyboard.

## Controls

### Always-Active Encoders
- **`PRESET`:** Cycle 8 factory/user presets (`ADULT SWIM`, `GLASS HALL`, `ELASTIC GHOST`, `SACRED STONE`, `FEVER DREAM`, `HUMMING ROOM`, `TINY CHERUBS`, `POLY QUARTET`)
- **`ALGO`:** Morph **Vowel** (`OO → OH → AH → EH → EE`) with floating ruler overlay
- **`SELECT`:** Switch **Harmony Style**

### Page Buttons (`K1–K4`, auto-hiding 2.6 s overlay)

| Button | Page | K1 | K2 | K3 | K4 |
|---|---|---|---|---|---|
| `HOME` | Sing | Vowel | Open / Stretch | Glide | Breath |
| `EDIT` | Harmony | Mode (`CHOIR`/`POLY`) | Key (`C..B`) | Style | Motion |
| `ENV` | Voice | Head Size | Attack | Release | Choir Lag |
| `LFO` | Vibrato | Depth | Rate | Humanize | Vib Delay |
| `FX` | Space | Reverb Mix | Size | Warmth | Width |
| `GLO` | Touch | Pressure Target | Depth | Sensitivity | Velocity Depth |

### Action Buttons
- **`OCT-` / `OCT+`:** Shift octave (`-2..+2`)
- **`PLAY`:** Hold / Drone latch (green LED when active)
- **`SEL`:** Tap = toggle Auto-Choir / Free Poly · Hold 0.6 s = toggle Scale Lock
- **`SEQ`:** Re-harmonize the currently held melody note onto a fresh chord
- **`ARP`:** Tap = cycle active mouths (`4→3→2→1→4`) · Hold 0.6 s = toggle layout (`STAGE`/`QUARTET`)
- **`REC`:** Cycle stage palette (`STUDIO`, `VELVET`, `NOIR`, `PASTEL`)
- **`SAVE`:** Tap = save to A/B flash · Hold 1.5 s = reset current preset to factory default

### MIDI
- **In (USB & TRS):** Notes, Pitch Bend (±2 st), Channel/Poly Aftertouch, CC1 (Vowel), CC2/CC11 (Stretch/Open), CC5 (Glide), CC64 (Hold), CC71 (Breath), CC91 (Reverb Mix), CC120/123 (All Notes Off).
- **Out (USB):** Played notes with velocity and polyphonic aftertouch (channel 1).

## Building & Testing (Linux x86-64 / WSL2)

```sh
# 1. Fetch pinned JieLi pi32v2 toolchain + 3 AC79 SDK files into base/.toolchain/
./base/tools/setup_toolchain.sh --only jieli,ac79-sdk

# 2. Run pure-C unit tests (-Werror -Wdouble-promotion) + render tests/out/choir_demo.wav
./tests/run_unit.sh

# 3. Run host simulator tests + capture 240x240 PNG screenshots
./tests/run_sim.sh

# 4. Build installable FM-1 firmware package (app/build/choir1.fwsc)
./build.sh --no-ble

# Optional: browser emulator (requires Emscripten emcc)
./build.sh --web
```

> **Package identity:** `FM-1_31` (release `0.1.0` → `FM-1_31000100`, 8 digits; verified free against The Firmware Hub catalog/reserved ranges and GitHub code search).

## Installing on an FM-1

Back up your existing projects, voices, and samples first (requires stock V15 or a compatible custom bootloader). CHOIR-1 uses its own preset storage format and does not read projects, patches, or samples from stock or other custom firmwares.

- **One-click browser install (recommended):** Plug your FM-1 in over USB and install directly from **[The Firmware Hub](https://thefirmwarehub.com/firmware/davidschoirs/)** in Chrome or Edge.
- **Command-line install:** Download `choir1-0.1.0.fwsc` from [Releases](https://github.com/crystalin/fm1choirs/releases) (or build it locally) and run:

```sh
python3 base/tools/fm1_install.py app/build/choir1.fwsc
```

## License

- Application code (`app/`, `tests/`, `build.sh`): **MIT**
- Platform submodule (`base/`): **MPL-2.0** (`charlesvestal/fm1-base` + `hugelton/felucca-bsp`)
- Packaged JieLi AC79 SDK boot/config files (`uboot.boot`, `cfg_tool.bin`, `eq_cfg_hw.bin` inside `.fwsc`): **Apache-2.0**
