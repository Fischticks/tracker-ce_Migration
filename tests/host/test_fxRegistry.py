#!/usr/bin/env python3
"""Host-side source-contract regression checks for the Pattern FX registry.

This deliberately parses the firmware declarations instead of maintaining a
second registry definition. It checks the actual source arrays, enum values,
help keys, selection guards, and packaged SD version used by the firmware.
"""
from pathlib import Path
import ast
import re
import sys
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def read(path):
    return (ROOT / path).read_text(encoding="utf-8")


def check(condition, message):
    if not condition:
        raise AssertionError(message)


def initializer(source, declaration):
    start = source.find(declaration)
    check(start >= 0, f"missing declaration: {declaration}")
    brace = source.find("{", start)
    check(brace >= 0, f"missing initializer brace: {declaration}")
    depth = 0
    in_string = False
    escaped = False
    for i in range(brace, len(source)):
        ch = source[i]
        if in_string:
            if escaped:
                escaped = False
            elif ch == "\\":
                escaped = True
            elif ch == '"':
                in_string = False
            continue
        if ch == '"':
            in_string = True
        elif ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return source[brace + 1:i]
    raise AssertionError(f"unterminated initializer: {declaration}")


def select_feature_branch(body, retrigger_enabled=False, synth_enabled=False):
    out, active, stack = [], True, []
    for line in body.splitlines():
        stripped = line.strip()
        if stripped.startswith("#ifdef "):
            name = stripped.split()[1]
            condition = (name == "FEATURE_SYNTH" and synth_enabled) or (
                name == "MOD_RETRIGGER_FX" and retrigger_enabled
            )
            stack.append((active, condition))
            active = active and condition
        elif stripped == "#else":
            parent, condition = stack[-1]
            active = parent and not condition
        elif stripped == "#endif":
            active = stack.pop()[0]
        elif active:
            out.append(line)
    return "\n".join(out)



def string_entries(body):
    return [ast.literal_eval(token) for token in re.findall(r'"(?:\\.|[^"\\])*"', body)]


def parse_fx_enum(source):
    match = re.search(r"enum enFxType\s*\{(.*?)\n\s*\};", source, re.S)
    check(match is not None, "FX enum not found")
    body = re.sub(r"//.*", "", match.group(1))
    body = re.sub(r"^\s*#(?:if|ifdef|ifndef|else|endif).*?$", "", body, flags=re.M)
    values = {}
    previous = -1
    for item in body.split(","):
        item = item.strip()
        if not item:
            continue
        if "=" in item:
            name, expression = [part.strip() for part in item.split("=", 1)]
            if expression.isdigit():
                value = int(expression)
            else:
                check(expression in values, f"unresolved enum alias {name} = {expression}")
                value = values[expression]
        else:
            name = item
            value = previous + 1
        values[name] = value
        previous = value
    return values


def compile_registry_contract(ids, defs_source, retrigger_enabled):
    def method_body(signature):
        start = defs_source.find(signature)
        check(start >= 0, f"missing method: {signature}")
        brace = defs_source.find("{", start)
        check(brace >= 0, f"missing method body: {signature}")
        depth = 0
        in_string = False
        escaped = False
        for i in range(brace, len(defs_source)):
            ch = defs_source[i]
            if in_string:
                if escaped:
                    escaped = False
                elif ch == "\\":
                    escaped = True
                elif ch == '"':
                    in_string = False
                continue
            if ch == '"':
                in_string = True
            elif ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
                if depth == 0:
                    return defs_source[brace + 1:i]
        raise AssertionError(f"unterminated method body: {signature}")

    count = 49 if retrigger_enabled else 48
    id_to_name = method_body("uint8_t fxIdToName(uint8_t id)")
    name_to_id = method_body("int16_t fxNameToId(int16_t name)")
    name_count = method_body("uint8_t fxNameCount()")
    source = f"""
#include <cassert>
#include <cstdint>
constexpr int FX_COUNT = {count};
constexpr int FX_COUNT_HIDDEN_FXes = 1;
struct InterfaceGlobals {{
    static constexpr uint8_t fxIDs[FX_COUNT] = {{{", ".join(str(value) for value in ids)}}};
    uint8_t fxIdToName(uint8_t id) {{{id_to_name}}}
    int16_t fxNameToId(int16_t name) {{{name_to_id}}}
    uint8_t fxNameCount() {{{name_count}}}
}};
static_assert(FX_COUNT == {count});
static_assert(FX_COUNT_HIDDEN_FXes == 1);
int main() {{
    InterfaceGlobals globals;
    assert(globals.fxNameCount() == FX_COUNT);
    for (int i = 0; i < FX_COUNT; ++i)
        assert(globals.fxIdToName(globals.fxNameToId(i)) == i);
    assert(globals.fxIdToName(51) == 10 && globals.fxIdToName(52) == 9);
    assert(globals.fxIdToName(13) == {count - 1});
    assert(globals.fxIdToName(53) == {12 if retrigger_enabled else "FX_COUNT"});
    assert(globals.fxIdToName(250) == FX_COUNT && globals.fxIdToName(255) == FX_COUNT);
    assert(globals.fxNameToId(-1) == -1 && globals.fxNameToId(-2) == -2);
    assert(globals.fxNameToId(9) == 52 && globals.fxNameToId(10) == 51);
    assert(globals.fxNameToId(12) == {53 if retrigger_enabled else 21});
    assert(globals.fxNameToId({count - 1}) == 13);
    assert(globals.fxNameToId({count}) == -2 && globals.fxNameToId(32767) == -2);
    return 0;
}}
"""
    with tempfile.TemporaryDirectory() as temp_dir:
        cpp = Path(temp_dir) / "fx_registry_contract.cpp"
        cpp.write_text(source, encoding="utf-8")
        binary = Path(temp_dir) / "fx_registry_contract"
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", str(cpp), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)



