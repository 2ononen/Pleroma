# PLEROMA

Generative ambient worlds for the **Sonicake Pocket Master**. This is unofficial firmware: Sonicake does not make it or support it.

Eight worlds, in the spirit of HAPAX. Each one is a complete soundscape that plays itself:

- a **drone**
- a **cloud** of slowly dissolving chords
- **sparks**: bells, plucks or glass notes picked from the scale
- a **weather** texture underneath

Each world also has its own effects: chorus, ping-pong echoes, and a large reverb with octave shimmer and FREEZE. A slow "weather" process keeps every world changing. Brightness, density and the balance between drone and chords drift every half minute or so. MUTATE draws a new weather and a new key.

The guitar still goes through the pedal's own effects. PLEROMA's sound is mixed in after them (see `docs/hardware/BOARD.md`), so you can play over a world.

## Controls

| | |
|---|---|
| **encoder turn** | the current page's value: VOLUME, DENSITY, TONE, SPACE, MOTION |
| **encoder press** | next page |
| **encoder hold** (0.8 s) | POWER OFF? |
| **left / right button** | previous / next world (it morphs there over ~5 s, and the drone glides to the new root) |
| **left hold** | FREEZE: the reverb holds what it has, and the generators drop back to a whisper |
| **right hold** | MUTATE: new weather, a new transposition (0, ±2, ±3 or ±5 semitones), a new chord |
| **both side buttons, 3 s** | update mode (for installing) |

To power on, hold the encoder, then choose YES. On battery, choosing NO or waiting 10 s cuts the power again.

| page | does |
|---|---|
| VOLUME | output level, on a squared curve |
| DENSITY | how often sparks come, how often chords change, and how loud the chords and weather are |
| TONE | brightness of every filter, the echo feedback and the reverb's damping |
| SPACE | reverb size, decay and mix, and the echo mix and feedback |
| MOTION | speed of the LFOs, swells, gusts, chorus and weather |

## Worlds

| | scale | character |
|---|---|---|
| AURORA | D Lydian | bright veils, FM bells high up, thin polar wind |
| ABYSS | D Phrygian | deep drone, rare sonar glass, slow surf far above |
| CATHEDRAL | A Dorian | a choir of sines, stone air, held shimmer |
| TIDES | E major pentatonic | plucked strings over breaking surf |
| EMBERS | G Aeolian | dark plucks, a crackling fire |
| ORBIT | C minor pentatonic | FM bells in long echoes, a station's hum |
| MONSOON | B Hirajoshi | glass notes in warm rain |
| ELYSIUM | F Ionian | wide chords, lots of shimmer |

Worlds are data, in `core/worlds.c`. To add one, append a row, then run `./build.sh` to check its level. Each world has a `trim_db` so all worlds sit near −23 dBFS RMS.

## Install

1. Build `pleroma.bin` (see below), or get one from someone who has the toolchain.
2. Open `tools/install.html` in desktop Chrome, Edge or Opera. It's one file and needs no network. Choose `pleroma.bin`, find the pedal, then install. It takes about 2 minutes.

The page sends only the application section (`b`). Sonicake's loader (flash_boot) is never written, so this always works to get back:

- **Back to stock:** in the same page, pick a Sonicake firmware file (for example V1.3.3) under BACK TO STOCK.
- **If it ever starts dark:** power on while holding both side buttons. The pedal comes up in update mode, and either install works from there.

On a Mac there is also `tools/pmmidi` (Molecular's CoreMIDI tool):

```bash
python3 -I tools/make_update.py build/device/pleroma.bin build/device/pleroma_update.txt
./pmmidi send F00F0C0001000000020101060FF7   # into update mode
./pmmidi update build/device/pleroma_update.txt
```

## Build

### Host tests (any computer with a C compiler)

```bash
./build.sh            # must print "all passed"
./build.sh render     # also writes build/audio/*.wav (each world, and a 5-minute tour) and build/screens/
```

What the tests check:
- Every world with 8 seeds over 3 minutes: finite, peaks below the limit, no DC, no sample jumps, and levels within 8 dB of each other.
- All 32 corners of the macros.
- FREEZE held for 10 minutes at full SPACE.
- Every control flow: POWER ON?, pages, worlds, holds, POWER OFF?, and the 10 s timeout.
- The time a block takes.

The core is single-precision only. `-Wdouble-promotion` is an error for it, because the pedal's FPU has no double precision. GitHub Actions runs the tests on every push (`.github/workflows/host.yml`).

### The device image

The device image needs exactly what Molecular's does. Neither is in this tree:
- **The MVsilicon BP10xx SDK**: `MVsB1_Base_SDK`, from <https://github.com/leadercxn/bp1048_sdk_v0.1.12>.
- **The Andes `nds32le-elf-mculib-v3f` toolchain**: GCC 4.9.4, ABI2 FP+. It comes from Andes (AndeSight) and isn't published openly.

```bash
docker build --platform linux/amd64 -t sonicake-nds -f tools/toolchain.Dockerfile tools
tools/nds make -C device SDK=/path/to/MVsB1_Base_SDK      # -> build/device/pleroma.bin
python3 -I device/verify.py build/device/pleroma.bin stock_b_section.bin
```

If the pedal's log (`./pmmidi send F07D4CF7 3`) shows a high `load %`, or any `short` or `late` audio exchanges, build with fewer chord voices:

```bash
tools/nds make -C device SDK=... PL_NPAD=8
```

## Status

**PLEROMA has not run on a pedal yet.** Here's what's known and what isn't.

**The device layer** (`device/`) is Molecular build 75's, unchanged apart from `main.c` (no patch storage) and the USB name. That layer runs on real pedals, and so do its bring-up, the ARM audio link, the keys, the screen and the update-mode gestures. PLEROMA's `device/main.c` passes a syntax check against the SDK's headers, but it hasn't been compiled by the Andes toolchain.

**RAM:** the core's static data is 171 KB, framebuffer included. Molecular's is 200 KB, measured the same way on the host, and Molecular fits.

**CPU:** on the same host, a block takes 5.3 µs at full DENSITY, against Molecular's 3.8 µs average. Molecular runs comfortably on the pedal. PLEROMA's figure on the pedal has to be measured there; the log reports it.

The audio is float rather than Molecular's fixed point. The BP10xx FPU is single precision, and the Makefile rejects any double instruction.

## Layout

```
core/      the engine (engine.c), the worlds (worlds.c), controls and screens (app.c), drawing (gfx.c, Molecular's)
device/    the board: Molecular's HAL, ARM link, USB-MIDI, startup, linker script; main.c adapted
tests/     host tests and renders
tools/     install.html (Web MIDI installer), make_update.py, htfw.py, sonicake_proto.py, pmmidi, nds (Docker)
docs/hardware/   Molecular's findings on the board, boot chain and update protocol
```

## Credits and licence

GPL-3.0-only (`LICENSE`). PLEROMA builds on **MOLECULAR** by Nuno Zimas (<https://github.com/nzimas/molecular>, GPL-3.0). From it come the reverse-engineered board, boot chain and update protocol, the whole device layer, the drawing code, the transfer code in `install.html`, and the tools. The hardware notes in `docs/hardware/` are his, under MIT (`LICENSES/MIT.txt`). The engine, the worlds and the controls are PLEROMA's own.
