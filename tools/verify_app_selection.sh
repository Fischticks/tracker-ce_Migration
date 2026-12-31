#!/bin/sh
# Verifies which application a Tracker Plus image was linked with (from the .axf symbol table),
# and that the .ptf was produced from that image. Usage:
#   verify_app_selection.sh standard|modular <image.axf> <image.ptf>   (TOOLCHAIN=arm-none-eabi- prefix)
# standard: TrackerImpl present, ModularApp absent.  modular: ModularApp present, TrackerImpl absent.
set -e
MODE="$1"; AXF="$2"; PTF="$3"; TC="${TOOLCHAIN:-arm-none-eabi-}"
[ -f "$AXF" ] && [ -f "$PTF" ] || { echo "verify_app_selection: missing $AXF or $PTF"; exit 2; }
SYMS="$(${TC}nm -C "$AXF")"
HAS_T=$(printf '%s\n' "$SYMS" | grep -c 'TrackerImpl::' || true)
HAS_M=$(printf '%s\n' "$SYMS" | grep -c 'ModularApp::' || true)
echo "verify_app_selection: $MODE image: TrackerImpl symbols=$HAS_T ModularApp symbols=$HAS_M"
case "$MODE" in
  modular)  [ "$HAS_M" -gt 0 ] && [ "$HAS_T" -eq 0 ] || { echo "verify_app_selection: FAIL (expected ModularApp only)"; exit 1; } ;;
  standard) [ "$HAS_T" -gt 0 ] && [ "$HAS_M" -eq 0 ] || { echo "verify_app_selection: FAIL (expected TrackerImpl only)"; exit 1; } ;;
  *) echo "usage: $0 standard|modular axf ptf"; exit 2 ;;
esac
# The .ptf must be the Intel-HEX conversion of this exact image.
${TC}objcopy --gap-fill=0xFF -O ihex "$AXF" "${TMPDIR:-/tmp}/verify_regen.ptf"
cmp -s "${TMPDIR:-/tmp}/verify_regen.ptf" "$PTF" || { echo "verify_app_selection: FAIL (.ptf does not match .axf)"; exit 1; }
echo "verify_app_selection: OK ($MODE; $(basename "$PTF") matches $(basename "$AXF"))"
