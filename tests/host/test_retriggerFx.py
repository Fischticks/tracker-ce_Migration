#!/usr/bin/env python3
"""Stage 17 Retrigger source-contract and pure-logic host tests."""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def read(path):
    return (ROOT / path).read_text(encoding="utf-8")


def check(condition, message):
    if not condition:
        raise AssertionError(message)


def function_body(source, signature):
    start = source.find(signature)
    check(start >= 0, f"missing function: {signature}")
    brace, depth = source.find("{", start), 0
    for i in range(brace, len(source)):
        if source[i] == "{":
            depth += 1
        elif source[i] == "}":
            depth -= 1
            if depth == 0:
                return source[brace + 1:i]
    raise AssertionError(f"unterminated function: {signature}")


def compile_logic():
    source = r"""
#include <cassert>
#include <cstdint>
#include "retriggerFxLogic.h"
int main() {
    uint8_t mode = 0, interval = 0;
    assert(retriggerFxLogic::decode(0x01, mode, interval));
    assert(mode == retriggerFxLogic::Normal && interval == 0x01);
    assert(retriggerFxLogic::decode(0x40, mode, interval));
    assert(mode == retriggerFxLogic::Normal && interval == 0x40);
    assert(retriggerFxLogic::decode(0x41, mode, interval));
    assert(mode == retriggerFxLogic::Rising && interval == 0x01);
    assert(retriggerFxLogic::decode(0x80, mode, interval));
    assert(mode == retriggerFxLogic::Rising && interval == 0x40);
    assert(retriggerFxLogic::decode(0x81, mode, interval));
    assert(mode == retriggerFxLogic::Falling && interval == 0x01);
    assert(retriggerFxLogic::decode(0xC0, mode, interval));
    assert(mode == retriggerFxLogic::Falling && interval == 0x40);
    assert(!retriggerFxLogic::decode(0x00, mode, interval));
    assert(!retriggerFxLogic::decode(0xC1, mode, interval));
    assert(retriggerFxLogic::intervalToUSteps(0x01) == 3);
    assert(retriggerFxLogic::intervalToUSteps(0x10) == 48);
    assert(retriggerFxLogic::intervalToUSteps(0x40) == 192);
    assert(retriggerFxLogic::volumeForEvent(37, retriggerFxLogic::Normal, 9) == 37);
    assert(retriggerFxLogic::volumeForEvent(37, retriggerFxLogic::Rising, 0) == 37);
    assert(retriggerFxLogic::volumeForEvent(37, retriggerFxLogic::Rising, 1) == 45);
    assert(retriggerFxLogic::volumeForEvent(37, retriggerFxLogic::Rising, 2) == 53);
    assert(retriggerFxLogic::volumeForEvent(96, retriggerFxLogic::Rising, 1) == 100);
    assert(retriggerFxLogic::volumeForEvent(100, retriggerFxLogic::Rising, 20) == 100);
    assert(retriggerFxLogic::volumeForEvent(37, retriggerFxLogic::Falling, 0) == 37);
    assert(retriggerFxLogic::volumeForEvent(37, retriggerFxLogic::Falling, 1) == 29);
    assert(retriggerFxLogic::volumeForEvent(5, retriggerFxLogic::Falling, 1) == 0);
    assert(retriggerFxLogic::volumeForEvent(0, retriggerFxLogic::Rising, 0) == 0);
    return 0;
}
"""
    with tempfile.TemporaryDirectory() as temp_dir:
        cpp = Path(temp_dir) / "retrigger_logic.cpp"
        binary = Path(temp_dir) / "retrigger_logic"
        cpp.write_text(source, encoding="utf-8")
        subprocess.run([
            "g++", "-std=c++17", "-Wall", "-Wextra",
            "-I", str(ROOT / "core/source"), str(cpp), "-o", str(binary)
        ], check=True)
        subprocess.run([str(binary)], check=True)


