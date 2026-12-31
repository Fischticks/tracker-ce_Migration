#!/bin/sh
# Host-only self-check for the authored patch model. Not firmware/hardware validation.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
MODEL="$HERE/../../core/modular/model"
OUT="${TMPDIR:-/tmp}/modular_model_selfcheck"
g++ -std=gnu++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined -DMODULAR_INSTRUMENT \
    -I"$MODEL" "$HERE/ModelSelfCheck.cpp" "$MODEL/PatchModel.cpp" "$MODEL/ModuleRegistry.cpp" -o "$OUT"
"$OUT"

POUT="${TMPDIR:-/tmp}/modular_power_check"
g++ -std=gnu++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined -I"$HERE/../../core/modular" \
    "$HERE/PowerButtonHoldCheck.cpp" -o "$POUT"
"$POUT"

UI="$HERE/../../core/modular/ui"
AOUT="${TMPDIR:-/tmp}/modular_patcher_check"
g++ -std=gnu++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined -DMODULAR_INSTRUMENT \
    -I"$HERE/../../core/modular" -I"$MODEL" -I"$UI" "$HERE/PatcherCheck.cpp" "$UI/PatcherController.cpp" \
    "$UI/PatcherView.cpp" "$MODEL/PatchModel.cpp" "$MODEL/ModuleRegistry.cpp" -o "$AOUT"
"$AOUT"
