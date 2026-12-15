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
1. **Stage 1 - Slot rules + Mod FX (Chorus/Phaser/Flanger)**  *(this record)*
2. Stage 2 - Reverb types (send only): Plate, Spring, Room/Hall, Gated. Needs a larger per-send memory pool.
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
