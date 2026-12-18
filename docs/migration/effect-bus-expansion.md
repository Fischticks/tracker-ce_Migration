# Effect Bus expansion (V002): architecture audit, staged plan, stage records

Handoff: "Tracker CE V002 - Effect Bus Expansion". Base feature: [effect-bus.md](effect-bus.md).
Status labels: **Implemented** = in source; **Compiled** = built with the ARM toolchain; **Hardware tested** = only when the owner reports it.

## 1. Architecture audit (verified by reading V002 source)
| Topic | Finding |
|---|---|
| Registration | `fxbus::FxType` enum in `effectDsp.h`. The stored value is `type + 1` in a project byte, so **new types are appended only**. `fxName`, `paramCount`, `paramSpec`, `formatParam`, `makeCoeffs`, `process` are the per-type switch points. |
| Slot restrictions | `effectBusLayout.h`: `typeAllowed` (what the type list offers), `slotType` (normalises an invalid stored type to Bypass when a project is loaded). Slots: 0-2 sends, 3-5 buses, 6 master. |
| Parameters | Up to 6 per effect (`kMaxParams`), one byte each: `value - min + 1`, 0 = default. Edited through `effectBusScreens.cpp` (bar per parameter; a list for choice parameters). |
| State | `fxbus::State` per slot, in `__NOINIT(EXTERNAL_RAM)` arrays in `EffectRack.cpp`. `FxSlot::prepare()` calls `resetState` when the published type changes. Coefficients are built outside the audio interrupt and published with a double buffer. |
| Paths | **Buses and Master: stereo.** Bus mixers feed `AudioEffectRack` as L/R pairs; Master is `AudioEffectMasterSlot`. **Sends: mono.** `send1Mixer`, `synthSend1Mixer` and the stock `preFxMixer[Reverb/Delay]` are mono sums; the rack processes one channel and returns it to both sides (or to the stock Reverb/Delay input). |
| Tails | A slot sleeps (`quiet`) once input and output are below half an int16 step; compressor release is respected. |
| Memory | DTC is ~98 % full, so nothing large goes there. Effect memory is in external RAM. External RAM is fully allocated: the sample pool is whatever is left, so effect memory must be subtracted from `SAMPLE_MEMORY_SIZE`. |
| Build | `-DMOD_EFFECT_BUS` (now in the V002 defaults), Tracker+/Mini only; `EFFECT_BUS` guards all code. DSP and layout are pure headers covered by `tests/host/test_effectDsp.cpp`. |

Implication of the mono send path: a send effect can add stereo (the rack now returns L and R separately for Mod FX) but
cannot see a stereo input. Reverbs will take the mono send and produce stereo, which is what the stock Reverb does.

## 2. Staged plan (stop for owner testing after each stage)
1. **Stage 1 - Slot rules + Mod FX (Chorus/Phaser/Flanger)**: hardware tested OK by the owner.
2. **Stage 2 - Reverb types (send only): Plate, Spring, Room, Hall, Gated**: hardware tested OK by the owner (section 4).
3. **Stage 3 - Frequency Shifter, Pitch Shifter, Ring Mod, Gate** (section 5; the owner combined the former Stages 3 and 4 and added Ring Mod and Gate).
4. Stage 4 - Availability review and integration (CPU worst case, all slot rules, docs).
Reverb memory and the pitch shifter buffer will be added to the same pool (`EFFECT_BUS_POOL_SIZE`).

## 3. Stage 1 record
**Implemented and compiled; not hardware tested.**

### Slot rules
- Send slots no longer offer **EQ** or **Dirt** (`typeAllowed`). A project that stored one in a send slot opens as Bypass there (`slotType`). Buses and Master still offer both, unchanged. Comp stays available on sends (not mentioned in the handoff).
- Reverb/Delay remain send-only (unchanged).

### Mod FX (`kMod`, shown as "Mod FX"; slots: any)
| Parameter | Range | Default | Notes |
|---|---|---|---|
| Type | Chorus / Phaser / Flanger | Chorus | list, like Dirt Mode |
| Rate | 0..100 | 40 | exponential, 0.02 Hz .. 50 Hz (default 0.42 Hz) |
| Depth | 0..100 | 50 | |
| Feedback | -100..+100 | 0 | bipolar; scaled to +-0.6 (chorus), +-0.9 (phaser), +-0.95 (flanger) |
| Mix | 0..100 | 50 | crossfade dry to wet |
| Width | 0..100 | 100 | right-channel LFO offset up to 90 degrees; 0 = identical channels |
All ranges, defaults and the scalings are my proposals.

DSP: Chorus = one interpolated delay tap per channel, centre 12 ms +-7 ms. Flanger = same structure, 0.8..8 ms with feedback into
the line. Phaser = six first-order all-passes, centre 400 Hz swept up to +-3 octaves, feedback from the last stage.
Parabolic-sine LFO. Depth, feedback and mix are slewed (about 11 ms) so edits do not click; rate changes keep LFO phase continuous.
Delay line values are clamped to +-4 and denormals flushed; the flanger wet level is reduced as feedback rises.

### Send behaviour
On a send the mono input is duplicated, processed as stereo, and returned left and right separately, so Width works there.

### Memory
128 KB (`EFFECT_BUS_POOL_SIZE`, `mtStructs.h`) is taken from the sample pool when the flag is on (16 KB per slot used: two 2048-float delay lines).
This reduces `SAMPLE_MEMORY_SIZE` by 128 KB (about 0.2 % of ~53.8 MB). DTC is unchanged.

### Files changed
`core/AudioEngine/EffectBus/effectDsp.h`, `effectBusLayout.h`, `EffectRack.cpp`; `core/source/mtStructs.h`;
`core/interface/masterParams/effectBusScreens.cpp` (list parameters generalised from Dirt Mode to any list parameter; no change to the redraw/cover fixes);
`tests/host/test_effectDsp.cpp`; this document.

### Build
`make clean && make plus` (the flag is in the V002 defaults). Run `make clean` first: the flag and `mtStructs.h` changed.

