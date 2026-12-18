# Effect Bus (`MOD_EFFECT_BUS`)

Status: **source implemented on branch V002; build and hardware validation pending.** `MOD_EFFECT_BUS` is in
`custom-firmware.mk` defaults. Tracker+ (IMX) only; on targets without `PLATFORM_IMX` the flag compiles to nothing
(`EFFECT_BUS` is defined only when `MOD_EFFECT_BUS` and `PLATFORM_IMX` are both set).

## What it adds
- Three effect buses (Bus FX 1-3) and Send 1 (new), alongside stock Send 2 (Reverb) and Send 3 (Delay).
- One effect slot per bus, per send and on Master. First-round effects: **Comp, EQ, Dirt** (Soft, Hard, Saturate,
  Asym, Fold, Crush, Rate). Stock Reverb/Delay can move among the three sends (one instance each; not on buses/Master).
- Input submenu: source (Line In / Lowgain Mic / Highgain Mic), destination (Master or Bus FX 1-3), Send 1-3 amounts.
- Bus Select per sample instrument and synth part (Master, Bus FX 1-3, default Master).
- UI per the handoff: Master main page, Input / Bus FX / Send FX / Master FX submenus, Global Mixer page 3 and new
  page 4 (synth volumes), Instrument Effects pages 2-3. Stock Reverb/Delay screens lose their line-in controls.

## Code
- `core/AudioEngine/EffectBus/`: `effectDsp.h` (parameters + DSP, pure), `effectBusLayout.h` (storage, pure),
  `EffectRack.*` (audio nodes), `effectBusControl.*` (settings to mixer gains / coefficients).
- `core/interface/masterParams/effectBusScreens.cpp` plus guarded edits in `gMasterParams.cpp`, `fMasterParams.cpp`,
  `masterParams.h`, `interfaceMenuPopup.cpp`; instrument editor edits in `gInstrEdit.cpp`, `fIinstrEdit.cpp`,
  `instrumentEditor.h`, `SynthEditor.cpp`; routing in `MixerAndFxs.*`, `mtAudioEngine.*`, note-on/update handlers.

## Persistence
No file format changes. Settings use reserved bytes that stock firmware writes as zero: project
`midiInstrument[16].reserved` (~81 of 112 bytes) and instrument `sampleModReserved[0..1]`. Zero means default, so old
projects open with stock routing. Input source is saved per project.

## Parameter ranges and defaults (my proposals, not from the handoff)
Comp: Thresh -40..0 (-18), Ratio 1..20 (4), Attack 0..60 (40), Release 0..40 (20), Makeup 0..24, Mix 0..100 (100).
EQ: Low/High -12..12 dB, Low Freq 0..20 (9), High Freq 0..20 (13). Dirt: Mode 0..6, Drive 0..100 (25),
Bias -50..50, Level -24..12, Mix 0..100. Defaults: Send 1 Bypass, Send 2 Reverb, Send 3 Delay, buses/Master Bypass.

## Pattern and Perform FX integration (V002)

Send 1 is now available as a temporary Pattern FX and Perform FX on sample tracks and all three synth tracks.
Send 2 is the existing Reverb send; Send 3 is the existing Delay send. The UI labels in the Pattern FX and
Perform FX lists use the Send 1/2/3 names.

- Pattern FX uses the previously reserved Pattern FX value `FX_TYPE_R2` (numeric value 46), exposed as the
  alias `FX_TYPE_SEND1`. Existing FX numeric IDs are unchanged. Send 1 uses the same 0..100 Pattern FX range
  as the stock send FX.
- Sample tracks resolve Send 1 from the saved instrument amount, then apply the active Pattern FX slot and
  additive Perform FX offset. It reuses `DELAY_SEND_MASK` as the refresh trigger so existing note-on and
  Effect Bus refresh paths recalculate both Delay and Send 1; the Delay amount itself remains independent.
- Synth tracks use a new `SynthParam::kSend1` source. The Effect Bus supplies the saved synth amount as the
  instrument baseline; Pattern FX 1/2 and Perform FX use the existing synth source-priority system. Clearing
  an override exposes the next active source or the saved amount without writing temporary values to project
  settings. Synth-specific additions are guarded by `EFFECT_BUS`.
- Perform FX uses an additive -100..100 adjustment for sample Send 1 and for each synth part. The final
  amount is clamped to 0..100, and the global Send 1 mute/volume still applies.

### Source lineage and dependencies

| Concern | Source files | Dependency / overlap |
|---|---|---|
| FX identity and Pattern FX list | `core/source/mtSequencer.h`, `core/source/mtStructs.h`, `core/interface/core/interfaceDefs.h` | Reserved R2 alias; FX count and the three parallel name/ID/pointer arrays |
| Sample Pattern FX | `core/AudioEngine/mtAudioSequencer.cpp`, `core/AudioEngine/mtAudioEngine.h` | Mirrors stock Reverb/Delay slot precedence and cleanup; refreshes through `DELAY_SEND_MASK` |
| Sample Perform FX and effective amount | `core/AudioEngine/mtAudioPerformanceMode.cpp`, `core/AudioEngine/mtAudioUpdateHandle.cpp` | Saved instrument amount + Pattern FX override + additive Perform FX; existing track mute and Send 1 mixer path |
| Synth Pattern FX and parameter application | `core/AudioEngine/mtAudioEngine.h`, `core/AudioEngine/mtAudioEngine.cpp` | New `SynthParam::kSend1`; existing `kInstrument`, `kFx1`, `kFx2`, and `kPerformance` sources |
| Effect Bus synth baseline | `core/AudioEngine/EffectBus/effectBusControl.cpp` | Replaces direct synth Send 1 mixer writes with an instrument-source baseline; routing to buses is unchanged |
| Perform FX registration and labels | `core/interface/performanceMode/performanceFx.cpp` | Sample control plus Synth 1/2/3 controls; new IDs appended to preserve existing Perform FX IDs |

No project-file format change is introduced. Temporary FX values are never written through the Effect Bus persistent setters.

### Verification status

The source changes are committed on `V002`. The latest successful Actions run is for the pre-implementation base commit; this branch's build workflow is manually dispatched, and no build or hardware test has yet validated these additions.

## Known limitations
- Mixer labels "Delay"/"Reverb" always control Send 3 / Send 2, whichever effect is assigned.
- Pattern FX names now use Send 1 / Send 2 / Send 3. The separate MIDI CC name lists still say "Reverb Send"/"Delay Send".
- DTC RAM is ~98% full (~6.6 KB free on Tracker+).
- Mic monitoring uses the recorder's stored mic gains; stereo/mono behaviour unverified on hardware.

## Verification
See the handoff report. Host tests: `tests/host/test_effectDsp.cpp`
(`g++ -std=c++17 -Wall -Wextra -Icore/AudioEngine/EffectBus tests/host/test_effectDsp.cpp`).
