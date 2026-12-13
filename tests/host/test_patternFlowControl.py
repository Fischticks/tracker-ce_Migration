#!/usr/bin/env python3
"""Host tests for Stage 16 Pattern Flow Control source contracts and helpers."""

from pathlib import Path
import subprocess
import tempfile
import sys

ROOT = Path(__file__).resolve().parents[2]


def read(path):
    return (ROOT / path).read_text(encoding="utf-8")


def check(condition, message):
    if not condition:
        raise AssertionError(message)


def extract_function(source, signature):
    start = source.find(signature)
    check(start >= 0, f"missing function: {signature}")
    brace = source.find("{", start)
    check(brace >= 0, f"missing function body: {signature}")
    depth = 0
    for index in range(brace, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[start:index + 1].replace("AUDIO_CORE_RAM ", "", 1)
    raise AssertionError(f"unterminated function: {signature}")


def compile_flow_helpers(sequencer_cpp):
    condition = extract_function(
        sequencer_cpp, "AUDIO_CORE_RAM bool Sequencer::evaluateConditionFx"
    )
    chance = extract_function(
        sequencer_cpp, "AUDIO_CORE_RAM bool Sequencer::evaluateChanceFxReadOnly"
    )
    source = f"""
#include <cassert>
#include <cstdint>

namespace utilMathRandom {{
static int forced = 0;
static int random(int low, int high) {{
    const int width = high - low;
    return width > 0 ? low + (forced % width) : low;
}}
}}

class Sequencer {{
public:
    static constexpr int kAllTracks = 4;
    struct FxConstants {{
        static constexpr uint8_t CHANCE_PROB_MAX = 100;
        static constexpr uint8_t CHANCE_GROUP_WITH_LAST = 101;
        static constexpr uint8_t CHANCE_NOT_LAST = 102;
        static constexpr uint8_t CHANCE_PLAY_SKIP_START = 103;
        static constexpr uint8_t CHANCE_CYCLE_STEPS = 6;
        static constexpr uint8_t CHANCE_CYCLE_COUNT = CHANCE_CYCLE_STEPS * CHANCE_CYCLE_STEPS;
        static constexpr uint8_t CHANCE_PLAY_SKIP_END =
            CHANCE_PLAY_SKIP_START + CHANCE_CYCLE_COUNT - 1;
        static constexpr uint8_t CHANCE_SKIP_PLAY_START = CHANCE_PLAY_SKIP_END + 1;
        static constexpr uint8_t CHANCE_SKIP_PLAY_END =
            CHANCE_SKIP_PLAY_START + CHANCE_CYCLE_COUNT - 1;
    }} fx;
    struct strPlayer {{
        struct strPlayerTrack {{
            uint32_t conditionFxPhase = 0;
            uint32_t passCount = 0;
            bool lastCondFired = true;
        }};
    }};
    struct Player {{ strPlayer::strPlayerTrack track[kAllTracks]; }} player;
    bool evaluateConditionFx(uint8_t row, uint8_t value);
    bool evaluateChanceFxReadOnly(uint8_t row, uint8_t value);
}};

{condition}

{chance}

int main() {{
    Sequencer s;
    utilMathRandom::forced = 0;
    assert(!s.evaluateConditionFx(0, 0));
    assert(s.evaluateConditionFx(0, 100));
    utilMathRandom::forced = 49;
    assert(s.evaluateConditionFx(0, 50));
    utilMathRandom::forced = 50;
    assert(!s.evaluateConditionFx(0, 50));

    s.player.track[0].conditionFxPhase = 0;
    assert(s.evaluateConditionFx(0, 101));
    s.player.track[0].conditionFxPhase = 1;
    assert(!s.evaluateConditionFx(0, 101));
    s.player.track[0].conditionFxPhase = 2;
    assert(s.evaluateConditionFx(0, 101));
    s.player.track[0].conditionFxPhase = 5;
    assert(s.evaluateConditionFx(0, 136));
    s.player.track[0].conditionFxPhase = 6;
    assert(!s.evaluateConditionFx(0, 136));

    s.player.track[0].conditionFxPhase = 0;
    assert(!s.evaluateConditionFx(0, 137));
    s.player.track[0].conditionFxPhase = 1;
    assert(s.evaluateConditionFx(0, 137));
    s.player.track[0].conditionFxPhase = 5;
    assert(!s.evaluateConditionFx(0, 172));
    s.player.track[0].conditionFxPhase = 6;
    assert(s.evaluateConditionFx(0, 172));
    assert(s.evaluateConditionFx(0, 173));

    s.player.track[1].lastCondFired = true;
    s.player.track[1].passCount = 0;
    assert(s.evaluateChanceFxReadOnly(1, 101));
    assert(!s.evaluateChanceFxReadOnly(1, 102));
    assert(s.evaluateChanceFxReadOnly(1, 103));
    assert(!s.evaluateChanceFxReadOnly(1, 139));
    assert(s.player.track[1].lastCondFired);
    assert(s.player.track[1].passCount == 0);
    utilMathRandom::forced = 49;
    assert(s.evaluateChanceFxReadOnly(1, 50));
    utilMathRandom::forced = 50;
    assert(!s.evaluateChanceFxReadOnly(1, 50));
    return 0;
}}
"""
    with tempfile.TemporaryDirectory() as directory:
        cpp = Path(directory) / "pattern_flow.cpp"
        binary = Path(directory) / "pattern_flow"
        cpp.write_text(source, encoding="utf-8")
        subprocess.run(
            ["g++", "-std=c++17", "-Wall", "-Wextra", str(cpp), "-o", str(binary)],
            check=True,
        )
        subprocess.run([str(binary)], check=True)


def main():
    sequencer = read("core/source/mtSequencer.cpp")
    header = read("core/source/mtSequencer.h")
    fx_edit = read("core/source/mtSequencer_patternEdit.cpp")
    file_manager = read("core/FileManager/fileManager.cpp")
    shift_header = read("core/interface/shiftPattern/shiftPattern.h")
    shift_display = read("core/interface/shiftPattern/gShiftPattern.cpp")

    check("FX_TYPE_STEP_JUMP" in sequencer and "FX_TYPE_CONDITION" in sequencer,
          "Step Jump and Condition must be handled by the sequencer")
    check("evaluateConditionFx(row, _fx.value)" in sequencer,
          "audible Condition FX must be evaluated")
    check("evaluateChanceFxReadOnly(row, chanceValue)" in sequencer,
          "muted-track Chance must use read-only evaluation")
    check("pendingStepJumpDestination = stepJumpValue - 1" in sequencer,
          "Step Jump must defer a zero-based destination")
    check("player.masterLengthCyclesCompleted >= player.masterLengthActive" in sequencer,
          "Master Length must determine Condition Reset")
    check("kPatternChangeConditionReset" in sequencer,
          "Pattern Change Cond.Reset timing must be integrated")
    check("requestPatternLengthRestart" in header and "requestPatternLengthRestart" in sequencer,
          "live Pattern Length edits must request a safe restart")
    check("FX_TYPE_STEP_JUMP: return 128" in fx_edit and
          "FX_TYPE_CONDITION: return 172" in fx_edit,
          "Step Jump and Condition value ranges must be available to the editor")
    check("FX_TYPE_STEP_JUMP: return 1" in fx_edit and
          "FX_TYPE_CONDITION: return 50" in fx_edit,
          "Step Jump and Condition defaults must be defined")
    check("newFileManager.isPatternPreloaded(nextPattern)" in sequencer and
          "canReuseCurrentPattern(nextPattern)" in sequencer,
          "queued destination changes must re-evaluate destination readiness")
    check("Do not consume the request until the File Manager can accept it" in file_manager,
          "pattern-load requests must remain queued while SD operations are busy")
    check("kColMasterLength = 3" in shift_header and
          "kColPatternChange = 4" in shift_header,
          "Shift + Pattern must expose Master Length and Pattern Change")
    check("Cond.Reset" in shift_display and "Master Len" in shift_display,
          "Shift + Pattern labels must expose the new settings")
    check("const bool stepJumpEnabled = !player.selectionMode;" in sequencer and
          "const bool conditionFxEnabled = !player.selectionMode;" in sequencer,
          "Step Jump and Condition must both remain enabled during Perform playback")
    check("const bool conditionFxEnabled = !player.selectionMode && !player.performanceMode;" not in sequencer,
          "Perform mode must not bypass Condition Pattern FX")
    check("if (stepJumpEnabled && playerRow.conditionFxResult &&" in sequencer,
          "Step Jump must be schedulable during Perform playback")
    check("if (conditionFxEnabled && !playerRow.conditionFxEvaluated)" in sequencer,
          "Condition FX must remain bypassed during Perform playback")
    check("if (!player.selectionMode && !player.breakPattern &&" in sequencer,
          "deferred Step Jump must apply in Perform mode unless a Pattern Break takes precedence")
    check("if (!player.selectionMode && playerRow.uStep == 1)" in sequencer and
          "!conditionFxEnabled || !conditionFound || playerRow.conditionFxResult" in sequencer,
          "muted-track Step Jump must remain available in Perform without enabling Condition FX")
    compile_flow_helpers(sequencer)
    print("Stage 16 Pattern Flow Control host tests passed.")
    print("Verified: Condition probability/count cycles, read-only muted Chance,")
    print("Step Jump/Condition runtime hooks, Master Length/Pattern Change, UI, and preload contracts.")


if __name__ == "__main__":
    try:
        main()
    except AssertionError as error:
        print(f"FAIL: {error}", file=sys.stderr)
        sys.exit(1)
