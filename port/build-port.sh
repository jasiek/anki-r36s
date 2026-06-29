#!/usr/bin/env bash
#
# Build the aarch64 binary in an ARM Debian container and assemble the
# PortMaster port tree under port/Anki. Run from anywhere; paths are absolute
# relative to this script.
#
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
IMAGE="anki-r36s-build"
OUT="$HERE/Anki"

echo ">> building ARM build image ($IMAGE)"
docker build --platform=linux/arm64 -t "$IMAGE" -f "$HERE/Dockerfile" "$HERE"

echo ">> compiling + collecting libraries (inside arm64 container)"
docker run --rm --platform=linux/arm64 -v "$ROOT":/src -w /src "$IMAGE" \
    bash /src/port/incontainer-build.sh

echo ">> staging port assets"
mkdir -p "$OUT/decks" "$OUT/fonts"
cp -f "$ROOT/Japanese_Hiragana.apkg" "$OUT/decks/"
cp -f "$ROOT/fonts/SawarabiGothic-Regular.ttf" "$OUT/fonts/"

echo ">> done. Port tree:"
find "$HERE" -maxdepth 2 -type f | sed "s|$HERE/||" | sort

cat <<EOF

Next: copy the port to your device's SD card:
    cp port/Anki.sh        <SDCARD>/roms/ports/
    cp -r port/Anki        <SDCARD>/roms/ports/
Then launch "Anki" from the Ports menu on the R36S.
EOF
