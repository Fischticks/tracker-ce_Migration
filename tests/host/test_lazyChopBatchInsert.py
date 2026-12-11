#!/usr/bin/env python3
"""Compile and run the exact insertSlicesAtPositions() body from mtSliceManager.cpp."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "core/source/mtSliceManager.cpp"
SIGNATURE = "uint8_t mtSliceManager::insertSlicesAtPositions("

def extract_function(source: str) -> str:
    start = source.find(SIGNATURE)
    if start < 0:
        raise RuntimeError(f"Could not find {SIGNATURE!r} in {SOURCE}")
    opening = source.find("{", start)
    if opening < 0:
        raise RuntimeError("Function opening brace not found")
    depth, state, quote, escaped, i = 0, "code", "", False, opening
    while i < len(source):
        ch = source[i]
        nxt = source[i + 1] if i + 1 < len(source) else ""
        if state == "line_comment":
            if ch == "\n":
                state = "code"
        elif state == "block_comment":
            if ch == "*" and nxt == "/":
                state = "code"
                i += 1
        elif state == "string":
            if escaped:
                escaped = False
            elif ch == "\\":
                escaped = True
            elif ch == quote:
                state = "code"
        else:
            if ch == "/" and nxt == "/":
                state = "line_comment"
                i += 1
            elif ch == "/" and nxt == "*":
                state = "block_comment"
                i += 1
            elif ch in ('"', "'"):
                state, quote = "string", ch
            elif ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
                if depth == 0:
                    return source[start:i + 1]
        i += 1
    raise RuntimeError("Unbalanced function body")

HARNESS = r"""
#include <cstdint>
#include <cstdio>
#include <cstring>
constexpr uint16_t MAX_16BIT = 65535;
constexpr uint8_t MAX_SLICE_NUMBER = 48;
struct strInstrument {
    uint16_t slices[MAX_SLICE_NUMBER]{};
    uint8_t sliceNumber = 0;
    uint8_t selectedSlice = 0;
};
class mtSliceManager {
public:
    uint8_t insertSlicesAtPositions(strInstrument* instr, const uint16_t* positions, uint8_t count);
};
#define CHECK(expr) do { ++checks; if (!(expr)) { ++failures; std::printf("FAIL line %d: %s\\n", __LINE__, #expr); } } while (0)
static int checks = 0;
static int failures = 0;
void reset(strInstrument& x) { std::memset(&x, 0, sizeof(x)); }
void setExisting(strInstrument& x, const uint16_t* p, uint8_t n, uint8_t selected=0) {
    reset(x); x.sliceNumber=n; x.selectedSlice=selected;
    for (uint8_t i=0;i<n;i++) x.slices[i]=p[i];
}
int main() {
    mtSliceManager manager;
    strInstrument x{};

    { const uint16_t p[]={300,100,200}; reset(x);
      CHECK(manager.insertSlicesAtPositions(&x,p,3)==3);
      CHECK(x.sliceNumber==4 && x.slices[0]==0 && x.slices[1]==100 && x.slices[2]==200 && x.slices[3]==300);
      CHECK(x.selectedSlice==3); }

    { const uint16_t old[]={0,100,300}; const uint16_t p[]={400,200,100,200,65535};
      setExisting(x,old,3,1);
      CHECK(manager.insertSlicesAtPositions(&x,p,5)==2);
      CHECK(x.sliceNumber==5 && x.slices[0]==0 && x.slices[1]==100 && x.slices[2]==200 &&
            x.slices[3]==300 && x.slices[4]==400);
      CHECK(x.selectedSlice==4); }

    { const uint16_t p[]={101,100}; const uint16_t old[]={0}; setExisting(x,old,1);
      CHECK(manager.insertSlicesAtPositions(&x,p,2)==2);
      CHECK(x.sliceNumber==3 && x.slices[1]==100 && x.slices[2]==101); }

    { reset(x); x.selectedSlice=7; for (uint8_t i=0;i<MAX_SLICE_NUMBER;i++) x.slices[i]=0xABCD;
      const uint16_t p[]={65535};
      CHECK(manager.insertSlicesAtPositions(&x,p,1)==0);
      CHECK(x.sliceNumber==0 && x.selectedSlice==7);
      bool untouched=true; for (uint8_t i=0;i<MAX_SLICE_NUMBER;i++) untouched &= x.slices[i]==0xABCD;
      CHECK(untouched); }

    { reset(x); x.sliceNumber=MAX_SLICE_NUMBER; x.selectedSlice=19;
      for (uint8_t i=0;i<MAX_SLICE_NUMBER;i++) x.slices[i]=(uint16_t)(i*100);
      uint16_t before[MAX_SLICE_NUMBER]; std::memcpy(before,x.slices,sizeof(before));
      const uint16_t p[]={60000};
      CHECK(manager.insertSlicesAtPositions(&x,p,1)==0);
      CHECK(x.sliceNumber==MAX_SLICE_NUMBER && x.selectedSlice==19);
      CHECK(std::memcmp(before,x.slices,sizeof(before))==0); }

    { reset(x); x.sliceNumber=47; x.selectedSlice=10;
      for (uint8_t i=0;i<47;i++) x.slices[i]=(uint16_t)(i*100);
      const uint16_t p[]={4800,4700};
      CHECK(manager.insertSlicesAtPositions(&x,p,2)==1);
      CHECK(x.sliceNumber==48 && x.slices[47]==4700 && x.selectedSlice==47); }

    { const uint16_t old[]={0,100}; const uint16_t p[]={100,65535}; setExisting(x,old,2,1);
      uint16_t before[MAX_SLICE_NUMBER]; std::memcpy(before,x.slices,sizeof(before));
      CHECK(manager.insertSlicesAtPositions(&x,p,2)==0);
      CHECK(x.sliceNumber==2 && x.selectedSlice==1);
      CHECK(std::memcmp(before,x.slices,sizeof(before))==0); }

    { reset(x); CHECK(manager.insertSlicesAtPositions(nullptr,nullptr,0)==0);
      CHECK(manager.insertSlicesAtPositions(&x,nullptr,1)==0);
      const uint16_t p[]={1}; CHECK(manager.insertSlicesAtPositions(&x,p,0)==0);
      x.sliceNumber=49; CHECK(manager.insertSlicesAtPositions(&x,p,1)==0); }

    std::printf("%d checks, %d failures\\n", checks, failures);
    return failures ? 1 : 0;
}
"""

def main():
    function = extract_function(SOURCE.read_text(encoding="utf-8"))
    with tempfile.TemporaryDirectory(prefix="lazy_chop_host_") as tmp:
        cpp = Path(tmp) / "test.cpp"
        exe = Path(tmp) / "test"
        source = HARNESS
        anchor = "};\n#define CHECK"
        if anchor not in source:
            raise RuntimeError("Host harness insertion anchor missing")
        source = source.replace(anchor, "};\n" + function + "\n#define CHECK", 1)
        cpp.write_text(source, encoding="utf-8")
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)

if __name__ == "__main__":
    main()