def main():
    header = read("core/source/mtSequencer.h")
    source = read("core/source/mtSequencer.cpp")
    pattern_edit = read("core/source/mtSequencer_patternEdit.cpp")
    logic = read("core/source/retriggerFxLogic.h")
    hints = read("sd-card/System/Text/fx_hints.txt")

    compile_logic()

    check("FX_TYPE_RETRIGGER = 53" in header, "reserved internal ID 53 is missing")
    check("struct strRetriggerFx" in header and "} retrigger;" in header,
          "per-track Retrigger runtime state is missing")
    check("uint16_t interval = 0;" in header and "uint16_t countdown = 0;" in header,
          "Retrigger interval/countdown must be 16-bit")
    check("kVelocityIncrement = 8" in logic, "event velocity increment helper is missing")
    check("retriggerFxLogic::decode" in source and "retriggerFxLogic::intervalToUSteps" in source,
          "runtime activation must use the tested encoding helpers")
    check("retriggerFxLogic::volumeForEvent" in source,
          "runtime progression must use the tested event-volume helper")

    activation = function_body(source, "Sequencer::activateRetriggerFx(")
    processing = function_body(source, "Sequencer::processRetriggerFx(")
    check("getMostSignificantVolume()" in activation,
          "FX-only sample activation must capture live sample volume")
    check("firstEventPending = firstEvent" in activation and "skipFirstTick = !firstEvent" in activation,
          "FX-only immediate event and note-triggered interval delay must remain distinct")
    check("if (firstEvent)" in activation and "playerRow.stepOpen = 1" in activation and
          "playerRow.stepTimer = 0" in activation and "playerRow.stepLength = 9999" in activation,
          "FX-only activation must establish its own long-lived scheduler step")
    check("playerRow.noteLength = -1" in activation,
          "Retrigger must not use a timed note gate")
    check("eventCount" in processing and "firstEventPending" in processing and "skipFirstTick" in processing,
          "independent event countdown state is incomplete")
    off, on = processing.find("stopOpenNoteOnTrack(row, true)"), processing.find("sendNoteOn(row, &retriggerStep)")
    check(off >= 0 and on > off, "replacement must send note-off before note-on")
    check("interval / 2" not in processing and "playerRow.noteLength = -1" in processing,
          "Retrigger must keep an indefinite note length, not a half-interval gate")
    check("retriggerFxStillInStep" in processing and "FX_TYPE_VOLUME" in processing,
          "sample velocity must use a temporary Volume FX when the source slot permits")
    check("fxIndex != retrigger.fxSlot" in processing and
          "if (!updatedVolumeFx && retriggerFxStillInStep)" in processing,
          "paired sample Volume FX must be updated before using the Retrigger slot")
    check("retriggerStep.volume = retrigger.currentVolume" in processing,
          "MIDI/Synth and fallback volume dispatch must use the event volume")

    check("for (int8_t fxIndex = 1; fxIndex >= 0; --fxIndex)" in source and
          "candidate.type == fx.FX_TYPE_RETRIGGER" in source and
          "candidate.value >= 0x01 && candidate.value <= 0xC0" in source,
          "valid two-slot Retrigger pre-scan is missing")
    check("hasRetriggerFx && fxIndex == retriggerFxSlot" in source,
          "duplicate-slot selection or Retrigger activation guard is missing")
    micromove = function_body(source, "if (playerRow.micromove.isMicromoveReady())")
    check("hasRetriggerFx = false" in micromove and "candidate.type == fx.FX_TYPE_RETRIGGER" in micromove,
          "micromoved note starts must rescan their replacement FX slots")
    check(source.count("if (hasRetriggerFx)") >= 2,
          "Retrigger-over-Roll precedence must cover note and FX-only paths")

    order = [
        source.find("playerRow.performanceStepRepeater != 0"),
        source.find("else if (playerRow.stepOpen && playerRow.arp.isOn)"),
        source.find("else if (playerRow.stepOpen && playerRow.retrigger.isOn)"),
        source.find("else if (playerRow.stepOpen && playerRow.roll.isOn)"),
    ]
    check(all(x >= 0 for x in order) and order == sorted(order),
          "Performance Step Repeater / Arp / Retrigger / Roll scheduler order changed")
    check("stepLength = 9999" in source, "Retrigger must span ordinary pattern-step boundaries")

    stop_body = function_body(source, "void Sequencer::stopOpenNoteOnTrack(")
    check("if (!leaveStepOpen)" in stop_body and "retrigger.reset()" in stop_body,
          "ordinary note termination must reset Retrigger but not its own replacements")
    global_cancel = function_body(source, "AUDIO_CORE_RAM void Sequencer::cancelFxes()")
    track_cancel = function_body(source, "void Sequencer::cancelFxes(int8_t track)")
    kill_slot = function_body(source, "AUDIO_CORE_RAM void Sequencer::killFxOnSlot(")
    check("retrigger.reset()" in global_cancel and "sendNoteOff" in global_cancel,
          "global cancellation must release and clear Retrigger")
    check("retrigger.reset()" in track_cancel and "sendNoteOff" in track_cancel,
          "per-track cancellation must release and clear Retrigger")
    check("retrigger.fxSlot == slot" in kill_slot and "retrigger.reset()" in kill_slot,
          "FX-slot replacement must terminate its owned Retrigger")
    check("if (playerRow.retrigger.isOn)" in source and "stopOpenNoteOnTrack(row);" in source,
          "inactive/muted track paths must release Retrigger-owned notes")
    check("const bool stepJumpEnabled = !player.selectionMode;" in source and
          "const bool conditionFxEnabled = !player.selectionMode;" in source,
          "Step Jump and Condition must both remain enabled during Perform playback")
    check("const bool conditionFxEnabled = !player.selectionMode && !player.performanceMode;" not in source,
          "Perform mode must not bypass Condition Pattern FX")

    check("FX_TYPE_RETRIGGER: return 0xC0" in pattern_edit and
          "FX_TYPE_RETRIGGER: return 0x01" in pattern_edit and
          "FX_TYPE_RETRIGGER: return 0x10" in pattern_edit,
          "Retrigger min/max/default values are incorrect")
    check("modeChar = 'R'" in pattern_edit and "modeChar = 'F'" in pattern_edit and
          'snprintf(ptr, len, "%02X", interval)' in pattern_edit,
          "decoded hexadecimal UI labels are missing")
    check("[RETRIGGER]" in hints and "[RETRIGGER.SYNTH]" in hints,
          "Retrigger help documentation is incomplete")
    print("Stage 17 Retrigger source-contract and pure-logic tests passed.")


if __name__ == "__main__":
    try:
        main()
    except AssertionError as error:
        print(f"FAIL: {error}", file=sys.stderr)
        sys.exit(1)
