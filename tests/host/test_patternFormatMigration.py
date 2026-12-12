#!/usr/bin/env python3
"""Host tests for the shared v8/v9/v10 pattern metadata migration."""

from pathlib import Path
import re
import subprocess
import tempfile
import sys

ROOT = Path(__file__).resolve().parents[2]


def read(path):
    return (ROOT / path).read_text(encoding="utf-8")


def check(condition, message):
    if not condition:
        raise AssertionError(message)


def extract_balanced(source, start, label):
    brace = source.find("{", start)
    check(brace >= 0, f"missing body for {label}")
    depth = 0
    for index in range(brace, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[brace + 1:index]
    raise AssertionError(f"unterminated body for {label}")


def compile_metadata_helpers(header):
    start = header.find("// Per-pattern Master Length uses the historical Master Multiplier")
    end = header.find("#ifdef MOD_PATTERN_BPM", start)
    check(start >= 0 and end > start, "Master Length / Pattern Change helper block not found")
    helpers = header[start:end]
    source = f"""
#include <cassert>
#include <cstdint>
class Sequencer {{
public:
    struct strPattern {{
        uint8_t rezerwa1 = 0;
        uint8_t rezerwa2 = 0;
        uint8_t rezerwa3 = 0;
        uint8_t rezerwa4 = 0;
    }};
{helpers}
}};
int main() {{
    Sequencer::strPattern p{{}};
    assert(Sequencer::getPatternMasterLength(&p) == 1);
    p.rezerwa1 = 3;
    assert(Sequencer::getPatternMasterLength(&p) == 4);
    p.rezerwa1 = 7;
    assert(Sequencer::getPatternMasterLength(&p) == 8);
    p.rezerwa1 = 8;
    assert(Sequencer::getPatternMasterLength(&p) == 1);
    Sequencer::setPatternMasterLength(&p, 0);
    assert(p.rezerwa1 == 0 && Sequencer::getPatternMasterLength(&p) == 1);
    Sequencer::setPatternMasterLength(&p, 8);
    assert(p.rezerwa1 == 7 && Sequencer::getPatternMasterLength(&p) == 8);
    Sequencer::setPatternMasterLength(&p, 9);
    assert(p.rezerwa1 == 7 && Sequencer::getPatternMasterLength(&p) == 8);
    assert(Sequencer::getPatternChange(&p) == Sequencer::kPatternChangeNormal);
    Sequencer::setPatternChange(&p, Sequencer::kPatternChangeConditionReset);
    assert(p.rezerwa4 == 1);
    assert(Sequencer::getPatternChange(&p) == Sequencer::kPatternChangeConditionReset);
    p.rezerwa4 = 2;
    assert(Sequencer::getPatternChange(&p) == Sequencer::kPatternChangeNormal);
    Sequencer::setPatternChange(&p, 99);
    assert(p.rezerwa4 == 0);
    return 0;
}}
"""
    with tempfile.TemporaryDirectory() as directory:
        cpp = Path(directory) / "pattern_metadata.cpp"
        binary = Path(directory) / "pattern_metadata"
        cpp.write_text(source, encoding="utf-8")
        subprocess.run(
            ["g++", "-std=c++17", "-Wall", "-Wextra", str(cpp), "-o", str(binary)],
            check=True,
        )
        subprocess.run([str(binary)], check=True)


def main():
    structs = read("core/source/mtStructs.h")
    sequencer = read("core/source/mtSequencer.h")
    file_manager = read("core/FileManager/fileManagerPattern.cpp")
    validation = read("core/include/patternFileValidation.h")

    check(re.search("const uint8_t PATTERN_FILE_VERSION = 10;", structs) is not None,
          "pattern format must be promoted to v10")
    check("kLastSupportedPatternVersion = 10" in validation,
          "file validation must accept v10")
    check("kMasterLengthMin = 1" in sequencer and "kMasterLengthMax = 8" in sequencer,
          "Master Length range must be 1×–8×")
    check("pattern->rezerwa1" in sequencer and "pattern->rezerwa4" in sequencer,
          "Master Length and Pattern Change must use their assigned reserved bytes")
    check("kPatternChangeConditionReset = 1" in sequencer,
          "Condition Reset metadata value must be 1")
    check("sourceVersion < 7" in file_manager and "sourceVersion < 8" in file_manager and
          "sourceVersion < 10" in file_manager,
          "legacy reserved-byte ownership must remain version-gated")
    check("const uint8_t sourceVersion = pattern->header.fileStructureVersion[0]" in file_manager,
          "migration must retain the original source version while translating")
    check("pattern->rezerwa2 = 0" in file_manager and "pattern->rezerwa3 = 0" in file_manager,
          "pre-v8 files must initialize the BPM bytes")
    check("pattern->rezerwa4 = 0" in file_manager,
          "pre-v10 files must initialize Pattern Change metadata")
    check("MOD_PATTERN_BPM" not in file_manager[file_manager.find("void cFileManager::checkVersionAndTranslate"):
                                                   file_manager.find("void cFileManager::translateVolumeFx")],
          "format migration must not depend on the Pattern BPM build flag")
    check("kPatternBpmMin = 10" in sequencer and "kPatternBpmMax = 400" in sequencer,
          "existing FND-03 Pattern BPM limits must remain intact")
    check("k16TracksPatternSize = 16432" in structs and "k12TracksPatternSize = 12332" in structs,
          "pattern structure sizes must not change")
    compile_metadata_helpers(sequencer)
    print("FND-06 pattern-format migration tests passed.")
    print("Verified: v10 promotion, v7/v8/v9/v10 byte ownership, Master Length bounds,")
    print("Pattern Change normalization, BPM preservation, and unchanged structure sizes.")


if __name__ == "__main__":
    try:
        main()
    except AssertionError as error:
        print(f"FAIL: {error}", file=sys.stderr)
        sys.exit(1)
