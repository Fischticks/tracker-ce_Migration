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
2. **Stage 2 - Reverb types (send only): Plate, Spring, Room, Hall, Gated** (section 4).
3. Stage 3 - Frequency Shifter (Hilbert/quadrature allpass pair + oscillator), bus/master/send.
4. Stage 4 - Pitch Shifter (two-tap crossfading delay line; needs ~50 ms per channel).
5. Stage 5 - Availability review and integration (CPU worst case, all slot rules, docs).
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
