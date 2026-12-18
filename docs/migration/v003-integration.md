# V003 — Upstream Integration

Branch **V003** carries all of V002 plus selected upstream `polyend/tracker-ce` updates. V002 is untouched and remains the rollback point. No PR was opened and nothing was merged.

Status labels used below: **Implemented** (in the V003 source), **Built** (compiled and linked, no run), **Verified** (observed working). Nothing in this document is **Verified** on hardware.

## 1. Relationship to V002 and upstream

| Reference | Commit |
|---|---|
| V002 audit baseline (task) | `158f4b24e9b92c2ca257510c12d93462584b60ed` |
| V002 actual base of V003 | `81341ef1e5ab8c3acafe7c82f59cb3529a5bc1ef` |
| Upstream main (integrated) | `24e7d401c815c6336936ddaae8dbd4f7a5e30388` |
| Common ancestor | `95333a0870c2722c15795f7596425e8e882ec3e1` |

Deviation from the task text: V002 had advanced from 158f4b2 to 81341ef before V003 was cut. The only difference is one documentation commit (section 17 of `effect-bus-expansion.md`, no source change). V003 is based on 81341ef. Upstream main had not advanced past 24e7d40.

Strategy: source-level integration by path, one commit per stage. Upstream files that V002 never modified were taken verbatim (`git checkout upstream/main -- <path>`). Files V002 had modified were integrated by hand (see section 3). The V003 history does not contain a merge commit from upstream.

## 2. Integration summary

Integrated:
- USB speed selection (High-Speed / Full-Speed) and six IMX USB audio modes.
- USB platform, descriptor, composite-device and EHCI changes (upstream `2d9595a`, `767e39f`, `18d11ee`), including the MK66 teensy-core USB audio files.
- SD streaming buffer-rotation fix in `SdStream.cpp` (upstream `9a768d7`).
- PHZ Phase Distortion synth: `PHZ.psyn`, 44 factory patches, license entry, SD content version 20261215.
- USB diagnostics build targets `plus-usb-debug` and `mini-usb-debug`, adapted to keep custom definitions.

Intentionally excluded:
- `version.mk` bump to 1.2.0 (upstream release numbering, not part of the audited scope).
- Upstream `AudioMemory(80)`. V002's `AudioMemory(96)` is unchanged.
- Any replacement of the V002 audio graph or Effect Bus connections.

Architectural decisions:
- The legacy-mode discriminator is the stored size of the `common` block (section 4).
- Duplex feedback detection now checks modes 4 and 5 on IMX only; non-IMX keeps mode 3.
- The debug targets append `-DUSB_DEBUG_LOG` to `$(CUSTOM_DEFINES)` instead of replacing it.

## 3. Source integration reference

| Stage | Commit | Files | Purpose |
|---|---|---|---|
| 1 | 289e52b | `core/source/mtStructs.h`, `core/source/mtConfig.cpp`, `core/interface/configEditor/configMenuDefs.h` | Append `usbSpeedMode` to `strCommonValues`; validate six IMX modes and two speeds; one-time legacy mode migration; 6-entry mode list and speed list |
| 2 | 1eb6fa0 | `core/interface/configEditor/configMenu.cpp` (3-way patch; V002 modified it), `configMenuActions.h`, `connfigMenuActions.cpp`, `configMenuDefs.h` (`usbSpeedDesc`), `core/source/Tracker.cpp`, `core/include/Platform.h`, `core/AudioEngine/mtAudioEngine.cpp`, `platforms/imx/**` (UsbImpl, UsbDebugLog, PlatformTrackerIMX, makefile, `usb/*`), `platforms/mk66/**` (teensy USB audio/desc, makefile), `sd-card/System/Text/config_hints.txt` | USB speed menu and runtime, descriptors, composite device, force-full-speed, 2/28-channel output; Effect Bus-era duplex feedback detection |
| 3 | f7ea78b | `core/source/SdStream.cpp` | Reserve buffer before SD read, re-find by address after possible rotation, prime an extra buffer at start |
| 4 | 33a57b7 | `synth/prebuilt/PHZ.psyn`, `synth/prebuilt/LICENSE-PROPRIETARY.txt`, `sd-card/System/Synths/Patches/PHZ/*`, `core/include/SdPaths.h`, `sd-card/System/version.txt` | PHZ synth packaging; content version 20261212 -> 20261215 (both files together) |
| 5 | feab55f | `Makefile`, `docs/developer_guide.md`, `docs/custom_synth_sdk.md` | USB debug targets; developer docs |

