#!/bin/bash
set -euo pipefail

SRC="$(cd "$(dirname "$0")" && pwd)/build/LedayTape_artefacts/Release/AU/LedayTape.component"
DST="$HOME/Library/Audio/Plug-Ins/Components"
SUDO=""

for arg in "$@"; do
  case "$arg" in
    --system) DST="/Library/Audio/Plug-Ins/Components"; SUDO="sudo" ;;
    --user)   ;;
    *) echo "usage: $0 [--user|--system]" >&2; exit 2 ;;
  esac
done

[ -d "$SRC" ] || { echo "Not built: $SRC" >&2; exit 1; }

PLIST="$SRC/Contents/Info.plist"
read -r TYPE SUBTYPE MANU <<< "$(/usr/bin/plutil -extract AudioComponents.0 json -o - "$PLIST" \
  | /usr/bin/python3 -c 'import json,sys; d=json.load(sys.stdin); print(d["type"], d["subtype"], d["manufacturer"])')"

codesign --force --deep --sign - "$SRC"

$SUDO mkdir -p "$DST"
$SUDO rm -rf "$DST/LedayTape.component"
$SUDO cp -R "$SRC" "$DST/"
$SUDO xattr -dr com.apple.quarantine "$DST/LedayTape.component" 2>/dev/null || true

echo "Installed to $DST/LedayTape.component"

AUVAL=(/usr/bin/auval)
# A background shell may see a different Audio Unit registry than the logged-in user.
if /bin/launchctl print "gui/$UID" >/dev/null 2>&1; then
  AUVAL=(/bin/launchctl asuser "$UID" "${AUVAL[@]}")
fi

"${AUVAL[@]}" -v "$TYPE" "$SUBTYPE" "$MANU" 2>&1 | tail -20
