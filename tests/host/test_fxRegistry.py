#!/usr/bin/env python3
"""Host-side source-contract tests for the Pattern FX registry with Retrigger on/off."""
from pathlib import Path
import ast
import re
import subprocess
import sys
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
    depth, in_string, escaped = 0, False, False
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


def select_feature_branch(body, retrigger=False, synth=False):
    out, stack, active = [], [], True
    for line in body.splitlines():
        item = line.strip()
        if item.startswith("#ifdef "):
            name = item.split()[1]
            enabled = (name == "MOD_RETRIGGER_FX" and retrigger) or (name == "FEATURE_SYNTH" and synth)
            stack.append((active, enabled))
            active = active and enabled
        elif item == "#else":
            parent, enabled = stack[-1]
            active = parent and not enabled
        elif item == "#endif":
            active = stack.pop()[0]
        elif active:
            out.append(line)
    check(not stack, "unbalanced conditional directives")
    return "\n".join(out)


def strings(body):
    return [ast.literal_eval(x) for x in re.findall(r'"(?:\\.|[^"\\])*"', body)]


def enum_values(source):
    body = re.search(r"enum enFxType\s*\{(.*?)\n\s*\};", source, re.S).group(1)
    body = re.sub(r"//.*|^\s*#.*$", "", body, flags=re.M)
    values, previous = {}, -1
    for item in body.split(","):
        item = item.strip()
        if not item:
            continue
        if "=" in item:
            name, expr = map(str.strip, item.split("=", 1))
            value = int(expr, 0) if re.fullmatch(r"0[xX][0-9a-fA-F]+|\d+", expr) else values[expr]
        else:
            name, value = item, previous + 1
        values[name], previous = value, value
    return values


def method(source, signature):
    start = source.find(signature)
    check(start >= 0, f"missing method {signature}")
    brace, depth, quoted, escaped = source.find("{", start), 0, False, False
    for i in range(brace, len(source)):
        ch = source[i]
        if quoted:
            if escaped:
                escaped = False
            elif ch == "\\":
                escaped = True
            elif ch == '"':
                quoted = False
        elif ch == '"':
            quoted = True
        elif ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return source[brace + 1:i]
    raise AssertionError(f"unterminated method {signature}")


def compile_mapping(ids, defs, enabled):
    count = 49 if enabled else 48
    src = f"""
#include <cassert>
#include <cstdint>
constexpr int FX_COUNT = {count};
struct InterfaceGlobals {{
 static constexpr uint8_t fxIDs[FX_COUNT] = {{{", ".join(map(str, ids))}}};
 uint8_t fxIdToName(uint8_t id) {{{method(defs, "uint8_t fxIdToName(uint8_t id)")}}}
 int16_t fxNameToId(int16_t name) {{{method(defs, "int16_t fxNameToId(int16_t name)")}}}
 uint8_t fxNameCount() {{{method(defs, "uint8_t fxNameCount()")}}}
}};
int main() {{
 InterfaceGlobals g;
 assert(g.fxNameCount() == FX_COUNT);
 for (int i=0;i<FX_COUNT;++i) assert(g.fxIdToName(g.fxNameToId(i)) == i);
 assert(g.fxIdToName(51)==45 && g.fxIdToName(52)==46);
 assert(g.fxIdToName(13)=={48 if enabled else 47});
 assert(g.fxIdToName(53)=={47 if enabled else count});
 assert(g.fxIdToName(255)==FX_COUNT);
 assert(g.fxNameToId(-1)==-1 && g.fxNameToId(-2)==-2);
 assert(g.fxNameToId(46)==52);
 assert(g.fxNameToId(47)=={53 if enabled else 13});
 assert(g.fxNameToId(48)=={13 if enabled else -2});
 assert(g.fxNameToId(49)==-2);
}}
"""
    with tempfile.TemporaryDirectory() as td:
        cpp, exe = Path(td)/"mapping.cpp", Path(td)/"mapping"
        cpp.write_text(src, encoding="utf-8")
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


