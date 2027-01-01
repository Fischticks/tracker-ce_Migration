#!/bin/sh
# Verifies which pages a Tracker Plus image was linked with (from the .axf symbol table),
# and that the .ptf was produced from that image. Usage:
#   verify_app_selection.sh standard|modular <image.axf> <image.ptf>   (TOOLCHAIN=arm-none-eabi- prefix)
# Both images run TrackerImpl with the Config editor. modular additionally links the modular pages
# (modular::pages::*); standard must not contain them.
set -e
MODE="$1"; AXF="$2"; PTF="$3"; TC="${TOOLCHAIN:-arm-none-eabi-}"
[ -f "$AXF" ] && [ -f "$PTF" ] || { echo "verify_app_selection: missing $AXF or $PTF"; exit 2; }
SYMS="$(${TC}nm -C "$AXF")"
# Tracker shell (application + Config editor with firmware update) and modular pages.
HAS_T=$(printf '%s\n' "$SYMS" | grep -c 'TrackerImpl::' || true)
HAS_C=$(printf '%s\n' "$SYMS" | grep -c 'cConfigEditor::updateFirmware' || true)
HAS_M=$(printf '%s\n' "$SYMS" | grep -c 'modular::pages::' || true)
echo "verify_app_selection: $MODE image: TrackerImpl=$HAS_T ConfigFirmwareUpdate=$HAS_C ModularPages=$HAS_M"
case "$MODE" in
  modular)  [ "$HAS_T" -gt 0 ] && [ "$HAS_C" -gt 0 ] && [ "$HAS_M" -gt 0 ] || { echo "verify_app_selection: FAIL (expected Tracker shell + Config + modular pages)"; exit 1; } ;;
  standard) [ "$HAS_T" -gt 0 ] && [ "$HAS_C" -gt 0 ] && [ "$HAS_M" -eq 0 ] || { echo "verify_app_selection: FAIL (expected Tracker shell without modular pages)"; exit 1; } ;;
  *) echo "usage: $0 standard|modular axf ptf"; exit 2 ;;
esac
# The .ptf must be the Intel-HEX conversion of this exact image.
${TC}objcopy --gap-fill=0xFF -O ihex "$AXF" "${TMPDIR:-/tmp}/verify_regen.ptf"
cmp -s "${TMPDIR:-/tmp}/verify_regen.ptf" "$PTF" || { echo "verify_app_selection: FAIL (.ptf does not match .axf)"; exit 1; }
echo "verify_app_selection: OK ($MODE; $(basename "$PTF") matches $(basename "$AXF"))"
