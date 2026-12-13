# Experimental `.psyn` synth host on the Original Tracker (MK66)

Status: **experimental, off by default, build-verified only. Not run on hardware.**
Branch: `claude/original-psyn-host` (based on `main`). Companion plugin builds:
`Fischticks/PSYN_workshop`, branch `claude/psyn-original-plus-targets` (`make psyn TARGET=original`).

## Build

```
make original                    # unchanged: stock Original firmware
make original ORIGINAL_PSYN=1    # experimental: libPolySynth linked, FEATURE_SYNTH on
```

`ORIGINAL_PSYN=1` builds `libPolySynth` for MK66 (`PLATFORM=MK66 PRODUCT=TrackerOriginal`, Cortex-M4F, FPv4-SP,
`-Os`), compiles core with `-DFEATURE_SYNTH -DFEATURE_SYNTH_ORIGINAL -DPRODUCT_TRACKER_ORIGINAL`, and links it.

## What was verified (xPack arm-none-eabi-gcc 10.3.1-2.3, clean builds)

| Build | FLASH (1 MB) | RAM (256 KB) | SDRAM (16 MB) |
|---|---|---|---|
| `make original` (this branch) | 914,420 B (87.21%) | 180,860 B | 15,686,400 B |
| `make original ORIGINAL_PSYN=1` | 1,031,636 B (98.38%) | 188,552 B | 16,626,456 B (99.10%) |

* The flag-off Original numbers are identical to `main` before the change.
* `make plus` still builds (exit 0). Plus/Mini binary size was not compared against `main`.
* Not done: any run on hardware, any audio, any test of the loader on an M4.

## Changes

* `synth/makefile`: MK66 branch fixed (IMX-only defines moved under `PLATFORM=IMX`, `-mfp16-format=ieee`, `-Os` on MK66),
  new product `TrackerOriginal`.
* `synth/config/config.h`, `registry.cpp`: `PRODUCT_TRACKER_ORIGINAL` treated like Plus for synth config.
* `synth/include/PolySynth/MemoryBudget.h` (new): per-product SDRAM budgets. Plus/Mini values unchanged (6 MB pool);
  Original: arena 512 KB, preload cap 256 KB, synth sample pool 256 KB, misc 128 KB = 896 KB.
* `PsynLoader.cpp`: Cortex-M7 cache-register code is skipped for the Original (barriers only).
* `core/makefile`, `Makefile`, `platforms/mk66/makefile`: `ORIGINAL_PSYN` flag and linking. Core UI/file/synth glue
  (`interface FileManager Exporter effector synth libs/NewDisplay`) is built `-Os` in this mode only; audio code stays `-O2`.
* `core/source/mtStructs.h`: `PSYN_RAM_POOL_SIZE` for MK66 comes from the budget; `SAMPLE_MEMORY_SIZE` untouched.
* `core/libs/Audio/mixer.cpp`: `AudioMixer<11>/<21>` instantiated whenever `FEATURE_SYNTH` is set.
* `fIinstrEdit.cpp`, `instrumentEditor.h`: three synth blocks guarded by `GUI_HANDLE_SYNTH` (same value as before on Plus/Mini).
* `mk66fx1m0.ld`: `libPolySynth.a` `.bss` goes to the upper SRAM block like `libTracker.a` (SRAM_L is full).
* `platforms/mk66/source/psyn_syscalls.cpp` (new): weak `_gettimeofday` from the RTC.

## Not done / open

* **No synth UI on the Original** (`GUI_HANDLE_SYNTH` is 0). A `.psyn` has no way to be selected or played yet; the next
  step is a minimal test path (M1).
* **Persistence not analysed.** `mtStructs.h` has `FEATURE_SYNTH` regions (instrument counts) that change struct layouts.
  With the flag on, Original projects may not be compatible with stock Original firmware. Must be checked before use.
* **Audio path not verified:** synth voices are mixed through `AudioMixer<11>/<21>` on the Original's mixer; untested.
* **Flash margin is about 17 KB.** Further growth needs cuts (candidates: fmt `format.o` 27 KB, unused sequencer/arp/grid
  classes ~25 KB, `PsynLoader` 19 KB).
* SDRAM headroom is about 150 KB; the pool is a static array, so the linker enforces it.
* Plugin code executes from SDRAM (system bus). Its speed is unmeasured.
* No `.psyn` target/CPU field in the header, so an M7 image is not rejected on the Original (faults on FPv5 instructions).

## Optimization notes

Implemented: smaller arena/preload/sample-pool limits (MemoryBudget.h); `-Os` host; `fpv4-sp-d16` plugins from PSYN_workshop.

Findings that changed the plan:
* **Hot code in SRAM does not fit as-is.** Moving `PolySynth::update` (2.2 KB) to `.fastrun` made `.data` push SRAM_L past
  0x20000000 (link error), so the lower SRAM block has under ~2 KB spare. The "79 KB free" is in the upper block, which the
  `.data` copy cannot use without a linker-script change. I removed that experiment. Next idea: a dedicated section in the
  upper SRAM block loaded by an explicit copy at startup.
* **A mono path already exists** in `synth_PolySynth.cpp` (`monoPart`, `reuseUnmodifiedMono`); mono plugins already skip the
  stereo work. Nothing further was added.
* **`format.o` (fmt) is the biggest single host object.** Replacing float formatting would save about 20 KB.

