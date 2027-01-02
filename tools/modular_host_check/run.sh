#!/bin/sh
# Host-only self-check for the authored patch model. Not firmware/hardware validation.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
MODEL="$HERE/../../core/modular/model"
OUT="${TMPDIR:-/tmp}/modular_model_selfcheck"
g++ -std=gnu++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined -DMODULAR_INSTRUMENT \
    -I"$MODEL" "$HERE/ModelSelfCheck.cpp" "$MODEL/PatchModel.cpp" "$MODEL/PatchFile.cpp" "$MODEL/ModuleRegistry.cpp" -o "$OUT"
"$OUT"


UI="$HERE/../../core/modular/ui"
AOUT="${TMPDIR:-/tmp}/modular_session_check"
g++ -std=gnu++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined -DMODULAR_INSTRUMENT \
    -I"$MODEL" -I"$UI" "$HERE/SessionCheck.cpp" "$UI/PatcherSession.cpp" "$HERE/../../core/modular/storage/PageFile.cpp" "$MODEL/PatchFile.cpp" \
    "$MODEL/PatchModel.cpp" "$MODEL/ModuleRegistry.cpp" -o "$AOUT"
"$AOUT"

AUD="$HERE/../../core/modular/audio"
AUOUT="${TMPDIR:-/tmp}/modular_audio_check"
g++ -std=gnu++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined -DMODULAR_INSTRUMENT \
    -I"$MODEL" -I"$AUD" "$HERE/AudioCheck.cpp" "$AUD/PatchEngine.cpp" "$MODEL/PatchFile.cpp" \
    "$MODEL/PatchModel.cpp" "$MODEL/ModuleRegistry.cpp" -o "$AUOUT"
"$AUOUT"

STO="$HERE/../../core/modular/storage"
SOUT="${TMPDIR:-/tmp}/modular_storage_check"
g++ -std=gnu++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined -DMODULAR_INSTRUMENT \
    -I"$MODEL" -I"$STO" "$HERE/StorageCheck.cpp" "$STO/ProjectStore.cpp" "$STO/LoopStore.cpp" "$MODEL/PatchFile.cpp" \
    "$MODEL/PatchModel.cpp" "$MODEL/ModuleRegistry.cpp" -o "$SOUT"
"$SOUT"

POOL="$HERE/../../core/modular/pool"
POUT="${TMPDIR:-/tmp}/modular_pool_check"
g++ -std=gnu++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined -DMODULAR_INSTRUMENT \
    -I"$POOL" "$HERE/PoolCheck.cpp" "$POOL/PoolStore.cpp" -o "$POUT"
"$POUT"

SEQ="$HERE/../../core/modular/seq"
SQOUT="${TMPDIR:-/tmp}/modular_seq_check"
g++ -std=gnu++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined -DMODULAR_INSTRUMENT \
    -I"$SEQ" "$HERE/SeqCheck.cpp" "$SEQ/PatternTiming.cpp" "$SEQ/PatternSettings.cpp" -o "$SQOUT"
"$SQOUT"

PSOUT="${TMPDIR:-/tmp}/modular_patternseq_check"
g++ -std=gnu++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined -DMODULAR_INSTRUMENT \
    -I"$SEQ" "$HERE/PatternSeqCheck.cpp" "$SEQ/PatternSequencer.cpp" "$SEQ/PatternTiming.cpp" "$SEQ/PatternHost.cpp" "$SEQ/PatternSelection.cpp" -o "$PSOUT"
"$PSOUT"

MST="$HERE/../../core/modular/master"
MOUT="${TMPDIR:-/tmp}/modular_master_check"
g++ -std=gnu++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined -DMODULAR_INSTRUMENT \
    -I"$MST" "$HERE/MasterCheck.cpp" "$MST/MasterChain.cpp" -o "$MOUT"
"$MOUT"
