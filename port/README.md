# Anki — PortMaster port

Spaced-repetition flashcards for RK3326 handhelds (R36S and friends), reading
standard Anki `.apkg` decks.

## Install

Build the package with `bash port/package.sh`, then **unzip `dist/Anki.zip` into
the `ports/` folder** of the games SD card (put the card in a computer). You
should end up with:

```
<SD card>/ports/Anki.sh
<SD card>/ports/Anki/anki
<SD card>/ports/Anki/decks/Japanese_Hiragana.apkg
<SD card>/ports/Anki/fonts/SawarabiGothic-Regular.ttf
<SD card>/ports/Anki/libs/...
<SD card>/ports/Anki/cacert.pem
```

On the device this path is `/roms/ports/` (or `/roms2/ports/` on a second card);
the launcher resolves it automatically across ArkOS / muOS / JELOS etc.

Launch **Anki Flashcards** from the **Ports** menu. It opens to a deck-selection
screen listing every `.apkg` in `Anki/decks/`.

Review progress is saved per deck (`Anki/<deck>.progress`) on the card, so it
survives across sessions. A run log is written to `Anki/log.txt`.

## Where to upload decks

Put `.apkg` files in **`ports/Anki/decks/`** on the SD card (i.e.
`/roms/ports/Anki/decks/` on the device). They show up in the menu on next
launch. You can also browse AnkiWeb in-app (**Y**) to find decks — see below.

## Controls

Deck menu:

- **Up / Down** — choose a deck
- **A** — open the selected deck
- **Start** — quit

- **Y** — browse AnkiWeb for more decks (needs Wi-Fi)

Reviewing:

- **A** — show answer
- **B / X / A / Y** — grade Again / Hard / Good / Easy
- **L / R** — replay audio
- **B / Select** — back to the deck menu
- **Start** — quit

## Getting decks

Two ways:

- **Browse AnkiWeb (on device):** press **Y** in the deck menu and search
  (needs Wi-Fi). Pick a deck to see its details and `ankiweb.net/shared/info/<id>`
  link. AnkiWeb only lets its own website download decks (the download needs a
  key from the browser session), so open that link on a computer to grab the
  `.apkg`. TLS uses the bundled `cacert.pem`.
- **Add the file:** drop the downloaded `.apkg` into `Anki/decks/` and it shows
  up in the menu.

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
