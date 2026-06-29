# Build the R36S (aarch64) binary AND a lean SDL2 stack from source, targeting
# the handheld's KMSDRM video + ALSA audio path with no desktop backends. This
# keeps the bundled-library set small and free of X11/wayland/pulse/jack/etc.,
# which would otherwise conflict with the device's own libraries.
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

ARG SDL2_VER=2.30.9
ARG TTF_VER=2.22.0
ARG MIX_VER=2.8.0
ARG CURL_VER=8.11.1

WORKDIR /build

# --- SDL2: KMSDRM + GLES2 + ALSA only -----------------------------------
RUN curl -fsSL "https://github.com/libsdl-org/SDL/releases/download/release-${SDL2_VER}/SDL2-${SDL2_VER}.tar.gz" | tar xz && \
    cd SDL2-${SDL2_VER} && \
    ./configure --prefix=$SDL_PREFIX \
        --disable-video-x11 --disable-video-wayland --disable-video-vulkan \
        --disable-video-rpi --disable-video-dummy \
        --enable-video-kmsdrm --enable-video-opengles2 --enable-video-opengl=no \
        --disable-pulseaudio --disable-jack --disable-esd --disable-arts \
        --disable-nas --disable-sndio --disable-fcitx --disable-ibus \
        --disable-dbus --enable-alsa && \
    make -j"$(nproc)" && make install

# --- SDL2_ttf: freetype, no harfbuzz (avoids the glib chain) -------------
RUN curl -fsSL "https://github.com/libsdl-org/SDL_ttf/releases/download/release-${TTF_VER}/SDL2_ttf-${TTF_VER}.tar.gz" | tar xz && \
    cd SDL2_ttf-${TTF_VER} && \
    ./configure --prefix=$SDL_PREFIX --with-sdl-prefix=$SDL_PREFIX \
        --disable-harfbuzz --disable-freetype-builtin && \
    make -j"$(nproc)" && make install

# --- SDL2_mixer: built-in mp3 (drmp3) + ogg (stb), no external codecs ----
RUN curl -fsSL "https://github.com/libsdl-org/SDL_mixer/releases/download/release-${MIX_VER}/SDL2_mixer-${MIX_VER}.tar.gz" | tar xz && \
    cd SDL2_mixer-${MIX_VER} && \
    ./configure --prefix=$SDL_PREFIX --with-sdl-prefix=$SDL_PREFIX \
        --enable-music-mp3 --enable-music-mp3-drmp3 --disable-music-mp3-mpg123 \
        --enable-music-ogg --enable-music-ogg-stb \
        --disable-music-ogg-vorbis --disable-music-ogg-tremor \
        --disable-music-flac --disable-music-flac-libflac --disable-music-flac-drflac \
        --disable-music-mod --disable-music-mod-modplug --disable-music-mod-xmp \
        --disable-music-midi --disable-music-midi-fluidsynth \
        --disable-music-opus --disable-music-wavpack --disable-music-cmd && \
    make -j"$(nproc)" && make install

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
