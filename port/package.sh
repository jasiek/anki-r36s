#!/usr/bin/env bash
#
# Build the port and package it as a distributable PortMaster zip.
# Output: dist/Anki.zip  — unzip its contents into the device's ports/ folder.
#
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
DIST="$ROOT/dist"

# 1. Build the aarch64 binary, bundled libs, CA cert, font and example deck.
bash "$HERE/build-port.sh"

# 2. Zip Anki.sh + Anki/ at the top level (the layout PortMaster expects),
#    excluding per-run state so the package ships clean.
mkdir -p "$DIST"
rm -f "$DIST/Anki.zip"
( cd "$HERE" && zip -r -X "$DIST/Anki.zip" Anki.sh Anki \
    -x 'Anki/.cache/*' 'Anki/log.txt' 'Anki/*.progress' >/dev/null )

echo ""
echo ">> packaged: $DIST/Anki.zip ($(du -h "$DIST/Anki.zip" | cut -f1))"
echo ">> contents (top level):"
unzip -l "$DIST/Anki.zip" | awk 'NR>3 {print "   " $4}' | grep -vE '^\s*$' | head -12
echo "   ..."
echo ""
echo "Install: unzip into the games SD card's  ports/  folder so you have"
echo "   ports/Anki.sh   and   ports/Anki/"
echo "Decks go in   ports/Anki/decks/   (*.apkg)."
