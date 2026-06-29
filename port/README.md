# Anki — PortMaster port

Spaced-repetition flashcards for RK3326 handhelds (R36S and friends), reading
standard Anki `.apkg` decks.

## Install

Copy onto the SD card so you end up with:

```
/roms/ports/Anki.sh
/roms/ports/Anki/anki
/roms/ports/Anki/decks/Japanese_Hiragana.apkg
/roms/ports/Anki/fonts/SawarabiGothic-Regular.ttf
/roms/ports/Anki/libs/...
```

Launch **Anki Flashcards** from the Ports menu. It opens to a deck-selection
screen listing every `.apkg` in `Anki/decks/`.

Review progress is saved to `Anki/progress.txt` on the card, so it survives
across sessions. A run log is written to `Anki/log.txt` for troubleshooting.

## Controls

Deck menu:

- **Up / Down** — choose a deck
- **A** — open the selected deck
- **Start** — quit

- **Y** — search AnkiWeb for more decks (needs Wi-Fi)

Reviewing:

- **A** — show answer
- **B / X / A / Y** — grade Again / Hard / Good / Easy
- **L / R** — replay audio
- **B / Select** — back to the deck menu
- **Start** — quit

## Getting decks

Two ways:

- **From AnkiWeb (on device):** press **Y** in the deck menu, search, and
  download — the deck is saved into `Anki/decks/` and shows up immediately.
  Needs Wi-Fi. AnkiWeb rate-limits anonymous search/download per IP, so after a
  few you may see a "please log in" message (signed-in access isn't supported
  yet). TLS uses the bundled `cacert.pem`.
- **Manually:** drop any `.apkg` into `Anki/decks/`.

Each deck keeps its own `<deck>.progress` file in the `Anki/` folder. Decks using a simple front/back (and optional `[sound:…]` audio)
layout work best; very HTML-heavy note types are reduced to plain text.

Supported package format: legacy `collection.anki2` / `collection.anki21` with a
JSON media map (what the desktop Anki "Export" produces for shared decks). The
newest zstd-compressed `.apkg` variant is not yet supported.

## How it was built

`build-port.sh` builds an ARM Debian (bullseye, glibc 2.31) container that:

1. compiles a minimal SDL2 + SDL2_ttf + SDL2_mixer from source — KMSDRM video,
   ALSA audio, built-in MP3/OGG decoders, no X11/Wayland/PulseAudio/JACK; and
2. compiles the `anki` binary and bundles only the SDL stack plus the freetype
   font chain into `Anki/libs/`.

Driver and system libraries (libdrm, libgbm, EGL/GLES, ALSA, glibc, …) are left
to the device to avoid ABI conflicts. `Anki.sh` prepends `Anki/libs` to
`LD_LIBRARY_PATH` and uses PortMaster's `$sdl_controllerconfig` so the app reads
the gamepad directly via SDL_GameController.