Overlap resolutions (the eight audited paths):
- `Makefile`: upstream patch applied 3-way, then `CUSTOM_DEFINES="-DUSB_DEBUG_LOG"` changed to `CUSTOM_DEFINES="$(CUSTOM_DEFINES) -DUSB_DEBUG_LOG"`.
- `mtAudioEngine.cpp`: only the duplex test in `refreshOutputSourceOutsideTheRecorder` was changed (hand merge). Nothing else was imported.
- `SdPaths.h`, `version.txt`: version set to 20261215 in both, matching delivered PHZ content.
- `configMenu.cpp`: upstream hunks applied 3-way, cleanly.
- `configMenuDefs.h`, `mtConfig.cpp`, `mtStructs.h`: hand-merged (V002 had edits in or near these; V002's MIDI config fields and static_asserts are untouched).

## 4. Configuration migration notes

| Stored value | V002 / old upstream | V003 |
|---:|---|---|
| 0 | Off | Off |
| 1 | Input (2 in) | Input (2 in) |
| 2 | Output (28 out) | Output (2 out) |
| 3 | In/Out (2 in, 28 out) | Output (28 out) |
| 4 | n/a | In/Out (2 in, 2 out) |
| 5 | n/a | In/Out (2 in, 28 out) |

Mechanism (`readConfig()` in `mtConfig.cpp`, IMX only):
1. While reading sub-structures, if the stored `common` block size is greater than the offset of `usbAudioMode` and not greater than the offset of `usbSpeedMode` (old size 4 bytes, new size 6), the config is flagged as legacy.
2. After the read loop, and before `checkConfig()`: stored 3 becomes 5, then stored 2 becomes 3. Values 0 and 1 are unchanged.
3. `usbSpeedMode` was not stored, so it keeps its default 0 (High-Speed).
4. `saveConfigAtEnd` is set, so `forceSaveConfig()` writes the config with `common.size = 6`. On the next boot the stored size is 6, so the translation is not repeated.

Other compatibility notes:
- `usbSpeedMode` is appended at the end of the last sub-structure, so no earlier offsets move. The MIDI block (22 bytes) is unchanged.
- Fresh and reset configs get both fields = 0.
- `checkConfig()` clamps modes to the valid range and forces 28-channel modes down to 2-channel modes when Full-Speed is stored.
- Mini shares `PLATFORM_IMX`, so it gets the same migration.
- Reading order matters: the old value 3 is translated before the old value 2. Reversing it would translate 2 -> 3 -> 5.

## 5. Testing record

Performed (compile/link only, no run, no hardware):

| Build | Result |
|---|---|
| Tracker+ , default V002 feature set + Effect Bus | links; flash 1,408,636 B; DTC 357,004 B (99.04%); ITC 69.19%; external RAM 99.99% |
| Tracker+ , Effect Bus off | links; DTC 349,412 B (96.94%) |
| Tracker Mini, Effect Bus on | links; DTC 355,340 B (98.58%) |
| V002 (81341ef) Tracker+ reference | DTC 356,968 B; external RAM 67,103,972 B (same as V003); flash 1,407,140 B |
| `plus-usb-debug`, default features | **does not link**: `.noinit_RAM4` does not fit in EXTERNAL_RAM and `.heap2stackfill` does not fit in SRAM_DTC (100.35%) |
| `plus-usb-debug`, Effect Bus off | links (DTC 98.24%, external RAM 99.98%) |
| `plus-usb-debug`, no custom features | links (DTC 97.51%) |

The compile line of the debug build was checked to contain all `MOD_*` definitions plus `-DUSB_DEBUG_LOG`.

Other checks:
- Host DSP tests were not re-run for V003; no DSP code changed.
- `make psyn` could not complete in the sandbox because the SDK's CHIP target fails to link with GCC 10.3.1 (`__exidx_start`). This is unrelated to V003 (the SDK is untouched). PHZ packaging was inspected only: `PHZ.psyn` sits in `synth/prebuilt/`, which the existing `psyn` target copies by glob.
- Mini USB debug and the Original Tracker (MK66) targets were not built.
- The `PSYN_API_VERSION` of the host (1) is unchanged by upstream; the PHZ binary's compatibility with the V002 host was inferred from that, not run.
- The configuration migration was reviewed by reading the code path. It was not unit tested or run.

## 6. Source findings

- **SD streaming:** `SdStream` is used by stock sample preview (`play_sd_wav`) and importer paths. V002's `VoiceStreamManager` does not use `SdStream`; it has its own async sector reads and ring buffers. The upstream fix therefore does not touch, and does not fix, the custom streaming manager.
- **PHZ and Send 1:** Send 1 routing is per synth part in the host layer (`setSynthSend1`, `SynthVoice`/`PolySynth`), not per engine. No PHZ-specific change was made. This was confirmed by reading the source only.
- **Memory:** V003 adds 36 B of DTC and no external RAM versus V002. External RAM is 99.99% used on Tracker+ with Effect Bus; the USB debug log's 16 KB ring buffer cannot be added to that build.

## 7. Hardware validation still required

All items from the task's test list remain open: migration (modes 2 -> 3, 3 -> 5, 0/1 unchanged, speed default, save and no repeat on reboot, MIDI values intact), USB audio (HS stereo in, HS 28-channel out, Full-Speed stereo, duplex, feedback protection, speed switching, re-enumeration), USB MIDI (I/O, after speed change, Slot Select, Program Change), Effect Bus (sends, returns, synth routing, no USB feedback), SD streaming (stock preview, long streamed playback, Lazy Chop, Boundary Capture), PHZ (loads, patches load, Send 1 routing).

## 8. Known limitations and next steps

- The Tracker+ USB debug build only links with Effect Bus disabled. To use it: `make clean && make plus-usb-debug CUSTOM_DEFINES="<MOD_* list without -DMOD_EFFECT_BUS>"`. Shrinking the log ring buffer, or finding memory elsewhere, would be a separate change.
- Version strings were not bumped.
- The Original Tracker (MK66) USB files were imported from upstream without a build.
- Flash the build, run the migration test first with a V002 config, then the USB tests.
