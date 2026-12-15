# Effect Bus (`MOD_EFFECT_BUS`)

Status: **implemented on branch V002, off by default, not hardware tested.** Tracker+ (IMX) only; on other targets
the flag compiles to nothing (`EFFECT_BUS` is defined only when `MOD_EFFECT_BUS` and `PLATFORM_IMX` are both set).
Enable with `make clean && make plus CUSTOM_DEFINES="<defaults> -DMOD_EFFECT_BUS"`. Not added to `custom-firmware.mk`
defaults; enabling by default needs explicit approval.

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

## Known limitations
- Mixer labels "Delay"/"Reverb" always control Send 3 / Send 2, whichever effect is assigned.
- Pattern FX and MIDI CC name lists still say "Reverb Send"/"Delay Send".
- DTC RAM is ~98% full (~6.6 KB free on Tracker+).
- Mic monitoring uses the recorder's stored mic gains; stereo/mono behaviour unverified on hardware.

## Verification
See the handoff report. Host tests: `tests/host/test_effectDsp.cpp`
(`g++ -std=c++17 -Wall -Wextra -Icore/AudioEngine/EffectBus tests/host/test_effectDsp.cpp`).
