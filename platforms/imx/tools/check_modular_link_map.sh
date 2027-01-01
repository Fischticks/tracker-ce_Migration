#!/bin/sh
# Modular Instrument link-map guard (revised for Option A, Stage 2).
# Usage: check_modular_link_map.sh <linker map file>
#
# History: the first version banned Tracker application members so that the modular image could not
# contain the Tracker. The first hardware test showed that an image without the Tracker shell cannot
# reach the Config screen (firmware update, USB options, USB disk mode), so the modular application
# now runs inside the Tracker shell. The guard therefore checks the opposite property: the members
# that provide the shell and recovery path, and the modular pages, must be linked. A modular image
# that silently loses them fails the build.
MAP="$1"
[ -f "$MAP" ] || { echo "check_modular_link_map: no map file '$MAP'"; exit 2; }
MEMBERS=$(awk '/^Archive member included/{on=1;next} /^Discarded input sections/{on=0} on' "$MAP" \
          | grep -oE 'libTracker\.a\([^)]*\)' | sort -u)
REQUIRED='TrackerImpl.o fConfigEdit.o gConfigEdit.o connfigMenuActions.o interface.o ModularPages.o PatcherPage.o PatcherSession.o PatcherGridControl.o PatchModel.o PatchEngine.o ModularAudio.o'
MISSING=""
for m in $REQUIRED; do
    printf '%s\n' "$MEMBERS" | grep -q "($m)" || MISSING="$MISSING $m"
done
if [ -n "$MISSING" ]; then
    echo "check_modular_link_map: FAIL - required members not linked:$MISSING"
    exit 1
fi
echo "check_modular_link_map: OK (Tracker shell, Config editor and modular pages are linked)"
