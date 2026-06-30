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

1. compiles a minimal SDL3 + SDL3_ttf + SDL3_mixer from source (via CMake) —
   KMSDRM video, ALSA audio, built-in MP3/OGG decoders, no
   X11/Wayland/PulseAudio/JACK; and
2. compiles the `anki` binary and bundles only the SDL stack plus the freetype
   font chain into `Anki/libs/`.

Driver and system libraries (libdrm, libgbm, EGL/GLES, ALSA, glibc, …) are left
to the device to avoid ABI conflicts. `Anki.sh` prepends `Anki/libs` to
`LD_LIBRARY_PATH` and uses PortMaster's `$sdl_controllerconfig` so the app reads
the gamepad directly via SDL3's gamepad API.

## Troubleshooting

Every launch writes everything it prints to **`Anki/log.txt`** (the launcher
tees stdout/stderr there). If something goes wrong, read that file first — on a
computer via the SD card, or over SSH at `/roms/ports/Anki/log.txt`. The lines
to look for are `Found N deck(s) …`, `Opened '…'`, and any `error`/`cannot`
message.

Common issues:

- **The port isn't in the Ports menu.** `Anki.sh` must sit directly in
  `ports/`, not inside `ports/Anki/`. After copying, refresh the list (in
  ArkOS, *Options → Ports* or restart EmulationStation). Make sure the file
  kept **Unix (LF) line endings** — a `Anki.sh` re-saved with Windows CRLF
  fails to run (`bash\r: No such file`); re-copy the original.

- **It launches then drops straight back to the menu (black flash).** Almost
  always a missing library or the binary not being executable. The log will
  show `error while loading shared libraries: libXXX.so` — that lib is one the
  device is expected to provide (libdrm/gbm/EGL/GLES/asound/libc). If it's
  genuinely absent, the device firmware is unusually stripped; otherwise check
  that the whole `Anki/libs/` folder copied across intact.

- **`./anki: Permission denied`.** The launcher runs `chmod +x` on the binary,
  but if the card is ext4 and that failed, set it manually:
  `chmod +x /roms/ports/Anki/anki`. (On FAT32/exFAT cards the exec bit is moot.)

- **`version 'GLIBC_2.xx' not found`.** The binary is built against glibc 2.31
  (Debian bullseye); this only appears on very old firmware. Update the device
  OS, or rebuild on an older base.

- **No sound.** Audio is best-effort — the app still runs without it. The log
  prints `Audio disabled: …` if the mixer device couldn't open. Try forcing the driver
  by adding `export SDL_AUDIODRIVER=alsa` (or `pulseaudio`) near the top of
  `Anki.sh`.

- **Buttons mapped wrong.** The app uses PortMaster's `$sdl_controllerconfig`.
  If A/B/X/Y are swapped, the device's entry in PortMaster's gamecontroller DB
  is off — update PortMaster. As a fallback you can always use the keyboard
  mappings if a USB keyboard is attached.

- **AnkiWeb search says network/timeout error.** The device needs Wi-Fi
  configured and online. TLS uses the bundled `Anki/cacert.pem` via
  `ANKI_CACERT`; if you see certificate errors, confirm that file copied across.
  "Please log in…" is AnkiWeb's own rate-limit message, not a bug.

- **Wrong size or rotation.** The app renders at 640×480 (`ANKI_W`/`ANKI_H` in
  `Anki.sh`); rotation is handled by the firmware's display setup, not the app.