Plus/Mini ideas, **documented only, not implemented**:
* Place the hottest plugin functions in ITCM (about 66 KB free per `docs/memory_map.md`): needs a self-contained hot section
  or `-mlong-calls` (SDRAM and ITCM are far apart) and a per-plugin budget with eviction. Profile first; the M7 caches may
  already hide most of the cost.
* DTCM has only about 13–15 KB free, so hot data cannot follow the code.
* Voice loops: prefer multiply-accumulate patterns and fewer divides (benefits M7 and M4).
* Arena/preload limits give little on Plus/Mini: the pool is fixed and SDRAM is nearly full.

## Minimal test path (boot self-test)

Status: **Implemented, build-verified only. Not run on hardware.**

Opt-in, default off. Build with:

    make original ORIGINAL_PSYN=1 ORIGINAL_PSYN_SELFTEST=1

(run `make clean` when switching flags; the flag changes core objects.)

Behaviour (`core/synth/PsynSelfTest.{h,cpp}`, hooked from `TrackerImpl::init/update`):
1. ~3 s after boot, waits for the SD card, then writes `/<system>/Synths/psyn_selftest.log`
   (recreated each boot).
2. Logs every plugin type found in `Synths/*.psyn`, plus audio CPU %, free RAM, max stack.
3. For each type: loads it on part 0 (4 voices, capped by the plugin's max), plays notes
   48/60/67 (900 ms on, 1200 ms off) via `Synth::triggerTestNote`, and logs audio CPU %
   (last/avg/max) while each note is held.
4. Ends with `DONE`.

Use: build the plugins with `make psyn-all` in PSYN_workshop (`TARGET=original`), copy the
`-original` `.psyn` files into `Synths/` on the SD card, flash, boot, listen, then read the log.
No UI is involved (the synth editor is not built on the Original). Project/instrument
compatibility is deliberately out of scope for this step.

Build evidence (xPack GCC 10.3.1):
- `ORIGINAL_PSYN=1 ORIGINAL_PSYN_SELFTEST=1`: FLASH 1,033,380 B (98.55%, ~15 KB margin),
  RAM 188,616 B, SDRAM 16,626,456 B.
- Flag-off `make original`: FLASH 914,420 / RAM 180,860 / SDRAM 15,686,400 (identical to baseline).
- `make plus`: builds (exit 0).
Not verified: loader behaviour on an M4, audio output, CPU figures, SD logging on hardware.

## Flash reduction (step 1: drop fmt on the Original)

Status: **Implemented, build-verified and host-tested. Not run on hardware.**

fmt's float formatting (dragonbox/dragon4) was ~31 KB of the image (35 KB of `format.o`), all
for a handful of display strings. `synth/include/PolySynth/LiteFormat.h` adds `POLY_FORMAT(...)`:
- `PRODUCT_TRACKER_ORIGINAL`: small formatter for `{}`, `{:d}`, `{:.Nf}` (~0.7 KB).
- All other products: expands to `fmt::format` (Plus/Mini code unchanged; `make plus` builds).

Call sites switched: `synths_utils.h`, `MidiOutVoice.cpp`, `DelayVoice.cpp`,
`ModulationFxVoice.cpp`, `Musicology.cpp`, `core/synth/Synth.cpp`. `SynthVoiceSDK.h` (the plugin
SDK header) is untouched.

Evidence (xPack GCC 10.3.1):
| Build | FLASH |
|---|---|
| `ORIGINAL_PSYN=1` before | 1,031,636 B (98.38%) |
| `ORIGINAL_PSYN=1` after | 995,768 B (94.96%), -35,868 B |
| `ORIGINAL_PSYN=1 ORIGINAL_PSYN_SELFTEST=1` after | 997,520 B (95.13%) |
| flag-off `make original` | 914,420 B (unchanged) |
- Host test (g++ vs real fmt): 1.4 M random float values over the format strings in use plus
  the `{:d}`/path/name patterns: 0 differences. Edge cases: values >= 1e15 print `inf`;
  `-ffast-math` makes NaN handling unreliable (not expected in these displays).
- Experiment, not committed: enabling the synth UI on the Original
  (`GUI_HANDLE_SYNTH` for `FEATURE_SYNTH_ORIGINAL`) now links at 1,028,884 B (98.12%),
  ~19.7 KB margin. Before this change it overflowed by 16,104 B.

Next flash candidates: unused PolySynth sequencer/arp/grid classes (SequencerEngineImpl,
Musicology, GridMapperImpl, ArpTrack), more `-Os` directories, unused UI screens.

## Synth UI on the Original (`ORIGINAL_PSYN_UI=1`)

Status: **Enabled behind a flag (default off). Build-verified only; not run on hardware.**

    make original ORIGINAL_PSYN=1 ORIGINAL_PSYN_UI=1

Defines `FEATURE_SYNTH_ORIGINAL_UI`, which makes `GUI_HANDLE_SYNTH` 1 so the existing synth
editor, patch editor, macros and the instrument-editor / pattern / project / popup hooks are
compiled for the Original. Requires `ORIGINAL_PSYN=1`. The UI sources are the shared ones used
on Tracker+/Mini; no UI code was changed.

Builds (xPack GCC 10.3.1): UI on = 1,028,884 B flash (98.12%, ~19.7 KB margin); UI + self-test
= 1,030,500 B (98.28%); `ORIGINAL_PSYN=1` without UI = 995,768 B; flag-off `make original`
= 914,420 B (unchanged); `make plus` builds.

Not verified: whether the editor is reachable and usable with the Original's controls, redraw
performance, and whether anything in it assumes Plus-only hardware. Needs a hardware pass.
