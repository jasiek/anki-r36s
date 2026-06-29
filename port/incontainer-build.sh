#!/usr/bin/env bash
# Runs INSIDE the arm64 Debian container. Compiles the binary against the lean
# SDL2 stack in /opt/sdl, then bundles just the SDL libraries and the freetype
# font chain. Driver/system libraries (libdrm, libgbm, EGL/GLES, ALSA, glibc,
# libstdc++, ...) are intentionally left to the device to avoid ABI conflicts.
set -euo pipefail

export PKG_CONFIG_PATH=/opt/sdl/lib/pkgconfig
export LD_LIBRARY_PATH=/opt/sdl/lib

cd /src
make BUILD=build-arm64 clean >/dev/null 2>&1 || true
make BUILD=build-arm64

OUT=/src/port/Anki
rm -rf "$OUT/libs"
mkdir -p "$OUT/libs"
cp -f build-arm64/anki "$OUT/anki"
chmod +x "$OUT/anki"

# Libraries the DEVICE must provide (don't bundle these).
skip_re='^(linux-vdso|ld-linux|libc|libm|libdl|libpthread|librt|libresolv|libgcc_s|libstdc\+\+|libutil|libdrm|libgbm|libEGL|libGLESv2|libGLdispatch|libGL|libOpenGL|libasound|libudev|libdbus|libwayland|libX|libxcb|libxkbcommon|libpulse|libsndio|libdecor|libgthread|libsystemd|libffi)\b'

declare -A done
collect() {
    ldd "$1" 2>/dev/null | awk '{print $3}' | grep -E '^/' | while read -r so; do
        base="$(basename "$so")"
        echo "$base" | grep -Eq "$skip_re" && continue
        [ -n "${done[$base]:-}" ] && continue
        if [ ! -f "$OUT/libs/$base" ]; then
            cp -L "$so" "$OUT/libs/$base"
            echo "  + $base"
        fi
        done[$base]=1
        collect "$so"
    done
}

echo ">> bundling libraries:"
# Start from our SDL libs (so their SONAMEs are copied) and the binary.
for L in /opt/sdl/lib/libSDL2-2.0.so.0 /opt/sdl/lib/libSDL2_ttf-2.0.so.0 \
         /opt/sdl/lib/libSDL2_mixer-2.0.so.0; do
    base="$(basename "$L")"
    cp -L "$L" "$OUT/libs/$base"; echo "  + $base"; done[$base]=1
    collect "$L"
done
collect "$OUT/anki"

# CA bundle for TLS (AnkiWeb downloads). The launcher points ANKI_CACERT here.
cp -f /etc/ssl/certs/ca-certificates.crt "$OUT/cacert.pem"

echo ">> binary + $(ls "$OUT/libs" | wc -l) libs staged, cacert.pem copied"
ls -la "$OUT/libs"
head -c 20 "$OUT/anki" | od -An -tx1 | head -1   # ELF header sanity (no 'file' in image)
