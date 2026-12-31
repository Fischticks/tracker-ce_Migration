#!/bin/sh
# Fails if the Tracker application was linked into a modular image.
# Usage: check_modular_link_map.sh <linker map file>
#
# Reads the "Archive member included to satisfy reference" section of the GNU ld map and rejects
# members that belong to the Tracker application (its engine, sequencer, interface, file manager,
# MIDI engine, action handlers, and Tracker external-RAM allocation). The list is a guard against
# regressions, not a statement of what the modular application may never use: when a modular
# feature genuinely needs one of these, remove it from the list deliberately in the same change.
MAP="$1"
[ -f "$MAP" ] || { echo "check_modular_link_map: no map file '$MAP'"; exit 2; }
BANNED='TrackerImpl|mtActions|interface|GlobalFileBrowser|mtSequencer|mtAudioEngine|mtMidi|ExternalRam|fileManager|SynthEditor|fSampleRec|fPatternEdit|mtSleep'
FOUND=$(awk '/^Archive member included/{on=1;next} /^Discarded input sections/{on=0} on' "$MAP" \
        | grep -oE 'libTracker\.a\([^)]*\)' | sort -u | grep -E "\\(($BANNED)[^)]*\\.o\\)")
if [ -n "$FOUND" ]; then
    echo "check_modular_link_map: Tracker application members linked into the modular image:"
    echo "$FOUND"
    exit 1
fi
echo "check_modular_link_map: OK (no banned Tracker application members)"
