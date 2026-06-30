# anki-r36s

A small **Anki flashcard reviewer built on SDL3**, designed to run on handheld
retro consoles (R36S and other RK3326 devices) through
[PortMaster](https://portmaster.games), as well as on a desktop for development.

It reads standard Anki **`.apkg`** packages directly — unzip, SQLite collection,
media, and card templates are all parsed at runtime — so you can drop any deck
onto the device. The repo ships with a Japanese hiragana deck as the example:
each card shows a kana, and the answer reveals the romaji plus native-speaker
audio.

It opens to a **deck-selection menu** listing every `.apkg` in the decks
directory; pick one to start reviewing.

| Deck menu | Question | Answer |
|-----------|----------|--------|
| ![menu](docs/screenshot-menu.png) | ![front](docs/screenshot-front.png) | ![back](docs/screenshot-back.png) |

You can also browse AnkiWeb's shared decks without leaving the app:

| Search (on-screen keyboard) | Results | Deck details |
|---|---|---|
| ![search](docs/screenshot-search.png) | ![results](docs/screenshot-results.png) | ![detail](docs/screenshot-detail.png) |

## Features

- **Reads real `.apkg` files** — ZIP (miniz) + SQLite (`collection.anki2/.anki21`)
  + the JSON media map, with media extracted to a cache dir.
- **Generic Anki template rendering** — a pragmatic subset of the card-template
  language: `{{Field}}`, `{{type:Field}}` (hidden on the question, revealed on the
  answer), `{{FrontSide}}`, `{{#Field}}…{{/Field}}` / `{{^Field}}…{{/Field}}`
  conditionals, HTML-to-text, entity decoding, and `[sound:…]` extraction.
- **Deck-selection menu** — scans a decks directory for `.apkg` files and lists
  them on startup; selecting one starts the review session.
- **Browse AnkiWeb** — search ankiweb.net's shared decks from an on-screen
  keyboard and view deck details on the device; the actual `.apkg` is downloaded
  on a computer (AnkiWeb gates downloads behind its browser session — see notes
  below).
- **Audio playback** via SDL3_mixer (MP3/OGG).
- **Spaced repetition** — an SM-2–style scheduler with Again/Hard/Good/Easy
  grading and interval previews. Each deck keeps its own persisted progress file.
- **Gamepad-first UI** at 640×480, driven by SDL3's gamepad API (keyboard also
  works for desktop development).

## Controls

| Action | Gamepad | Keyboard |
|--------|---------|----------|
| Show answer | A | Space / Enter |
| Grade **Again** | B | 1 |
| Grade **Hard** | X | 2 |
| Grade **Good** | A / (Space) | 3 |
| Grade **Easy** | Y | 4 |
| Replay audio | L / R | R |
| Search AnkiWeb (from menu) | Y | S |
| Back to deck menu | B / Select | Esc / Backspace |
| Quit | Start | Esc (in menu) |

In the deck menu, **Up/Down** choose and **A** opens. On the desktop you can also
use the **mouse**: in the menu, hover and click a deck; while reviewing, click
the card to reveal and click an **Again / Hard / Good / Easy** button to grade
(buttons highlight on hover).

## Browsing AnkiWeb

Press **Y** (or **S** on a keyboard) in the deck menu to open the AnkiWeb search
screen. Type a term with the on-screen keyboard (D-pad to move, **A** to press a
key — or just type on a physical keyboard) and choose **Search**. Pick a result
and press **A** to see its **details**, including the `ankiweb.net/shared/info/<id>`
link. Open that link on a computer to download the `.apkg`, then drop it into the
decks directory and it appears in the menu.

### Why not download on the device?

Search uses AnkiWeb's own (undocumented) endpoint, `GET /svc/shared/list-decks?
search=<q>`, which returns a protobuf list this app decodes directly — so
browsing works well. **Downloading**, however, is gated: the download URL needs a
per-deck `downloadKey` that AnkiWeb only exposes inside its browser SPA's data
layer (the deck-info page's `__data.json`, which 404s to a plain HTTP client).
There's no public API, and even the anonymous search/download endpoints are
rate-limited per IP. Rather than ship a fragile/broken download, the app shows
the deck URL to open on a PC. (A signed-in flow that obtains the key is the
natural future step.)

`net_get` honours `ANKI_CACERT` (a CA bundle path) for TLS, which the port sets
to a bundled `cacert.pem`. `ANKI_SEARCH_FILE` can point at a captured protobuf
response to exercise the parser offline (used by the tests).

## Desktop build (macOS / Linux)

Requires SDL3, SDL3_ttf, SDL3_mixer. On macOS:

```sh
brew install sdl3 sdl3_ttf sdl3_mixer
make
make run                        # menu of decks in the current directory
./build/anki path/to/decks/     # (a deck path also works; its folder is scanned)
ANKI_DECKS=~/anki-decks ./build/anki
./build/anki --dump deck.apkg   # print parsed cards as text (no window)
```

On startup the app scans for decks in `$ANKI_DECKS`, or the folder of a deck
path given on the command line, or the current directory. Useful environment
variables: `ANKI_DECKS`, `ANKI_PROGRESS_DIR`, `ANKI_FONT`, `ANKI_WORKDIR`,
`ANKI_W`, `ANKI_H`.

## Building the R36S / PortMaster port

The port is cross-compiled inside an ARM Debian container (glibc 2.31 baseline),
together with a lean SDL3 stack configured for **KMSDRM video + ALSA audio** with
no desktop backends, so the bundled library set stays small and conflict-free.

```sh
bash port/build-port.sh      # needs Docker (arm64 emulation/native)
```

This produces `port/Anki/` containing the `anki` binary, the example deck, the
font, a CA bundle, and a self-contained `libs/` (SDL3/ttf/mixer + freetype +
libcurl/OpenSSL).

### Packaging for distribution

```sh
bash port/package.sh         # builds, then zips -> dist/Anki.zip
```

`dist/Anki.zip` is the distributable artifact. Its top level is exactly what a
PortMaster port expects:

```
Anki.sh          <- launcher
Anki/            <- everything else (binary, libs, decks/, fonts/, cacert.pem)
```

### Installing on the device (R36S / ArkOS)

The R36S keeps games on its SD card in a **`ports/`** folder. Put the SD card in
a computer and **unzip `Anki.zip` into that `ports/` folder**, so you end up with:

```
<SD card>/ports/Anki.sh
<SD card>/ports/Anki/...
```

(On the device itself this path is `/roms/ports/`; on a second card it may be
`/roms2/ports/` — PortMaster's launcher resolves it automatically.) Then launch
**Anki Flashcards** from the **Ports** menu.

### Where decks go

Drop `.apkg` files into the **`Anki/decks/`** folder — i.e.
`<SD card>/ports/Anki/decks/` from a computer, or `/roms/ports/Anki/decks/` on
the device. They appear in the deck menu on next launch. Each deck keeps its own
`<deck>.progress` file in `Anki/`.

See [`port/README.md`](port/README.md) for the in-app controls.

## Layout

```
src/            SDL app: apkg loader, template renderer, scheduler, main loop
third_party/    vendored sqlite3, miniz, cJSON
fonts/          bundled OFL Japanese font (Sawarabi Gothic)
port/           PortMaster port: Dockerfile, build scripts, launch script
```

## Licenses

- Sawarabi Gothic font — SIL Open Font License.
- sqlite3 — public domain; miniz — MIT; cJSON — MIT.
- Example deck `Japanese_Hiragana.apkg` — from its original Anki shared-deck
  author.