def main():
    sequencer_h = read("core/source/mtSequencer.h")
    structs_h = read("core/source/mtStructs.h")
    defs_h = read("core/interface/core/interfaceDefs.h")
    hints_h = read("core/interface/core/interfaceFxDesc.h")
    seq_edit = read("core/source/mtSequencer_patternEdit.cpp")
    pattern_edit = read("core/interface/patternEditor/fPatternEdit.cpp")
    pattern_gui = read("core/interface/patternEditor/gPatternEdit.cpp")
    popups = read("core/interface/core/interfacePopups.cpp")
    project_edit = read("core/interface/projectEditor/fProjEdit.cpp")
    sd_paths = read("core/include/SdPaths.h")
    sd_version = read("sd-card/System/version.txt").strip()
    help_text = read("sd-card/System/Text/fx_hints.txt")
    custom_mk = read("custom-firmware.mk")
    instrument_editor = read("core/interface/instrumentEditor/fIinstrEdit.cpp")

    # Registry count, enum, and ordered IDs are conditional on the feature flag.
    check("const uint8_t FX_MAX = 49;" in structs_h, "FX_MAX must remain 49")
    check(re.search(r"#ifdef MOD_RETRIGGER_FX\s+const uint8_t FX_COUNT\s*=\s*49;\s+#else\s+const uint8_t FX_COUNT\s*=\s*48;\s+#endif", structs_h),
          "FX_COUNT must be 49 with Retrigger and 48 without it")
    check(re.search(r"const\s+uint8_t\s+FX_COUNT_HIDDEN_FXes\s*=\s*1\s*;", structs_h),
          "exactly one final FX must remain hidden")
    check("FX_TYPE_STEP_JUMP = 51" in sequencer_h, "Step Jump ID must be 51")
    check("FX_TYPE_CONDITION = 52" in sequencer_h, "Condition ID must be 52")
    check("-DMOD_RETRIGGER_FX" in custom_mk, "Retrigger must remain enabled by default")
    check(re.search(r"#ifdef MOD_RETRIGGER_FX\s+FX_TYPE_RETRIGGER\s*=\s*53\s*,\s+#endif", sequencer_h),
          "Retrigger ID 53 must be reserved only under MOD_RETRIGGER_FX")

    expected_ids = [
        "FX_TYPE_NONE", "FX_TYPE_OFF", "FX_TYPE_VOLUME", "FX_TYPE_MICROMOVE",
        "FX_TYPE_TUNE", "FX_TYPE_MICROTUNING", "FX_TYPE_GLIDE", "FX_TYPE_GATE_LENGTH",
        "FX_TYPE_CHANCE", "FX_TYPE_CONDITION", "FX_TYPE_STEP_JUMP", "FX_TYPE_ROLL",
        "FX_TYPE_RETRIGGER", "FX_TYPE_ARP", "FX_TYPE_MIDI_CHORD", "FX_TYPE_POSITION",
        "FX_TYPE_SAMPLE_SLICE", "FX_TYPE_GRANULAR_LENGTH", "FX_TYPE_PANNING",
        "FX_TYPE_REVERB_SEND", "FX_TYPE_DELAY_SEND", "FX_TYPE_SLIDE_UP", "FX_TYPE_SLIDE_DOWN",
        "FX_TYPE_RANDOM_NOTE", "FX_TYPE_RANDOM_INSTRUMENT", "FX_TYPE_RANDOM_VALUE",
        "FX_TYPE_RANDOM_VOLUME", "FX_TYPE_REVERSE_PLAYBACK", "FX_TYPE_FILTER_LOWPASS",
        "FX_TYPE_FILTER_BANDPASS", "FX_TYPE_FILTER_HIGHPASS", "FX_TYPE_VOLUME_LFO",
        "FX_TYPE_PANNING_LFO", "FX_TYPE_FILTER_LFO", "FX_TYPE_POSITION_LFO",
        "FX_TYPE_FINETUNE_LFO", "FX_TYPE_AMP_ENV", "FX_TYPE_FILTER_ENV",
        "FX_TYPE_OVERDRIVE", "FX_TYPE_BIT_DEPTH", "FX_TYPE_TEMPO", "FX_TYPE_SWING",
        "FX_TYPE_SEND_CC_A", "FX_TYPE_SEND_CC_B", "FX_TYPE_SEND_CC_C", "FX_TYPE_SEND_CC_D",
        "FX_TYPE_SEND_CC_E", "FX_TYPE_SEND_CC_F", "FX_TYPE_BREAK_PATTERN"
    ]
    enum_values = parse_fx_enum(sequencer_h)
    for retrigger_enabled in (False, True):
        count = 49 if retrigger_enabled else 48
        ids_body = select_feature_branch(initializer(defs_h, "static constexpr uint8_t fxIDs[FX_COUNT] ="),
                                          retrigger_enabled)
        id_names = re.findall(r"FX_TYPE_[A-Z0-9_]+", ids_body)
        expected = expected_ids.copy()
        if not retrigger_enabled:
            expected.remove("FX_TYPE_RETRIGGER")
        check(len(id_names) == count, f"fxIDs must contain {count} entries, found {len(id_names)}")
        check(id_names == expected, "visible FX registry does not match the accepted owner order")
        check(all(name in enum_values for name in id_names), "fxIDs references an unknown enum value")
        ids = [enum_values[name] for name in id_names]
        check(len(set(ids)) == len(ids), "visible registry contains duplicate internal IDs")
        compile_registry_contract(ids, defs_h, retrigger_enabled)

        # Verify long/short names under both FEATURE_SYNTH preprocessor branches.
        for synth_enabled in (False, True):
            long_body = select_feature_branch(
                initializer(defs_h, "static constexpr char fxNames[FX_COUNT][FX_NAME_SIZE + 4] ="),
                retrigger_enabled, synth_enabled)
            short_body = select_feature_branch(
                initializer(defs_h, "static constexpr char fxShortNames[FX_COUNT][FX_NAME_SIZE + 4] ="),
                retrigger_enabled, synth_enabled)
            long_names, short_names = string_entries(long_body), string_entries(short_body)
            check(len(long_names) == count and len(short_names) == count, "FX name array count mismatch")
            expected_long = [
                "- - None", "! - Off", "V - Volume/Velocity", "m - Micro-move", "U - Tune",
                "M - Micro-tune/Pitchbend", "G - Glide", "q - Gate Length", "C - Chance",
                "K - Condition FX", "Q - Step Jump", "R - Roll"
            ]
            if retrigger_enabled:
                expected_long.append("T - Retrigger")
            expected_long += [
                "A - Arp", "0 - MIDI Chord", "p - Position", "S - Slice", "z - Granular Length",
                "P - Panning", "t - Reverb Send", "s - Delay Send", "F - Slide up", "J - Slide down",
                "n - Random Note", "i - Random Instrument", "x - Random FX value", "v - Random Volume",
                "r - Reverse Sample Playback", "L - Low-pass", "B - Band-pass", "H - High-pass",
                "g - Volume LFO", "h - Panning LFO", "j - Filter LFO", "k - Position LFO",
                "l - Finetune LFO", "w - WT Volume Env", "y - WT Filter Env", "D - Overdrive",
                "E - Bit Depth", "T - Tempo", "I - Swing"
            ]
            expected_long += ([f"{letter.lower()} - CC {letter} / MACRO {i}" for i, letter in enumerate("ABCDEF", 1)]
                              if synth_enabled else [f"{letter.lower()} - CC {letter}" for letter in "ABCDEF"])
            expected_long.append("x - Break pattern")
            expected_short = [
                "None", "Off", "Volume", "Micro-move", "Tune", "Micro-tune", "Glide", "Gate Length",
                "Chance", "Condition FX", "Step Jump", "Roll"
            ]
            if retrigger_enabled:
                expected_short.append("Retrigger")
            expected_short += [
                "Arp", "MIDI Chord", "Position", "Slice", "Gran Length", "Panning", "Reverb Send",
                "Delay Send", "Slide up", "Slide down", "Rnd Note", "Rnd Instrument", "Rnd FX value",
                "Rnd Volume", "Rev Playback", "Low-pass", "Band-pass", "High-pass", "Vol LFO", "Pan LFO",
                "Filt LFO", "Pos LFO", "F.tune LFO", "WT Vol Env", "WT Filt Env", "Overdrive", "Bit Depth",
                "Tempo", "Swing"
            ]
            expected_short += ([f"CC {letter} / MACRO {i}" for i, letter in enumerate("ABCDEF", 1)]
                               if synth_enabled else [f"CC {letter}" for letter in "ABCDEF"])
            expected_short.append("Break pattern")
            check(long_names == expected_long and short_names == expected_short,
                  "FX name arrays are not aligned with the accepted owner order")

        # Pointer tables retain Random FX at zero and mirror the selected registry.
        for declaration, prefix in (
            ("static constexpr const char* ptrAllFxNames[FX_COUNT + 1] =", "fxNames"),
            ("static constexpr const char* ptrAllFxNamesShort[FX_COUNT + 1] =", "fxShortNames"),
        ):
            body = select_feature_branch(initializer(defs_h, declaration), retrigger_enabled)
            check(re.search(r"^\s*rndFxName\s*,", body), f"{prefix} pointer table lost Random FX at index 0")
            indexes = [int(value) for value in re.findall(rf"&{prefix}\[(\d+)\]\[0\]", body)]
            check(indexes == list(range(count)), f"{prefix} pointer table is not aligned to 0–{count-1}")

        key_body = select_feature_branch(
            initializer(hints_h, "constexpr const char* const fxHintKeys[FX_COUNT] ="),
            retrigger_enabled)
        keys = string_entries(key_body)
        expected_keys = [name.removeprefix("FX_TYPE_") for name in expected]
        check(len(keys) == count and keys == expected_keys,
              "FX help keys do not match the accepted visible registry order")
        check(("RETRIGGER" in keys) == retrigger_enabled, "Retrigger help key does not follow the feature flag")

    check("[RETRIGGER]" in help_text and "[RETRIGGER.SYNTH]" in help_text,
          "Retrigger help sections are missing")
    check(all(section in help_text for section in
              ("[CONDITION]", "[STEP_JUMP]", "[RETRIGGER]", "[BREAK_PATTERN]")),
          "one or more Pattern FX help sections are missing")

    # Tune's expanded Semitone/Cents Delete action resets the pair to +1.00 st.
    default_handler = re.search(
        r"void cInstrumentEditor::setDefaultValue\(uint8_t place\)(.*?)\n}\n\nstatic void functEffectSelectReverb",
        instrument_editor, re.S)
    check(default_handler is not None, "setDefaultValue handler not found")
    delete_case = re.search(r"case 16:\s*\{(.*?)\n\s*case 30:", default_handler.group(1), re.S)
    check(delete_case is not None, "expanded Tune Delete handler not found")
    delete_body = delete_case.group(1)
    check("pitchModSemitones = 0;" in delete_body and "pitchModCents = 100;" in delete_body,
          "Delete must restore Semitone 0 / Cents 100 as a pair")
    check("pitchModSemitones != 0" in delete_body and "pitchModCents != 100" in delete_body,
          "pair reset must detect changes to either pitch component")
    check("setRefreshBit(FINETUNE_MASK)" in delete_body and
          "setInstrumentStructChanged(mtProject.values.lastUsedInstrument)" in delete_body,
          "pair reset must refresh finetune processing and mark the instrument changed")

    # Conversion sentinels: FX_COUNT is an index sentinel; -1 remains Random FX.
    fx_id_to_name = re.search(r"uint8_t fxIdToName\(uint8_t id\)(.*?)\n    }", defs_h, re.S)
    fx_name_to_id = re.search(r"int16_t fxNameToId\(int16_t name\)(.*?)\n    }", defs_h, re.S)
    fx_name_count = re.search(r"uint8_t fxNameCount\(\)(.*?)\n    }", defs_h, re.S)
    check(fx_id_to_name and "return FX_COUNT;" in fx_id_to_name.group(1),
          "unknown internal IDs must return FX_COUNT")
    check(fx_name_to_id and "return -2;" in fx_name_to_id.group(1) and "return name;" in fx_name_to_id.group(1),
          "invalid positive indexes must be distinct from the preserved negative Random FX sentinel")
    check(fx_name_count and "return FX_COUNT;" in fx_name_count.group(1),
          "fxNameCount must return the fixed registry count")

    random_fn = re.search(r"uint8_t Sequencer::generateRandomFx\(\)(.*?)\n}", seq_edit, re.S)
    check(random_fn and "interfaceGlobals.fxIDs[visibleIndex]" in random_fn.group(1),
          "Random FX candidates must be built from visible registry IDs")
    for excluded in ("FX_TYPE_NONE", "FX_TYPE_OFF", "FX_TYPE_TEMPO",
                     "FX_TYPE_BREAK_PATTERN", "FX_TYPE_STEP_JUMP", "FX_TYPE_CONDITION",
                     "FX_TYPE_RETRIGGER"):
        check(f"case fx.{excluded}" in random_fn.group(1), f"Random FX must exclude {excluded}")
    check("FX_COUNT - FX_COUNT_HIDDEN_FXes - 1" in seq_edit,
          "FX cycling must use the last selectable visible index")
    check("clamp<int>(interfaceGlobals.fxNameToId(name), 0, 47)" not in seq_edit,
          "hard-coded FX cycling maximum 47 remains")

    # Previous-FX persistence and every visible selection surface exclude the hidden tail.
    check("mtProject.values.lastUsedFx >= FX_COUNT - FX_COUNT_HIDDEN_FXes" in project_edit,
          "project load must reject hidden/out-of-range lastUsedFx")
    check("newValue < FX_COUNT - FX_COUNT_HIDDEN_FXes" in pattern_edit and
          "previousFx < FX_COUNT - FX_COUNT_HIDDEN_FXes" in pattern_edit,
          "Pattern Editor previous-FX getter/setter must validate persisted indexes")
    check("pad >= FX_COUNT - FX_COUNT_HIDDEN_FXes" in pattern_edit,
          "pad selection must exclude hidden Break Pattern")
    check("show_fx >= FX_COUNT - FX_COUNT_HIDDEN_FXes" in pattern_edit,
          "Pattern Editor FX type pad highlighting must exclude hidden Break Pattern")
    check("show_fx < FX_COUNT - FX_COUNT_HIDDEN_FXes" in popups,
          "FX popup pad highlighting must exclude hidden Break Pattern")
    check("type_temp >= FX_COUNT" in pattern_gui and
          "lastUsedFx < FX_COUNT - FX_COUNT_HIDDEN_FXes" in pattern_gui,
          "Pattern Editor title-bar fallback uses incorrect FX bounds")
    check("FX_COUNT + 1 - FX_COUNT_HIDDEN_FXes" in pattern_gui,
          "fill list must retain Random FX plus selectable entries")
    check("FX_COUNT - FX_COUNT_HIDDEN_FXes" in popups,
          "FX popup must use selectable registry count")
    check("fxIDs[previousFx]" in pattern_edit and pattern_edit.count("previousFx >= FX_COUNT - FX_COUNT_HIDDEN_FXes") >= 2,
          "direct previous-FX array accesses must be guarded")

    # Invalid positive visible indexes must not be interpreted as Random FX.
    check(seq_edit.count("if (fxType < -1)") == 2,
          "both FX fill paths must reject invalid positive-index conversions")

    # Packaged and expected SD versions must stay synchronized.
    version_match = re.search(r"kExpectedSdContentVersion\s*=\s*(\d+)", sd_paths)
    check(version_match is not None, "expected SD content version not found")
    check(version_match.group(1) == sd_version == "20261212",
          "expected and packaged SD content versions must both be 20261212")

    print("FND-05 FX registry source-contract checks passed.")
    print("Verified: 48 selectable effects plus hidden Break Pattern; 49 entries with Retrigger,")
    print("48 entries without Retrigger; stable IDs, name/pointer/key alignment,")
    print("conversion sentinels, random-fill exclusions, selectable bounds, and SD versioning.")


if __name__ == "__main__":
    try:
        main()
    except AssertionError as error:
        print(f"FAIL: {error}", file=sys.stderr)
        sys.exit(1)