### Please test on the Tracker+
1. Master FX, Bus FX 1-3 and Send FX lists: "Mod FX" appears; EQ and Dirt are gone from the three sends but present on buses and Master.
2. Mod FX edit page: Type list switches Chorus/Phaser/Flanger; Rate sweep from very slow to very fast; Feedback at both extremes (listen for harshness or runaway level); Width 0 versus 100.
3. Mod FX on a send with a mono source: stereo image should appear.
4. CPU: Mod FX on all of Bus 1-3, Master and the sends while a busy pattern plays; watch for crackling.
5. Sample memory shown in the sample loader should drop by about 128 KB.
Known limits: no hardware CPU measurement exists yet (Phaser is the costliest: one `tanf` and `exp2f` per sample and channel); rate of the LFO is not tempo-synced.

## 4. Stage 2 record: send-only reverbs
**Implemented and compiled; not hardware tested.** Stock Reverb and Delay are untouched and still selectable.

### Slot rules
Plate, Spring, Room, Hall and Gated are available **only in Send 1-3** (`isSendOnly`, `typeAllowed`, `slotType`). A project that somehow stores one on a bus or Master opens as Bypass there. Unlike stock Reverb/Delay (one instance each), the new reverbs may sit in several sends at once; each send has its own state and memory.

### Parameters (my proposals)
| Parameter | Range | Default | Mapping |
|---|---|---|---|
| Size (Spring: Length) | 0..100 | 50 | scales the delay lengths (Plate 0.5..1.0 of Dattorro's tank, Room 0.6..2.4, Hall 0.5..1.5, Spring 0.6..1.4); smoothed, a change while sounding glides |
| Decay | 0..100 | 50 | RT60: Room 0.2-4 s, Hall 0.6-12 s, Plate 0.3-10 s, Spring 0.4-6 s |
| Hold (Gated only, replaces Decay) | 0..100 | 40 | gate hold 20-400 ms |
| Damping | 0..100 | 40 | one-pole low-pass in the loop |
| Pre-delay | 0..100 ms | 0 | |
| Width | 0..100 | 100 | 0 = mono |
There is no Mix: a send is wet only, the send amounts and the Send FX volume set the level.

### Algorithms
- **Plate**: Dattorro plate (input diffusion, two cross-coupled modulated tanks, 1 Hz modulation), scaled from 29.76 kHz to 44.1 kHz. Output taps differ slightly from the paper (one tap moved because its line was too short at this scale).
- **Room / Hall**: feedback delay network with a Householder matrix, 4 lines (Room) or 8 lines (Hall, with slow modulation), input allpass diffusion, per-line low-pass damping, per-line gain from RT60.
- **Gated**: the Room network with a fixed 1.8 s decay, cut by an input-triggered gate (hold, then about 11 ms fade).
- **Spring**: two loops (one per channel, different lengths), each with 36 first-order allpasses (dispersion, the "drip"), low-pass and DC blocker.

### Routing and stereo
The send input is mono, so the rack hands the reverb the mono mix and gets left and right back (the same path Mod FX uses). All stereo width is created inside the reverb. Effect state is per slot and cleared when the slot's type changes; the tail keeps running until it decays (the slot sleeps once input and output are silent).

### Memory and CPU
Each send slot has 160 KB of effect memory (`kRevMemFloats`); buses and Master keep 16 KB. `EFFECT_BUS_POOL_SIZE` is now 640 KB (544 KB used), taken from the sample pool, so sample memory is 640 KB smaller than stock in total (the Stage 1 figure was 128 KB). Host timing (x86, relative only): Spring 13 us/block, Hall 13, Plate 9, Room 5, Gated 5, Mod FX 7. Cortex-M7 cost is not measured; expect roughly an order of magnitude more, so three Springs or Halls at once may be noticeable.

### Files changed
`core/AudioEngine/EffectBus/reverbDsp.h` (new), `effectDsp.h`, `effectBusLayout.h`, `EffectRack.cpp`; `core/source/mtStructs.h`; `core/interface/masterParams/masterParams.h` (type list capacity 8 to 12 lines, needed for the longer send list); `tests/host/test_effectDsp.cpp`; this document.

### Verification
Host tests (872 checks, all pass): every type at the extreme of every parameter stays finite, bounded and inside its memory share (canary check); silence in gives silence out; Width 0 is mono; longer Decay leaves more tail; Gated hold shortens the tail; send-only slot rules. The canary test found and I fixed a real bug (a delay read could land one sample past the end of its line). Compiled for Tracker+ and Mini with the flag on and Tracker+ with it off. Not tested: how any of it sounds, level matching between types, CPU on hardware.

### Please test
1. Send FX page: the type list now has Reverb, Delay, Mod FX, Plate, Spring, Room, Hall, Gated; none of the new reverbs are offered on Bus FX or Master FX.
2. Edit page for each reverb: all five parameters respond; Size and Decay sweeps without clicks or runaway.
3. Level: compare each reverb with stock Reverb at the same send level. Tell me if any is much louder or quieter and I will add per-type gain.
4. Spring should sound like a dripping spring tank, Gated should cut off abruptly after the hold time, Plate should be smooth and dense.
5. Two or three reverbs at once while playing a busy pattern: listen for crackles.
6. Switching a send between reverbs while sound is playing.

## 5. Stage 3 record: Frequency Shifter, Pitch Shifter, Ring Mod, Gate
**Implemented, host tested and compiled; not hardware tested.** Types are appended to the type enum (values 12-15), so existing projects are unaffected. All four are allowed in Send 1-3, Bus FX 1-3 and Master FX (they are not send-only). Because they are allowed on a send, they cannot see a stereo input there; on buses and Master they process stereo.

### Parameters (my proposals)
| Effect | Parameter | Range (default) | Mapping |
|---|---|---|---|
| FreqShift | Shift | -100..100 (30) | 0 = off, otherwise 0.5 Hz to 1 kHz, exponential, sign = direction |
| | Feedback | 0..90 (0) | shifted signal back to the input (barber-pole sweeps) |
| | Spread | 0..100 (0) | right channel gets the opposite shift for stereo width |
| | Mix | 0..100 (50) | |
| PitchShift | Pitch | -24..24 (12) | semitones |
| | Fine | -50..50 (0) | cents |
| | Grain | 0..100 (50) | window 20 to 80 ms (longer = smoother, more latency) |
| | Mix | 0..100 (100) | |
| Ring Mod | Freq | 0..100 (50) | carrier 5 Hz to 5 kHz, exponential |
| | Wave | Sine / Triangle / Square | list; square is band-limited (polyBLEP) |
| | Mix | 0..100 (100) | |
| | Width | 0..100 (0) | phase offset of the right carrier |
| Gate | Threshold | -60..0 dB (-40) | |
| | Attack | 0..100 (20) | 0.1 to 50 ms |
| | Hold | 0..100 (40) | 1 to 500 ms |
| | Release | 0..100 (40) | 5 to 2000 ms |
| | Range | 0..80 dB (60) | attenuation when closed; 0 = no gating |

### Algorithms
- **Frequency shifter**: 8-pole all-pass Hilbert pair (Niemitalo coefficients) gives a quadrature signal; a rotating phasor shifts every partial by a fixed number of Hz (harmonic relationships are not kept, unlike a pitch shifter). Latency is about 1 sample plus the phase of the all-pass network.
- **Pitch shifter**: two read taps in a delay line, a half window apart, crossfaded with a sine window so the taps swap when each is at its window edge. Latency about half the grain. Simple and cheap; expect some warble on sustained tones and artefacts on drums, as with any delay-line shifter.
- **Ring mod**: input times carrier.
- **Gate**: peak envelope with hysteresis (closes at 70% of the threshold), hold, and slewed attack/release gain with a floor set by Range. On buses/Master the two channels are linked.

### Memory and CPU
Slots on buses and Master now have 32 KB of effect memory each (`kPitchMemFloats`, used by the pitch shifter and Mod FX); sends keep 160 KB. Pool used: 3 x 160 KB + 4 x 32 KB = 608 KB of the 640 KB `EFFECT_BUS_POOL_SIZE`; the sample pool size did not change. A compile-time `static_assert` guards the total. Host timings and Cortex-M7 cost are listed in the handoff message, not claimed here as hardware figures.

### Files changed
`core/AudioEngine/EffectBus/shiftDsp.h` (new), `effectDsp.h`, `EffectRack.cpp`; `tests/host/test_effectDsp.cpp`; this document.

### Verification
- Source review: done.
- Host tests (all pass): a 1 kHz sine shifted by +/-N Hz appears at 1000 +/- N Hz with the opposite sideband suppressed (this test caught a reversed sign, now fixed); the pitch shifter gives 2 kHz at +12 and 500 Hz at -12 from a 1 kHz sine, unity at 0 and no change at Mix 0; the ring modulator gives sidebands at f +/- carrier with the original suppressed; the gate passes loud input unchanged and attenuates quiet input by Range (Range 0 is transparent); every effect stays finite and bounded at parameter extremes and inside its memory share.
- Compilation: Tracker+ with the flag on; see the handoff message for the flag-off and Mini results.
- Hardware: **not tested.** How they sound, CPU load and level are unknown.

### Please test
1. Add FreqShift, PitchShift, Ring Mod and Gate on a Bus and on a Send; check each parameter responds without clicks.
2. FreqShift: small shifts (a few Hz) should give phasing/beating; Feedback gives rising/falling spirals; confirm positive Shift raises pitch.
3. PitchShift: +12 and -12 on a sustained tone and on a drum loop; try Grain at both ends.
4. Ring Mod: bell-like tones on a melodic sample; try each wave.
5. Gate on a bus with a sustained sound plus a quiet noisy tail; check Hold and Release.
6. Several of these at once during a busy pattern, listening for crackles; and switching types while sound plays.

### Known limitations
Pitch shifter quality is that of a two-tap delay-line shifter (not granular or phase-vocoder). Pitch shifter and Frequency shifter on a send see a mono input. Slots sleep when output is silent, so a long feedback tail is not guaranteed to continue.

## 6. Stage 4 record: optimisation pass
**Implemented, host tested, compiled and instruction-counted in an emulator; not hardware tested.** The aim was to make the existing effects cheaper without changing how they sound.

### How it was measured (and what that does and does not tell you)
The effect code was compiled with the firmware's own flags (`-O2 -ffreestanding -fno-builtin -mcpu=cortex-m7 -mfpu=fpv5-sp-d16`) and run on an emulated Cortex-M7 (QEMU, instruction counting). The figures are **instructions per 128-sample block**. They are repeatable and show relative savings reliably, but they are not cycle counts: they ignore cache misses, SDRAM latency and divide/sqrt stalls. At 528 MHz one block is about 1.53 M cycles, so "% of core" below assumes about one instruction per cycle and is an estimate only. Real CPU load on the device is unmeasured.

| Effect | Before | After | Saved | ~% of core before -> after |
|---|---|---|---|---|
| Plate | 180,600 | 83,300 | 54% | 11.8 -> 5.4 |
| Hall | 185,200 | 98,300 | 47% | 12.1 -> 6.4 |
| Spring | 112,100 | 68,800 | 39% | 7.3 -> 4.5 |
| Room | 94,200 | 52,800 | 44% | 6.2 -> 3.4 |
| Gated | 99,300 | 57,000 | 43% | 6.5 -> 3.7 |
| Mod: Phaser | 119,400 | 44,400 | 63% | 7.8 -> 2.9 |
| Mod: Chorus / Flanger | 34,100 / 34,900 | 28,000 / 28,800 | 18% | 2.2 -> 1.8 |
| Freq Shifter (stereo) | 66,800 | 29,200 | 56% | 4.4 -> 1.9 |
| Freq Shifter (send, Spread 0) | 66,800 | 14,600 | 78% | 4.4 -> 1.0 |
| Ring Mod (stereo / send, Width 0) | 11,600 | 5,700 / 4,400 | 51% / 62% | |
| Pitch Shifter | 23,800 | 22,100 | 7% | |
| Comp, Dirt, Gate | 13,000 / 14,000 / 6,100 | 11,300 / 11,100 / 5,000 | 13-21% | |
| EQ | 9,400 | 9,100 | 3% | |

### What changed
1. **`fabsf` / `sqrtf` were real function calls.** The firmware builds with `-ffreestanding -fno-builtin`, which turns them into library calls instead of one FPU instruction. All effect code now uses `fxAbs`/`fxSqrt` (`__builtin_` versions). Output is bit-identical. This alone was 10-27% on every effect.
2. **Fixed delay taps are worked out once per block** (`Tap`, `makeTap`, `tapRead`) instead of clamping, splitting and wrapping a float position for every read. Applies to Plate, Spring, Room, Hall, Gated.
3. **Room/Hall/Gated line lengths are ramped.** The length glide and the Hall's modulation are evaluated once per 16 samples and interpolated linearly in between, instead of a sine and a smoothing step per line per sample. A Room that has finished gliding uses fixed taps.
4. **Reverb loop gains are cached.** `loopGain` (a `powf` per line) is only recomputed when Size or Decay changes.
5. **Phaser coefficient at control rate.** The allpass coefficient (a `tanf` and an `exp2f` per channel per sample) is now computed every 8 samples and interpolated.
6. **Frequency Shifter:** per-sample denormal tests removed from the Hilbert filter (states are flushed once per block), the chain is unrolled, and a send with Spread 0 now processes one channel instead of two (the result is identical). Switching Spread from 0 to non-zero starts the right side from the left's state, so there is no click.
7. **Ring Mod** shares one carrier between the channels when Width is 0, and a send with Width 0 processes one channel.
8. **Constant-gain mixing** in the rack skips the per-sample gain ramp when the gain has not changed.
9. **Effect code runs from fast code RAM** (`.audio_ram_functions`, the section `update()` already uses) so it is not refetched from flash after other audio code evicts it from the instruction cache (`FXBUS_FAST`). This costs about 14.5 KB of ITC (now 65% full on Tracker+). The benefit of this change is **not measured** (the emulator has no flash cache model).

### Does it still sound the same?
Compared against the Stage 3 code on a noise+tone stimulus with every parameter at default, minimum, maximum and random values, plus a parameter jump mid-stream (host test and an offline comparison):

| Effect | Difference from before |
|---|---|
| Comp, EQ, Dirt, Freq Shift, Pitch Shift, Ring Mod, Gate | identical (bit-exact) |
| Plate, Spring | below -100 dB |
| Room, Gated, Hall | about -79 to -86 dB (inaudible) |
| Phaser | below -100 dB at normal rates; about -44 dB only with Rate at maximum (50 Hz) and full Depth |

The default-setting output energy of the reverbs, phaser and frequency shifter is also recorded in the host test as a regression check. The address-sanitiser/UB-sanitiser run of the whole host test is clean.

### Verification
- Host tests: 29,498 checks, 0 failures. Sanitiser run clean.
- Compilation: Tracker+ with the flag on and off, and Mini with the flag on, all build. DTC is unchanged by this pass (352 KB region: 98.15% on, flag-on Mini 97.69%).
- Emulated instruction counts: as above.
- Hardware: **not tested.**

### Findings that were not changed
- **Hall modulation phase bug (present since Stage 2) - fixed in Stage 5 (section 7).** The phase passed to `lfoSine` is `lfo + k/8` and is never wrapped, so for most of each LFO cycle lines 2-7 are modulated by up to about 245 samples instead of the intended 2.5. The Hall you hardware-tested sounds that way, so the optimised code reproduces it exactly. Wrapping the phase is a one-line change; it would make the Hall's modulation much subtler (a sound change that needs your approval).
- **DTC use of the effect bus: +4.9 KB** (flag on vs off). 2,080 B is the 8 extra audio blocks from `AudioMemory(88)` (it was 80); 2,160 B is the larger audio engine object; about 500 B is the master params. Going back to `AudioMemory(80)` would return 2 KB, but needs a measurement of peak block use on hardware first.
- Delay-line RAM: a reverb needs 148 KB (Plate), 107 KB (Hall) or about 40 KB (Spring, Room, Gated) but every send slot is allocated 160 KB. The pool is 608 of 640 KB reserved.

### Options that were not applied (need your decision)
- Store reverb delay lines as 16-bit instead of 32-bit float: halves the effect RAM (about 250 KB saved) at a small CPU cost and a -96 dB noise floor in the reverb tails.
- Share one reverb memory pool between the sends instead of 160 KB each (saves RAM only if you accept a limit on how many Plates/Halls can be active).
- Spring with fewer dispersion stages (24 instead of 36): about 20% cheaper, but changes the character and needs retuning by ear.
- Compiler flags (`-O3`, `-ffast-math`) measured mixed (some effects slightly better, Plate worse) and would affect the whole firmware, so they were not changed.
- Meter decimation and other rack-level trims are worth under 1% of the core.

### Please test
Everything should sound as it did in Stage 3. Mainly listen for differences on: Hall (all settings), Room and Gated while turning Size, Plate, Spring, Phaser at high Rate, Freq Shifter on a send then raising Spread, Ring Mod Width up from 0. Check for crackles with several reverbs and shifters active together; CPU headroom should be noticeably better than in Stage 3.

## 7. Stage 5 record: further optimisation, Hall fix, memory reduction
**Implemented, host tested, compiled and instruction-counted; not hardware tested.** You approved sound changes where the effects still perform well in their category, so this pass includes deliberate (small) sound changes, listed below.

### Changes
1. **Hall modulation bug fixed.** The LFO phase for each delay line is now wrapped, so every line is modulated by the intended +/-2.5 samples (it was up to +/-245). **Expect the Hall to sound less wobbly/detuned than the Stage 2 version**; a host test checks the range.
2. **Reverb delay lines are stored as 16-bit integers** (full scale +/-2.0, about -90 dB resolution, saturating) instead of 32-bit floats. The reverbs need half the memory, and the lines cannot hold denormals, so the per-sample denormal test is gone (the filter states are flushed once per block). Plate needs 74 KB, Hall 54 KB, Spring/Room/Gated 19-20 KB, so each send slot is now 78 KB instead of 160 KB. On the Cortex-M the float->int16 conversion is three instructions (`vcvtr` + `ssat`).
3. **Effect memory pool 640 KB -> 364 KB** (`EFFECT_BUS_POOL_SIZE`; used 362 KB). **276 KB is returned to the sample pool.**
4. **Spring dispersion chain 36 -> 24 allpass stages**, coefficient 0.62 -> 0.72 so the low-frequency delay of the chain stays about the same (about 145 samples). The "drip" chirp is a little lower in frequency range; this is a sound change to check by ear. It saves about 20% of the Spring cost.
5. **Mod FX (chorus/flanger/phaser):** depth/feedback/mix smoothing runs every 8 samples instead of every sample (same time constant).

### Instruction counts (per 128-sample block, emulated Cortex-M7; relative figures, not cycles)
| Effect | Stage 3 | Stage 4 | Stage 5 |
|---|---|---|---|
| Plate | 180,600 | 83,300 | 87,600 |
| Hall | 185,200 | 98,300 | 102,800 |
| Spring | 112,100 | 68,800 | 53,700 |
| Room | 94,200 | 52,800 | 56,100 |
| Gated | 99,300 | 57,000 | 60,300 |
| Phaser | 119,400 | 44,400 | 42,200 |
| Chorus / Flanger | 34,100 / 34,900 | 28,000 / 28,800 | 23,400 / 24,200 |
| Freq Shifter (stereo / mono) | 66,800 | 29,200 | 28,400 / 14,200 |
| Pitch Shifter | 23,800 | 22,100 | 21,900 |
| Gate | 6,100 | 5,000 | 4,800 |

The 16-bit storage costs the Plate, Room, Hall and Gated about 4-6% more than Stage 4 (before the hardware-specific conversion trick it was 17-20%); the reverbs are still 44-51% cheaper than in Stage 3.

### Verification
- Host tests: 29,500 checks, 0 failures; address/UB sanitiser clean. New test: Hall modulation stays within +/-2.6 samples of target over a full LFO cycle.
- Sound change measured against Stage 3 (all parameter sets): Plate -77 dB, Room -81 dB, Gated -80 dB (16-bit rounding only); Hall -75 dB in the short test, which does not reach the part of the LFO cycle where the bug acted; Spring differs on purpose (fewer stages); Mod -46 dB worst case with Rate and Depth at maximum.
- The ARM rounding/saturation path (`vcvtr`/`ssat`) was checked against the portable formula in the emulator over 11,429 values: identical except 17 values that differ by one step (the portable formula loses precision near full scale).
- Compilation: Tracker+ flag on and off, and Mini flag on. Tracker+ flag on: DTC 353,772 B (98.15%, unchanged), ITC 65.4%.
- Hardware: **not tested.**

### Left as is
- `AudioMemory(88)` (2 KB of DTC): reducing it needs the peak block use measured on hardware.
- Compiler flags: global effect on the whole firmware, results were mixed.
- A shared reverb pool is no longer worth it: three Plates now fit in 222 KB.

### Please test
Hall (is the character acceptable: smoother, less pitchy), Spring (drip character, decay), 16-bit reverb tails (listen to long Plate/Hall tails at low level for graininess or hiss; saturation on loud input), Phaser/Chorus/Flanger parameter sweeps, and that the sample memory shown by the firmware has grown by about 276 KB.


## 8. Stage 6 record: review and optimisation of the expanded send/bus routing

Status: **implemented, compiled, host-tested. Not hardware tested.**

Scope: review of the routing work added to V002 by another contributor (commit 94835c4: `SendRouting`, `SendReturns`, `BusRouting`, stereo stock Delay/Reverb returns, `postMasterMixer`). Routing topologies and audible behaviour are meant to be unchanged; only the amount of work done per block changes.

### Findings (source review)
1. Mono sends were always processed through two buffers (two loads, a copy after processing).
2. Bus-to-send taps used four ramped adds per tap.
3. Stock Delay/Reverb sends had lost the original zero-copy pass-through (float conversion, two stores and two block allocations every block).
4. Series routes (1>2>3 etc.) forced the downstream send to stereo even for a mono source.
5. Meters and `settled` scans processed a duplicate channel for mono signals.
6. `AudioEffectShortDelay::update` scanned up to 128 samples to test for identical L/R inputs even when both inputs were the same block.

### Changes
- `EffectRack.cpp`: `addRampedSum` helper (one pass, constant-gain fast path); send buffers carry a `sendHasRight` flag and stay mono until a genuinely stereo source arrives (then promoted by copying channel 0); `transmitStereo` sends one block to both outputs for mono; stock Delay/Reverb plain-input sends pass the input block straight through; meters/`settled` get `nullptr` for the right channel when mono.
- `effect_shortDelay.cpp`: identical-input scan skipped when both inputs are the same block.
- Preserved: ascending send order, stereo tail state across blocks (`sendStereoActive`), transparent bypassed sends in series routes, stock returns re-entering the rack only for intermediate routes.

### Verification actually performed
- Host tests: 29,549 checks, 0 failures.
- Builds succeeded: Tracker+ with `MOD_EFFECT_BUS` on (DTC 356,048 B, 98.78%; ITC 88,024 B), Tracker+ off (DTC 348,864 B), Mini on (DTC 354,392 B).
- NOT done: the new send-path logic has no dedicated host test (it lives in the engine, not the DSP headers); no instruction counts measured for the routing code; no hardware test.

### Please test on hardware
Every Send/Bus routing option and Pre/Post-master return choice with mono and stereo sources (including a mono source into a stereo effect later in a series chain); stock Delay and Reverb sends (levels, tails, ping-pong width); bypassing a middle send in a series route; and meters.

### Notes
DTC is higher than Stage 5 mainly because the routing change raised `AudioMemory` to 96 (about 2 KB per 8 blocks' worth of buffers); lowering it needs peak-usage data from hardware.

## 9. Effect improvement handoff: audit, decisions and Stage 7 (EQ and Compressor Knee)

### 9.1 Audit findings (verified by reading V002 source)
- Persisted layout (`effectBusLayout.h`): `kMaxParams` is 6 and the Compressor already used all 6, so Knee could not be a 7th parameter in the original block without shifting every later field. Knee is stored in a new appended block (`kOffExtraParams`, `kExtraParams` = 2 per slot, 14 bytes at the end of the layout).
- The owner byte records which effect the stored parameters belong to. EQ now has a different layout, so EQ uses a distinct owner tag (`ownerTag`, type | 0x40) and old EQ settings read as defaults (flat).
- Compressor is currently *allowed* in Send slots (only EQ and Dirt are excluded); this is corrected in a later stage, see 9.3.
- The flag-off Tracker+ build is broken on current V002 by `masterParams.h:382` (`levelBarColors[11][5]` with 13 initialisers, from the Global Mixer meter commits). Not touched here; it is independent of this work and the flag-on and Mini builds are unaffected.

### 9.2 Stage 7: implemented (compiled, host tested, NOT hardware tested)
- **EQ**: Low / Mid / High gains only, range Kill (-40) .. +6 dB, no frequency controls. Fixed crossovers 250 Hz and 2.5 kHz. Linkwitz-Riley 4th order: Low = LP1, rest = AP1 - LP1, Mid = LP2(rest), High = AP2(rest) - Mid, and the Low band is run through AP2 so the bands stay in phase. At unity the sum is a flat all-pass; a killed band is removed at 24 dB per octave. Gains ramp across each block. 7 biquads per channel (the old EQ used 2). No extra RAM beyond about 100 bytes of filter state per slot.
- **Compressor Knee**: 7th parameter, 0 .. 24 dB, default 6 dB. The default uses the same arithmetic as the former fixed knee. Hard knee (0) starts reducing exactly at the threshold. No extra per-sample cost.
- Host tests: 29,586 checks, 0 failures, ASan/UBSan clean. They cover flat response, kill depth per band, boosts, mono/stereo finite output, gain ramping, knee behaviour, the appended parameter storage and the old EQ reading as defaults.
- Builds: Tracker+ flag-on and Mini compile (Tracker+ DTC 356,220 B, 98.83%). Instruction cost of the new EQ was not measured.

### 9.3 Still to do from the handoff
Dirt Tone (per-mode character, Crush/Rate merge with |Tone| driving rate reduction), Chorus feedback, modulation review, PitchShift investigation, new Delay (must prove it is distinct from stock Delay), removing Compressor from Send selection (selection hidden, a stored Compressor keeps working), effect list grouping.

### Please test on hardware
EQ on a bus: all three kills on full-range music, sweeping gains (any zipper), flat setting transparency, boost headroom; Compressor with Knee at 0, 6 (should sound as before) and 24.

## 10. Stage 8: Dirt Tone and Crush/Rate merge

Status: **implemented, compiled (Tracker+ and Mini, Effect Bus on), host tested. Not hardware tested.** The Effect-Bus-off build was not run (instruction: no builds for the preceding `levelBarColors` fix).

- **Bias is now Tone** (same parameter slot, range -50..+50, default 0). Each mode has its own Tone voice:
  - Soft: tilt before the shaper, dark/round (-) to bright/edgy (+). One-pole pivot at 800 Hz.
  - Hard: bass before the clipper, fat (-) to tight (+). Pivot 300 Hz.
  - Saturate: (+) sag, loud input pulls the drive down; (-) starve, a dead zone around zero for gritty crossover distortion.
  - Asym: the former bias, DC removed (as before).
  - Fold: symmetry offset, now with DC removal.
  - Crush: sample-rate reduction from |Tone| (1..32 samples, exponential), so either direction works. Tone 0 is exactly the former Crush. Drive still sets bit depth.
- **Rate mode removed** (modes are now Soft, Hard, Saturate, Asym, Fold, Crush). Dirt settings from earlier builds read as defaults (the owner tag for Dirt changed), per the instruction that legacy test projects need not be preserved.
- Cost: Soft/Hard add one one-pole filter per sample when Tone is not 0; Saturate adds an envelope follower and one divide per sample when Tone is not 0; Crush replaces two modes with one loop of similar cost. No extra RAM except about 16 bytes of state per slot. Tone 0 leaves Soft, Hard, Saturate, Asym and Crush behaving as before (Fold now also removes DC; this only matters with Tone not 0).
- Tests: 29,755 checks, 0 failures, ASan/UBSan clean. They check finiteness at the extremes for every mode/tone/drive, the direction of each Tone effect, DC removal, and Crush rate reduction in both directions.

Please test on hardware: each mode's Tone sweep on drums, bass and synth (is each voice distinct and musical), Level consistency between modes, Crush with Tone both sides of centre.

## 11. Stage 9: Chorus feedback and modulation review

Status: **implemented (Chorus feedback only), compiled (Tracker+ and Mini, Effect Bus on), host tested. Not hardware tested.**

### Change
- Chorus internal feedback scale 0.60 -> 0.90 (UI range unchanged, +-100%). Phaser (0.9) and Flanger (0.95) scales and compensation are untouched.
- Evaluation of the *existing* wet compensation (`1 - 0.6*|fb|`) at the new scale, measured in the host harness with a swept static tone and with noise: at 100% feedback the resonant peaks reached **+12.8 dB** (before: +4.1 dB), too big a level jump. Chorus therefore now uses `1 - 0.70*|fb|`: peaks +2.5 dB, noise level -6.8 dB (before: +4.1 / -4.25 dB). Chosen as the best compromise between a loud peak and a quiet wet signal; it can be retuned by ear.
- The feedback term in Chorus passes through a saturating limiter (`x / (1 + 0.25|x|)`), identical for small signals, so a loud resonance cannot hit the hard +-4 clamp of the delay line. Phaser and Flanger keep the hard clamp only.
- Cost: one divide per sample per channel in Chorus mode only; no extra RAM.
- Tests (29,772 checks, 0 failures, sanitizers clean): full-scale tones at +-100% feedback stay finite and under 2.2x the input; a chorus impulse still rings after 0.3 s (confirms 0.9, 0.6 would have decayed).

### Modulation review: what was looked at, and not changed
Not changed because the benefit does not justify the cost or the risk of changing sound that was approved on hardware:
- Linear interpolation in the delay read dulls highs and adds a little aliasing at deep, fast modulation. 4-point Hermite would cost two more reads and about 8 flops per sample per channel for a subtle gain. Recommended only if the highs sound dull.
- Chorus is a single modulated voice per channel; a true multi-voice chorus would multiply the cost (2 to 3 times) for a wider sound. The existing Width control already offsets the right channel LFO by up to a quarter cycle.
- Phaser: six allpass stages already use a control-rate coefficient (Stage 4). Extra stages or an exponential feedback path would be a sound change, not a fix.
- Flanger: delay floor 0.8 ms, feedback scale 0.95. No defect found.
- Delay memory is a 46 ms line per channel (16 KB per slot), sufficient for all three types.

### Please test on hardware
Chorus at feedback +-25/50/75/100% with Rate and Depth sweeps (level jumps, resonance, ringing), then check Flanger and Phaser still sound as before.

## 12. Stage 10: PitchShift investigation and replacement

Status: **implemented, compiled (Tracker+ and Mini, Effect Bus on), host tested, instruction count measured in the emulator. Not hardware tested.**

### Investigation
- Why the old one sounded poor: two delay-line taps 180 degrees apart, crossfaded with raised-cosine windows, no alignment. Each time a tap restarts it lands on an unrelated point of the waveform, so the two taps are out of phase during the crossfade. Periodic material combs and the level warbles at (ratio - 1) / window Hz.
- Alternatives considered: phase vocoder / FFT (too much RAM, latency and CPU for a send/bus effect on this hardware); granular with random jitter (hides the warble but sounds rough); plain longer grains (less warble, more smear); waveform-similarity overlap-add (WSOLA/SOLA) added to the existing two-tap structure (chosen: same memory, modest CPU, large gain on pitched material). Feedback was not added: it would not address the quality problem.
- Prototype first (offline, a harmonic tone shifted by +7, -5 and +12 semitones): output spectrum energy on the expected harmonics went from about 0-10% to the maximum for the metric used, and level modulation dropped substantially.

### Implementation
- Whenever a tap restarts (its window is zero) it is moved, within +-256 samples (+-5.8 ms), to the position where the next 96 samples (fewer at large up-shifts) best match what the other tap is playing, using normalised cross-correlation (coarse search in steps of 4, then a fine search of +-3). Stereo uses the sum of both channels so both channels keep the same alignment.
- The minimum delay is now 454 samples (10.3 ms) so the search and its look-ahead stay behind the write head. Grain range is 20..60 ms (was 20..80) so the unchanged 4096-sample line still holds everything. Parameter IDs and ranges are unchanged; only the Grain mapping changed.
- RAM: unchanged (the same line). CPU: 35,840 instructions per 128-sample block at +12 semitones in the emulator (was 21,900 at Stage 5); the search runs only when a tap restarts, so the cost peaks at large shifts. For reference Plate is 87,600 and Hall 102,800.
- Verified: host test measuring the level of a shifted harmonic tone over about 23 ms: 0.2 to 0.4 dB of modulation at +7, -5 and +12 (the old algorithm measured 1.5 to 2.9 dB with the same test). Host tests: 29,775 checks, 0 failures, sanitizers clean.

### Recommendation
Keep PitchShift (no removal needed, no ID changes). Limitations that remain: chords, noise and drums are only loosely aligned, so they still smear; the upward shift of single notes and bass lines should now be much steadier. If it still does not satisfy on hardware, removing it from the picker (keeping its ID alive) remains an option.

### Please test on hardware
Single notes, bass and vocals up and down by 3, 7 and 12 semitones, at several Grain settings; then chords and drums; watch for clicks at the restart points and for added latency.

## 13. Stage 11: Send FX Compressor availability and effect grouping

Status: **implemented, compiled (Tracker+ and Mini, Effect Bus on), host tested. Not hardware tested.**

- **Compressor in Send FX**: `typeAllowed()` no longer offers Comp in send slots (the only selection paths are the list, wheel stepping and button cycling, all of which go through `typeAllowed`/`stepType`/`cycleType`). `slotType()` is unchanged, so a Compressor stored in a send by an earlier build still loads and runs; it stays shown in that slot's list until another type is chosen. Comp remains available on buses and Master. Send list sizes are now 11 / 12 / 12 (was 12 / 13 / 13).
- **Grouping**: effects are now listed and stepped in `kDisplayOrder`: Bypass | Comp, Gate | EQ, Dirt | Mod FX, Ring Mod | FreqShift, PitchShift | Delay | Reverb, Plate, Spring, Room, Hall, Gated. This is a display order only; stored type IDs are untouched (no renumbering). Group headings were not added: the list shows one line per effect, and I did not want to add non-selectable rows to a list whose selection is an index into the allowed effects. The order itself keeps each group together; headings can follow if wanted after seeing it on the device.
- Files: `effectBusLayout.h`, `effectBusScreens.cpp` (list filling), `tests/host/test_effectDsp.cpp`.
- Tests: 29,801 checks, 0 failures, sanitizers clean (compressor hidden in sends, still allowed on buses/Master, stored Comp in a send still stepped away from correctly, display order complete and grouped).

Please test on hardware: the effect lists on a Send, a Bus and Master (order, selection, a wheel sweep through the whole list); open a project saved with a Compressor in a send.

## 14. Stage 12: Tape Echo (the additional Delay)

Status: **implemented, compiled (Tracker+ and Mini, Effect Bus on), host tested, instruction count measured in the emulator. Not hardware tested.**

### Design decision: why not a plain second delay
A clean or lightly filtered stereo delay would duplicate the stock Delay. Tape Echo differs in character: the delay time glides when changed (a pitch slide, not a click), wow and flutter modulate it, and every repeat passes through a saturator and a low-pass plus a 90 Hz low cut so repeats get rounder and darker; Width makes it a ping-pong. The stock Delay stays the clean digital one.

### Implementation
- New effect type `kTape` (appended after `kGate`, so no stored type value changes), name "Tape Echo", file `tapeDsp.h`. Send slots only (`isSendOnly`): not offered on buses or Master. Several sends may hold one. Listed after Delay in the Delay group.
- Controls (6): Time (40-400 ms, exponential, default 126 ms), Feedback (0-95% internally, default 40), Tone (loop low-pass 625 Hz .. 10 kHz, default 2.5 kHz), Wow (wow of up to +-3 ms plus flutter up to +-0.3 ms, default 20), Width (0 = two parallel echoes, 100 = ping-pong, default 60), Drive (saturation in the loop, default 25). The send level controls the wet amount (like the reverbs), so there is no Mix control.
- Memory: the send slot's existing 78 KB effect block, used as two 16-bit lines of 19,968 samples (453 ms); no new RAM. State is a few dozen bytes per slot.
- CPU: 25,200 instructions per 128-sample block in the emulator (Room 56,000, Plate 87,600). It is not offered on buses (a bus slot's memory block is about 186 ms, so a long echo does not fit there without growing RAM).
- Stability: loop gain is limited to 0.95 and the saturator is a rational soft clip, so the loop stays bounded; the host test runs full feedback/drive/wow for 20 s in both width modes.
- Tests (29,823 checks, 0 failures, sanitizers clean): the first echo arrives at the set time (+-40 samples), ping-pong puts the second echo on the other channel, later repeats have proportionally less top end, and full-feedback stability. Tracker+ DTC 356,228 B (98.83%).

### Please test on hardware
Tape Echo in a send with drums, a synth and vocals: Time sweeps (should slide, no clicks), feedback to maximum (should build and saturate, not run away), Width from 0 to 100, Wow, and compare against the stock Delay for character.

## 15. Stage 13: EQ crossover frequencies and Input Gain

Status: **implemented, compiled (Tracker+ and Mini, Effect Bus on), EQ host tested. Input Gain has no host test (it is engine and UI code) and neither is hardware tested.**

### EQ frequency controls (requested after Stage 7)
- Two parameters were appended to the EQ: Low Freq (80 Hz .. 800 Hz, default 253 Hz) and High Freq (1 kHz .. 8 kHz, default 2.5 kHz). The three gain parameters keep their positions and the defaults reproduce the Stage 7 crossovers, so EQ settings saved with Stage 7 load unchanged. The two ranges cannot overlap (800 Hz below 1 kHz), so the bands cannot cross.
- Host tests (29,867 checks, 0 failures, sanitizers clean): flat at unity for every Low/High frequency pair across the ranges, the crossovers actually move (a high kill at 8 kHz leaves 4 kHz alone and removes 15 kHz; a low kill with the crossover at 800 Hz removes 400 Hz, which the default crossover leaves).
- Cost: none beyond four coefficient calculations when a parameter changes.

### Input Gain (Effect Bus Input screen)
- New **Gain** control in the sixth column of the Input screen: -24 .. +24 dB in 1 dB steps, default 0, shown as a bar and a dB value; the default action (reset to default) sets it to 0 dB. It is a project setting stored in one appended byte (`kOffInputGain`, 0 = 0 dB), so existing projects load at 0 dB.
- Where it acts: a digital amplifier per channel (`AudioAmplifier`) placed first in the live input path, after the stereo-to-mono selection and before the input meter and the gate. Everything fed from the live input (dry path to Master or a Bus, Send 1, the stock Reverb and Delay sends) sees the adjusted signal, as does the input level meter. The sample recorder and USB recording are not affected (the recorder keeps its own gain settings).
- It is digital gain, so it cannot improve a noisy source and boosting into a hot analogue signal cannot undo clipping at the converter. The mic preamp gain (analogue) is unchanged and still set in the recorder.
- Cost: two amplifier objects in the audio graph (a few hundred cycles per block) and one byte of project data. Tracker+ DTC 356,296 B (98.85%).
- Unverified until tested on a device: the gain being audible at the line input and mic inputs, no clicks when it is turned, and the meter reading.

## 16. Input Gain routing correction

Status: **implemented, compiled (Tracker+ with the Effect Bus on and off, Mini on), not hardware tested.**

Defect: Stage 13 inserted the Input Gain amplifier only in front of the meter and the gate, so only the gated paths (Delay/Reverb pre-mixers and Send 1) heard it.

Signal trace after the fix (`AudioInput`, `audioEngine::connectInputToMixer`, `connectInputToOutput`):
- i2s stream -> stereo/mono selector (`stereoToMono`) -> **recording RMS and recording queues** (unchanged, pre-gain).
- `stereoToMono` -> Input Gain amplifier (`streamAmplifier`, one per channel) -> input meter; -> gate -> Delay/Reverb pre-mixers and Send 1 mixer (unchanged); and now also -> dry Tracks/Sends mixer input 3, every Bus mixer line-in input, and the four limiter-sidechain (direct monitoring) mux inputs.
- Each destination has exactly one connection, so no destination receives the gain twice; the gate path and the new direct paths are separate branches of the same amplifier output.
- New accessors `AudioInput::getLiveSource()/getLiveSourceOutput()` name the live source. With the Effect Bus off they return the stereo/mono selector itself, so the flag-off audio graph is identical to before.
- Update order was checked: the input object is created before the mixers and the output, so the amplifier updates ahead of its new destinations and adds no block of latency.

Not changed: gain range, default, UI, amplifier, recording queues and gains, effect DSP, routing topology. Files: `AudioInput.h/.cpp`, `mtAudioEngine.cpp`.

## 17. Final review: ChatGPT's Send 1 / Input Send changes and whole-system pass

Reviewed origin/V002 at 158f4b2 (26 commits after f3e58f6). **No firmware code was changed in this stage.** Documentation only.

### 17.1 Verification actually performed
- Host DSP tests: 29,867 checks, 0 failures (ASan/UBSan). The DSP headers are untouched by ChatGPT's commits.
- Compile only (no hardware): Tracker+ flag-on, Tracker+ flag-off and Mini flag-on all build with no errors. Mini flag-off was not built.
- DTC: Tracker+ flag-on 356,968 B (99.03%, up 672 B from 98.85% before ChatGPT's changes); flag-off 349,376 B (96.93%); Mini flag-on 98.58%. ITC 69.19%.
- Nothing from Stage 3 onward, including ChatGPT's new Send 1 Pattern/Perform FX and the generic Input Sends, has been hardware tested.

### 17.2 Findings on the new code (read-only review)
- Sample Send 1 Pattern FX and Perform FX follow the existing Reverb/Delay Send pattern exactly. They reuse `DELAY_SEND_MASK`, so no extra refresh path or per-block cost is added; everything runs at control rate.
- Synth Send 1 goes through the existing `SynthParam` dirty-flag mechanism (`kSend1`, `setSynthSend1`). It is applied only when a value changes, not per block.
- `effectBus::sync()` stays gated by the snapshot compare, so the generic Input Send and `applySynths` work runs only when a setting changes.
- Minor, not worth changing: `refreshLineInStreamDelaySend` and `refreshLineInStreamReverbSend` both now call `refreshLineSends()` (six mixer gain writes each), so UI paths that call both do it twice. This is UI-rate and negligible.
- `performanceFxCycleId` does a linear search over the Perform FX list on each browse step. Trivial UI cost.
- No audio-rate inefficiencies were found in the new code.

### 17.3 Whole-system pass
- Buses, Sends and Master already skip processing when there is no input and the tail has settled (`settled()` checks), and mono signals stay on one buffer until something stereo arrives. The audit items on this list (mono-bus handling, silent-tail checks) are already covered.
- Compiler flags are already -O3 -ffast-math. Further reverb RAM cuts and packed 16-bit math were judged not worthwhile.
- Not done, left as options: an on-device diagnostic (cycle counter per effect plus peak `AudioMemory` use) to measure real headroom, spreading PitchShift's alignment search across blocks, and an EQ bypass when all gains are 0 dB.
- **Remaining risk:** DTC is at 99.03%, about 3.3 KB free on Tracker+. Any further RAM growth needs an `AudioMemory` / DTC reclaim first, and that should be measured on hardware.
