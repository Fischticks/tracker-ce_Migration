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


def select_feature_branch(body, feature_enabled):
    lines = body.splitlines()
    out = []
    active = True
    stack = []
    for line in lines:
        stripped = line.strip()
        if stripped.startswith("#ifdef "):
            condition = stripped.split()[1] == "FEATURE_SYNTH" and feature_enabled
            stack.append((active, condition))
            active = active and condition
        elif stripped == "#else":
            parent, condition = stack[-1]
            active = parent and not condition
        elif stripped == "#endif":
            parent, _ = stack.pop()
            active = parent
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


def compile_registry_contract(ids, defs_source):
    # Compile the actual conversion/count method bodies extracted from
    # InterfaceGlobals, not a second hand-written implementation of them.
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
                elif ch == "\\\\":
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

    id_to_name = method_body("uint8_t fxIdToName(uint8_t id)")
    name_to_id = method_body("int16_t fxNameToId(int16_t name)")
    name_count = method_body("uint8_t fxNameCount()")
    source = f"""
#include <cassert>
#include <cstdint>
constexpr int FX_COUNT = 48;
constexpr int FX_COUNT_HIDDEN_FXes = 1;
struct InterfaceGlobals {{
    static constexpr uint8_t fxIDs[FX_COUNT] = {{{", ".join(str(value) for value in ids)}}};
    uint8_t fxIdToName(uint8_t id) {{{id_to_name}}}
    int16_t fxNameToId(int16_t name) {{{name_to_id}}}
    uint8_t fxNameCount() {{{name_count}}}
}};
static_assert(FX_COUNT == 48);
static_assert(FX_COUNT_HIDDEN_FXes == 1);
int main() {{
    InterfaceGlobals globals;
    assert(globals.fxNameCount() == FX_COUNT);
    for (int i = 0; i < FX_COUNT; ++i) {{
        assert(globals.fxIdToName(globals.fxNameToId(i)) == i);
    }}
    assert(globals.fxIdToName(51) == 45);
    assert(globals.fxIdToName(52) == 46);
    assert(globals.fxIdToName(13) == 47);
    assert(globals.fxIdToName(250) == FX_COUNT);
    assert(globals.fxIdToName(255) == FX_COUNT);
    assert(globals.fxNameToId(-1) == -1);
    assert(globals.fxNameToId(-2) == -2);
    assert(globals.fxNameToId(46) == 52);
    assert(globals.fxNameToId(47) == 13);
    assert(globals.fxNameToId(48) == -2);
    assert(globals.fxNameToId(49) == -2);
    assert(globals.fxNameToId(32767) == -2);
    return 0;
}}
"""
    with tempfile.TemporaryDirectory() as temp_dir:
        cpp = Path(temp_dir) / "fx_registry_contract.cpp"
        cpp.write_text(source, encoding="utf-8")
        for flag in ([], ["-DMOD_RETRIGGER_FX"]):
            binary = Path(temp_dir) / ("fx_registry_flag_on" if flag else "fx_registry_flag_off")
            subprocess.run(
                ["g++", "-std=c++17", "-Wall", "-Wextra", *flag, str(cpp), "-o", str(binary)],
                check=True,
            )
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

    # Count is independent of MOD_RETRIGGER_FX; Retrigger is reserved only.
    check(re.search(r"const\s+uint8_t\s+FX_COUNT\s*=\s*48\s*;", structs_h),
          "FX_COUNT must be 48 in both Retrigger flag configurations")
    check(re.search(r"const\s+uint8_t\s+FX_COUNT_HIDDEN_FXes\s*=\s*1\s*;", structs_h),
          "exactly one final FX must remain hidden")
    check("FX_TYPE_STEP_JUMP = 51" in sequencer_h, "Step Jump ID must be 51")
    check("FX_TYPE_CONDITION = 52" in sequencer_h, "Condition ID must be 52")
    check(re.search(r"#ifdef MOD_RETRIGGER_FX\s+FX_TYPE_RETRIGGER\s*=\s*53\s*,\s+#endif", sequencer_h),
          "Retrigger ID 53 must be reserved only under MOD_RETRIGGER_FX")

    enum_values = parse_fx_enum(sequencer_h)
    ids_body = initializer(defs_h, "static constexpr uint8_t fxIDs[FX_COUNT] =")
    id_names = re.findall(r"FX_TYPE_[A-Z0-9_]+", ids_body)
    check(len(id_names) == 48, f"fxIDs must contain 48 entries, found {len(id_names)}")
    check(all(name in enum_values for name in id_names), "fxIDs references an unknown enum value")
    ids = [enum_values[name] for name in id_names]
    check(len(set(ids)) == len(ids), "visible registry contains duplicate internal IDs")
    check(ids[45] == 51 and ids[46] == 52 and ids[47] == 13,
          "indexes 45/46/47 must be Step Jump/Condition/hidden Break Pattern")
    compile_registry_contract(ids, defs_h)
    check(id_names[:45] == [
        "FX_TYPE_NONE", "FX_TYPE_OFF", "FX_TYPE_VOLUME", "FX_TYPE_PANNING",
        "FX_TYPE_MICROTUNING", "FX_TYPE_GLIDE", "FX_TYPE_TEMPO", "FX_TYPE_SWING",
        "FX_TYPE_MICROMOVE", "FX_TYPE_GATE_LENGTH", "FX_TYPE_CHANCE", "FX_TYPE_ROLL",
        "FX_TYPE_ARP", "FX_TYPE_RANDOM_NOTE", "FX_TYPE_RANDOM_INSTRUMENT",
        "FX_TYPE_RANDOM_VALUE", "FX_TYPE_RANDOM_VOLUME", "FX_TYPE_REVERSE_PLAYBACK",
        "FX_TYPE_POSITION", "FX_TYPE_SAMPLE_SLICE", "FX_TYPE_VOLUME_LFO",
        "FX_TYPE_PANNING_LFO", "FX_TYPE_FILTER_LFO", "FX_TYPE_POSITION_LFO",
        "FX_TYPE_FINETUNE_LFO", "FX_TYPE_OVERDRIVE", "FX_TYPE_FILTER_LOWPASS",
        "FX_TYPE_FILTER_BANDPASS", "FX_TYPE_FILTER_HIGHPASS", "FX_TYPE_DELAY_SEND",
        "FX_TYPE_REVERB_SEND", "FX_TYPE_BIT_DEPTH", "FX_TYPE_TUNE", "FX_TYPE_SLIDE_UP",
        "FX_TYPE_SLIDE_DOWN", "FX_TYPE_AMP_ENV", "FX_TYPE_FILTER_ENV",
        "FX_TYPE_GRANULAR_LENGTH", "FX_TYPE_SEND_CC_A", "FX_TYPE_SEND_CC_B",
        "FX_TYPE_SEND_CC_C", "FX_TYPE_SEND_CC_D", "FX_TYPE_SEND_CC_E",
        "FX_TYPE_SEND_CC_F", "FX_TYPE_MIDI_CHORD"
    ], "stock visible registry indexes 0–44 changed")

    # Verify long/short names under both FEATURE_SYNTH preprocessor branches.
    for synth_enabled in (False, True):
        long_body = select_feature_branch(initializer(defs_h, "static constexpr char fxNames[FX_COUNT][FX_NAME_SIZE + 4] ="),
                                          synth_enabled)
        short_body = select_feature_branch(initializer(defs_h, "static constexpr char fxShortNames[FX_COUNT][FX_NAME_SIZE + 4] ="),
                                           synth_enabled)
        long_names = string_entries(long_body)
        short_names = string_entries(short_body)
        check(len(long_names) == 48, f"long-name array has {len(long_names)} entries")
        check(len(short_names) == 48, f"short-name array has {len(short_names)} entries")
        check(long_names[45:48] == ["Q - Step Jump", "K - Condition FX", "x - Break pattern"],
              "long-name tail is not aligned with the visible registry")
        check(short_names[45:48] == ["Step Jump", "Condition FX", "Break pattern"],
              "short-name tail is not aligned with the visible registry")
        check(not any("Retrigger" in value for value in long_names + short_names),
              "Retrigger must not be exposed in FND-05")

    # Pointer tables retain Random FX at zero and exactly mirror indexes 0–47.
    for declaration, prefix in (
        ("static constexpr const char* ptrAllFxNames[FX_COUNT + 1] =", "fxNames"),
        ("static constexpr const char* ptrAllFxNamesShort[FX_COUNT + 1] =", "fxShortNames"),
    ):
        body = initializer(defs_h, declaration)
        check(re.search(r"^\s*rndFxName\s*,", body), f"{prefix} pointer table lost Random FX at index 0")
        indexes = [int(value) for value in re.findall(rf"&{prefix}\[(\d+)\]\[0\]", body)]
        check(indexes == list(range(48)), f"{prefix} pointer table is not a 0–47 sequence")

    # Ordered SD help keys match the visible registry and omit Retrigger.
    key_body = initializer(hints_h, "constexpr const char* const fxHintKeys[FX_COUNT] =")
    keys = string_entries(key_body)
    check(len(keys) == 48, f"fxHintKeys must contain 48 entries, found {len(keys)}")
    check(keys[45:48] == ["STEP_JUMP", "CONDITION", "BREAK_PATTERN"],
          "FX help keys do not match the visible registry tail")
    check("RETRIGGER" not in keys, "Retrigger help key must remain absent until Stage 17")
    check("[STEP_JUMP]" in help_text and "[CONDITION]" in help_text,
          "new help sections are missing")
    check("[RETRIGGER]" not in help_text, "Retrigger help section must remain deferred")
    check(help_text.index("[STEP_JUMP]") < help_text.index("[CONDITION]") < help_text.index("[BREAK_PATTERN]"),
          "help section order does not match the visible registry")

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
                     "FX_TYPE_BREAK_PATTERN", "FX_TYPE_STEP_JUMP", "FX_TYPE_CONDITION"):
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
    print("Verified: 48-entry registry, stable stock mapping, name/pointer/key alignment,")
    print("conversion sentinels, random-fill exclusions, selectable bounds, and SD versioning.")


if __name__ == "__main__":
    try:
        main()
    except AssertionError as error:
        print(f"FAIL: {error}", file=sys.stderr)
        sys.exit(1)
