#!/bin/sh
# Builds the host-side display harness: the firmware's real display stack (cDisplay, controls,
# display lists, fonts) compiled for the host, a recording display driver, and a software
# rasteriser for the display-list words. Host only. It reads firmware sources and never modifies
# them; the two small header patches the host compiler needs are applied to copies in $OUT/ov.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
CORE="$ROOT/core"
OUT="${OUT:-/tmp/display_host_build}"
mkdir -p "$OUT/ov" "$OUT/obj"
# Host-only overlays: (1) the 64-bit host changes sizeof(strInstrument), tripping a firmware-size
# assert that is irrelevant here; (2) displayStructs.h re-declares memcpy without noexcept.
sed 's/^static_assert(sizeof(strInstrument).*$/\/\/ host overlay: size assert removed/' "$CORE/source/mtStructs.h" > "$OUT/ov/mtStructs.h"
mkdir -p "$OUT/ov/NewDisplay"
for f in "$CORE"/libs/NewDisplay/*.h "$CORE"/libs/NewDisplay/*.cpp; do cp "$f" "$OUT/ov/NewDisplay/"; done
sed -i 's/^\(\s*\)extern void\* memcpy(void\* dst, const void\* src, size_t count);/\1\/\/ host overlay/' "$OUT/ov/NewDisplay/displayStructs.h"
INC="-I$HERE/stubs -I$OUT/ov -I$OUT/ov/NewDisplay -I$CORE/include -I$CORE/config -I$CORE/source -I$CORE/libs -I$CORE/libs/Audio -I$CORE/libs/ElapsedMillis -I$CORE/libs/FT812 -I$CORE/interface -I$ROOT/util/include -I$ROOT/util/3rdparty -I$ROOT/synth/include -I$CORE/libs/fonts -I$CORE/libs/images"
CXXFLAGS="-std=gnu++20 -O1 -g -fpermissive -w -DPLATFORM_IMX -DFEATURE_SYNTH -DHOST_DISPLAY_HARNESS -include cassert"
SRCS="$(ls "$OUT"/ov/NewDisplay/*.cpp) $CORE/libs/FT812/FT812.cpp $CORE/libs/FT812/DisplayList.cpp $CORE/source/PlatformServices.cpp $CORE/source/Themes.cpp $CORE/source/SdTextFile.cpp $CORE/source/SdPaths.cpp $CORE/libs/fonts/*.cpp $(ls $CORE/libs/images/*.cpp 2>/dev/null)"
MODULAR="$CORE/modular"
CXXFLAGS="$CXXFLAGS -DMODULAR_INSTRUMENT"
INC="$INC -I$MODULAR -I$MODULAR/model -I$MODULAR/ui"
MSRCS="$MODULAR/model/PatchModel.cpp $MODULAR/model/ModuleRegistry.cpp $MODULAR/ui/PatcherSession.cpp $MODULAR/ui/PatcherGridView.cpp $MODULAR/ui/PatcherGridControl.cpp $MODULAR/ui/ControlCanvas.cpp"
for s in $SRCS $MSRCS $HERE/Rasterizer.cpp; do
    o="$OUT/obj/$(basename "$s" .cpp).o"
    g++ $CXXFLAGS $INC -c "$s" -o "$o" &
done
for m in "$HERE"/main_*.cpp; do
    o="$OUT/main_$(basename "$m" .cpp).o"
    g++ $CXXFLAGS $INC -c "$m" -o "$o" &
done
wait
for m in "$HERE"/main_*.cpp; do
    name="$(basename "$m" .cpp)"
    g++ "$OUT"/obj/*.o "$OUT/main_$name.o" -o "$OUT/${name#main_}"
    echo "built $OUT/${name#main_}"
done