def main():
    sh = read("core/source/mtSequencer.h")
    st = read("core/source/mtStructs.h")
    defs = read("core/interface/core/interfaceDefs.h")
    hints = read("core/interface/core/interfaceFxDesc.h")
    seqedit = read("core/source/mtSequencer_patternEdit.cpp")
    pe = read("core/interface/patternEditor/fPatternEdit.cpp")
    pg = read("core/interface/patternEditor/gPatternEdit.cpp")
    pop = read("core/interface/core/interfacePopups.cpp")
    proj = read("core/interface/projectEditor/fProjEdit.cpp")
    sdpaths = read("core/include/SdPaths.h")
    sdver = read("sd-card/System/version.txt").strip()
    helptext = read("sd-card/System/Text/fx_hints.txt")

    check("const uint8_t FX_MAX = 49;" in st, "FX_MAX changed unexpectedly")
    check(re.search(r"#ifdef MOD_RETRIGGER_FX\s+const uint8_t FX_COUNT = 49;\s+#else\s+const uint8_t FX_COUNT = 48;\s+#endif", st), "conditional FX_COUNT must be 49/48")
    check("const uint8_t FX_COUNT_HIDDEN_FXes = 1;" in st, "Break Pattern must remain the only hidden FX")
    check("FX_TYPE_STEP_JUMP = 51" in sh and "FX_TYPE_CONDITION = 52" in sh, "Stage 16 IDs changed")
    check(re.search(r"#ifdef MOD_RETRIGGER_FX\s+FX_TYPE_RETRIGGER\s*=\s*53\s*,\s+#endif", sh), "Retrigger ID 53 must be conditional")

    enums = enum_values(sh)
    stock = re.findall(r"FX_TYPE_[A-Z0-9_]+", initializer(defs, "static constexpr uint8_t fxIDs[FX_COUNT] ="))
    expected_stock = stock[:45]
    check(len(expected_stock) == 45, "expected 45 stable stock FX entries")
    for enabled in (False, True):
        count = 49 if enabled else 48
        ids_body = select_feature_branch(initializer(defs, "static constexpr uint8_t fxIDs[FX_COUNT] ="), enabled)
        names = re.findall(r"FX_TYPE_[A-Z0-9_]+", ids_body)
        check(names[:45] == expected_stock, "stock registry indexes 0–44 changed")
        tail = ["FX_TYPE_STEP_JUMP", "FX_TYPE_CONDITION"] + (["FX_TYPE_RETRIGGER"] if enabled else []) + ["FX_TYPE_BREAK_PATTERN"]
        check(names[45:] == tail and len(names) == count, "registry order/count mismatch")
        ids = [enums[n] for n in names]
        check(len(set(ids)) == count, "duplicate internal FX IDs")
        compile_mapping(ids, defs, enabled)

        for synth in (False, True):
            longnames = strings(select_feature_branch(initializer(defs, "static constexpr char fxNames[FX_COUNT][FX_NAME_SIZE + 4] ="), enabled, synth))
            shortnames = strings(select_feature_branch(initializer(defs, "static constexpr char fxShortNames[FX_COUNT][FX_NAME_SIZE + 4] ="), enabled, synth))
            check(len(longnames) == count and len(shortnames) == count, "FX name array count mismatch")
            expected_tail = ["Q - Step Jump", "K - Condition FX"] + (["T - Retrigger"] if enabled else []) + ["x - Break pattern"]
            expected_short = ["Step Jump", "Condition FX"] + (["Retrigger"] if enabled else []) + ["Break pattern"]
            check(longnames[45:] == expected_tail and shortnames[45:] == expected_short, "FX names do not align with IDs")

        for declaration, prefix in (
            ("static constexpr const char* ptrAllFxNames[FX_COUNT + 1] =", "fxNames"),
            ("static constexpr const char* ptrAllFxNamesShort[FX_COUNT + 1] =", "fxShortNames"),
        ):
            body = select_feature_branch(initializer(defs, declaration), enabled)
            indexes = [int(x) for x in re.findall(rf"&{prefix}\[(\d+)\]\[0\]", body)]
            check(re.search(r"^\s*rndFxName\s*,", body) and indexes == list(range(count)), "FX pointer table misaligned")

        keys = strings(select_feature_branch(initializer(hints, "constexpr const char* const fxHintKeys[FX_COUNT] ="), enabled))
        expected_keys = ["STEP_JUMP", "CONDITION"] + (["RETRIGGER"] if enabled else []) + ["BREAK_PATTERN"]
        check(len(keys) == count and keys[45:] == expected_keys, "FX help-key array misaligned")

    check("[RETRIGGER]" in helptext and "[RETRIGGER.SYNTH]" in helptext, "Retrigger help text missing")
    check(helptext.index("[STEP_JUMP]") < helptext.index("[CONDITION]") < helptext.index("[RETRIGGER]") < helptext.index("[BREAK_PATTERN]"), "help order mismatch")
    rnd = method(seqedit, "uint8_t Sequencer::generateRandomFx()")
    for name in ("NONE", "OFF", "TEMPO", "BREAK_PATTERN", "STEP_JUMP", "CONDITION", "RETRIGGER"):
        check(f"case fx.FX_TYPE_{name}" in rnd, f"Random FX must exclude {name}")
    check("FX_COUNT - FX_COUNT_HIDDEN_FXes - 1" in seqedit, "FX cycling must use dynamic visible bounds")
    check("clamp<int>(interfaceGlobals.fxNameToId(name), 0, 47)" not in seqedit, "hard-coded FX cycling bound remains")
    check("mtProject.values.lastUsedFx >= FX_COUNT - FX_COUNT_HIDDEN_FXes" in proj, "project load hidden-FX guard missing")
    check("newValue < FX_COUNT - FX_COUNT_HIDDEN_FXes" in pe and "previousFx < FX_COUNT - FX_COUNT_HIDDEN_FXes" in pe, "Pattern Editor previous-FX guards missing")
    check("pad >= FX_COUNT - FX_COUNT_HIDDEN_FXes" in pe and "show_fx >= FX_COUNT - FX_COUNT_HIDDEN_FXes" in pe, "Pattern Editor selectable bounds missing")
    check("show_fx < FX_COUNT - FX_COUNT_HIDDEN_FXes" in pop and "FX_COUNT - FX_COUNT_HIDDEN_FXes" in pop, "FX popup bounds missing")
    check("type_temp >= FX_COUNT" in pg and "FX_COUNT + 1 - FX_COUNT_HIDDEN_FXes" in pg, "Pattern Editor title/list bounds missing")
    check("fxIDs[previousFx]" in pe and pe.count("previousFx >= FX_COUNT - FX_COUNT_HIDDEN_FXes") >= 2, "previous-FX array guards missing")
    check("if (fxType < -1)" in seqedit, "invalid positive FX indexes must not become Random FX")
    version = re.search(r"kExpectedSdContentVersion\s*=\s*(\d+)", sdpaths)
    check(version and version.group(1) == sdver == "20261212", "SD content versions are not synchronized")
    print("Pattern FX registry tests passed with Retrigger enabled and disabled.")


if __name__ == "__main__":
    try:
        main()
    except AssertionError as error:
        print(f"FAIL: {error}", file=sys.stderr)
        sys.exit(1)
