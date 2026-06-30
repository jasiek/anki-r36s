# Build the R36S (aarch64) binary AND a lean SDL3 stack from source, targeting
# the handheld's KMSDRM video + ALSA audio path with no desktop backends. This
# keeps the bundled-library set small and free of X11/wayland/pulse/jack/etc.,
# which would otherwise conflict with the device's own libraries.
#
# SDL3 builds with CMake (SDL2's autotools path is gone). SDL3_mixer 3.x is a
# ground-up rewrite (the MIX_* API) but still mixes onto SDL's ALSA backend and
# ships the same built-in drmp3/stb_vorbis decoders, so the lean config carries
# over: MP3 + OGG only, no external codec libraries.
#
# Debian bullseye => glibc 2.31, a safe baseline for ArkOS / RK3326 firmwares.
FROM arm64v8/debian:bullseye

RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential pkg-config cmake ca-certificates curl \
        libdrm-dev libgbm-dev libgles2-mesa-dev libegl1-mesa-dev \
        libasound2-dev libudev-dev \
        libfreetype6-dev libssl-dev \
    && rm -rf /var/lib/apt/lists/*

ENV SDL_PREFIX=/opt/sdl
ENV PKG_CONFIG_PATH=$SDL_PREFIX/lib/pkgconfig
ENV LD_LIBRARY_PATH=$SDL_PREFIX/lib

# Upstream release tags (libsdl-org). Bump these to retarget a newer SDL3.
ARG SDL3_VER=3.4.10
ARG TTF_VER=3.2.2
ARG MIX_VER=3.2.4
ARG CURL_VER=8.11.1

# Shared options applied to every SDL3 CMake configure: shared libs only,
# release build, no tests/examples.
ENV SDL_CMAKE_COMMON="-DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/opt/sdl -DBUILD_SHARED_LIBS=ON"

WORKDIR /build

# --- SDL3: KMSDRM + GLES2 + ALSA only -----------------------------------
# SDL3's CMake hard-errors when both X11 and Wayland are disabled, to guard
# against accidentally building a window-less SDL; SDL_UNIX_CONSOLE_BUILD=ON is
# the documented opt-in for a deliberate KMSDRM-only build like this one.
RUN curl -fsSL "https://github.com/libsdl-org/SDL/releases/download/release-${SDL3_VER}/SDL3-${SDL3_VER}.tar.gz" | tar xz && \
    cd SDL3-${SDL3_VER} && \
    cmake -S . -B build $SDL_CMAKE_COMMON \
        -DSDL_SHARED=ON -DSDL_STATIC=OFF \
        -DSDL_UNIX_CONSOLE_BUILD=ON \
        -DSDL_KMSDRM=ON -DSDL_OPENGLES=ON -DSDL_OPENGL=OFF \
        -DSDL_X11=OFF -DSDL_WAYLAND=OFF -DSDL_VULKAN=OFF \
        -DSDL_RPI=OFF -DSDL_DUMMYVIDEO=OFF \
        -DSDL_ALSA=ON -DSDL_PULSEAUDIO=OFF -DSDL_JACK=OFF \
        -DSDL_PIPEWIRE=OFF -DSDL_SNDIO=OFF -DSDL_OSS=OFF \
        -DSDL_DBUS=OFF -DSDL_IBUS=OFF \
        -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_TEST_LIBRARY=OFF && \
    cmake --build build -j"$(nproc)" && cmake --install build

# --- SDL3_ttf: system freetype, no harfbuzz/plutosvg (avoids the glib chain) -
RUN curl -fsSL "https://github.com/libsdl-org/SDL_ttf/releases/download/release-${TTF_VER}/SDL3_ttf-${TTF_VER}.tar.gz" | tar xz && \
    cd SDL3_ttf-${TTF_VER} && \
    cmake -S . -B build $SDL_CMAKE_COMMON \
        -DSDLTTF_VENDORED=OFF -DSDLTTF_HARFBUZZ=OFF -DSDLTTF_PLUTOSVG=OFF \
        -DSDLTTF_SAMPLES=OFF && \
    cmake --build build -j"$(nproc)" && cmake --install build

# --- SDL3_mixer: built-in mp3 (drmp3) + ogg (stb), no external codecs ----
RUN curl -fsSL "https://github.com/libsdl-org/SDL_mixer/releases/download/release-${MIX_VER}/SDL3_mixer-${MIX_VER}.tar.gz" | tar xz && \
    cd SDL3_mixer-${MIX_VER} && \
    cmake -S . -B build $SDL_CMAKE_COMMON \
        -DSDLMIXER_VENDORED=OFF \
        -DSDLMIXER_MP3=ON -DSDLMIXER_MP3_DRMP3=ON -DSDLMIXER_MP3_MPG123=OFF \
        -DSDLMIXER_VORBIS_STB=ON -DSDLMIXER_VORBIS_VORBISFILE=OFF \
        -DSDLMIXER_VORBIS_TREMOR=OFF \
        -DSDLMIXER_FLAC=OFF -DSDLMIXER_GME=OFF -DSDLMIXER_MOD=OFF \
        -DSDLMIXER_MIDI=OFF -DSDLMIXER_OPUS=OFF -DSDLMIXER_WAVPACK=OFF \
        -DSDLMIXER_SAMPLES=OFF -DSDLMIXER_TESTS=OFF -DSDLMIXER_EXAMPLES=OFF && \
    cmake --build build -j"$(nproc)" && cmake --install build

# --- libcurl: HTTPS only, OpenSSL backend, no ldap/ssh/rtmp/etc. ---------
# Built minimal so the bundled set is just libcurl + libssl + libcrypto + libz,
# instead of Debian's libcurl4 which drags in the krb5/ldap/nghttp2 chain.
RUN curl -fsSL "https://curl.se/download/curl-${CURL_VER}.tar.gz" | tar xz && \
    cd curl-${CURL_VER} && \
    ./configure --prefix=$SDL_PREFIX --with-openssl \
        --disable-ldap --disable-ldaps --disable-rtsp --disable-dict \
        --disable-telnet --disable-tftp --disable-pop3 --disable-imap \
        --disable-smtp --disable-gopher --disable-smb --disable-mqtt \
        --disable-ftp --disable-file --disable-ares --disable-manual \
        --without-libpsl --without-librtmp --without-libssh2 \
        --without-nghttp2 --without-brotli --without-zstd --without-libidn2 && \
    make -j"$(nproc)" && make install

WORKDIR /src
CMD ["bash", "/src/port/incontainer-build.sh"]
