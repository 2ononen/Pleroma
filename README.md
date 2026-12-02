# PLEROMA

Generative ambient worlds for the **Sonicake Pocket Master**. This is unofficial firmware: Sonicake does not make it or support it.

Eight worlds, in the spirit of HAPAX. Each one is a complete soundscape that plays itself:

- a **drone**
- a **cloud** of slowly dissolving chords
- **sparks**: bells, plucks or glass notes picked from the scale
- a **weather** texture underneath

Each world also has its own effects: chorus, ping-pong echoes, and a large reverb with octave shimmer and FREEZE. A slow "weather" process keeps every world changing. Brightness, density and the balance between drone and chords drift every half minute or so. MUTATE draws a new weather and a new key.

The guitar still goes through the pedal's own effects. PLEROMA's sound is mixed in after them (see `docs/hardware/BOARD.md`), so you can play over a world.

## Play it in the browser

`docs/index.html` is PLEROMA running in a browser: the same C core, compiled to WebAssembly, with the screen, the knob and both buttons. Its audio is bit-identical to a native build of the same code. To serve it from the repo: on GitHub, open Settings → Pages, set the source to the `main` branch and the `/docs` folder, and save. The page then appears at `https://<you>.github.io/pleroma/`. It's one self-contained file, so you can also just open it from disk.

To rebuild it after changing the core, run `python3 -I tools/make_web.py`. It needs clang with the wasm32 target and wasm-ld (`apt install clang lld`).

## The screen

Each world draws its own generative particles, driven by the sound: AURORA's falling curtains of light, ABYSS's rising bubbles with a sonar ring for every glass note, CATHEDRAL's dust in shafts of light, TIDES' swells with foam and splashes, EMBERS' rising sparks, ORBIT's bodies on their ellipses with a comet for every bell, MONSOON's rain and ripples, ELYSIUM's pollen on a slow flow field. Every sparkle in the sound is an event on the screen. DENSITY sets how many particles are born, MOTION and TAPE how fast everything moves, and FREEZE stops the picture where it is. A soft glow along the horizon breathes with the drone. (`core/scene.c`; about 5 M instructions a second on the pedal, under 2 % of its CPU.)

## Controls

| | |
|---|---|
| **encoder turn** | TAPE: the speed of the whole world, from −12 semitones (half speed) to +7. Pitch, echoes, reverb and time all move together, gliding like a tape machine. Slow turns step ¼ semitone, fast turns whole semitones, and it stops at normal speed on the way through. |
| **encoder held + turn** | the current page's value: VOLUME, DENSITY, TONE, SPACE, MOTION |
| **encoder press** | next page |
| **encoder hold** (0.8 s, without turning) | POWER OFF? |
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

GitHub Actions builds it on every push (`.github/workflows/device.yml`). Download `pleroma.bin` from the run's **Artifacts**. The first run builds the compiler, which takes about 10 minutes; after that it's cached.

To build it yourself, you need two things:
- **The nds32 v3f toolchain** (GCC 4.9.4, ABI2 FP+, the same compiler the SDK was built with). `tools/build_toolchain.sh` builds it from Andes's public AndeSight v3.2.5 sources on github.com/andestech, with newlib in place of Andes's closed mculib.
- **The MVsilicon BP10xx SDK**: `MVsB1_Base_SDK`, from <https://github.com/leadercxn/bp1048_sdk_v0.1.12>.

```bash
sudo apt install libgmp-dev libmpfr-dev libmpc-dev texinfo flex bison
tools/build_toolchain.sh ~/nds32
PATH=~/nds32/bin:$PATH make -C device SDK=/path/to/MVsB1_Base_SDK      # -> build/device/pleroma.bin
```

Molecular's Docker route (`tools/toolchain.Dockerfile`, Andes's binary toolchain) works too.

If the pedal's log (`./pmmidi send F07D4CF7 3`) shows a high `load %`, or any `short` or `late` audio exchanges, build with fewer chord voices (`make -C device ... PL_NPAD=8`), or a lower TAPE ceiling (`PL_TAPE_MAX=5`). At +7 the engine renders 1.5× as many blocks, about 114,000 instructions a block on the simulator in a heavy case, against about 76,600 at normal speed.

## Status

**PLEROMA has not run on a real pedal yet.** Here's what has been checked without one.

**Same code everywhere:** the browser build is bit-identical to a native build of the same C code.

**Simulated pedal CPU:** the engine was compiled with the device's exact flags and run on Andes's nds32 instruction simulator, which includes the FPU. Its output matches the PC build sample for sample at first. Later the two drift apart, because tiny rounding differences change when a random note lands (gcc and clang builds on a PC do the same). All 8 worlds come out within about 1 dB of the PC build, finite and bounded. There are no double-precision instructions in the engine.

**CPU:** on that simulator, PLEROMA takes about 68,500 instructions per 32-frame block in a heavy case (ORBIT, DENSITY and SPACE at max). Molecular takes about 37,000 to 58,000 for typical molecules, and runs comfortably on real pedals. The budget is about 209,000 cycles per block (726 µs at 288 MHz). Drawing the screen adds about 3.5 M instructions a second.

**RAM:** data ends at `0x200348B0`, about 30 KB under the limit of `0x2003BF00`.

**Device layer:** `device/` is Molecular build 75's, which runs on real pedals. The changes are `main.c` (no patch storage), the USB name, and `retarget_shim.c`, which lets the SDK's retarget.c build with newlib.

## Layout

```
core/      the engine (engine.c), the worlds (worlds.c), controls and screens (app.c), the particle scenes (scene.c), drawing (gfx.c, Molecular's)
device/    the board: Molecular's HAL, ARM link, USB-MIDI, startup, linker script; main.c adapted
tests/     host tests and renders
web/       the WebAssembly glue (web.c) and the player page's template; docs/index.html is the built page
tools/     install.html (Web MIDI installer), make_update.py, htfw.py, sonicake_proto.py, pmmidi, nds (Docker)
docs/hardware/   Molecular's findings on the board, boot chain and update protocol
```

## Credits and licence

GPL-3.0-only (`LICENSE`). PLEROMA builds on **MOLECULAR** by Nuno Zimas (<https://github.com/nzimas/molecular>, GPL-3.0). From it come the reverse-engineered board, boot chain and update protocol, the whole device layer, the drawing code, the transfer code in `install.html`, and the tools. The hardware notes in `docs/hardware/` are his, under MIT (`LICENSES/MIT.txt`). The engine, the worlds and the controls are PLEROMA's own.
