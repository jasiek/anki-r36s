# anki-r36s

A small **Anki flashcard reviewer built on SDL2**, designed to run on handheld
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

You can also browse and download shared decks from AnkiWeb without leaving the app:

| Search (on-screen keyboard) | Results |
|-----------------------------|---------|
| ![search](docs/screenshot-search.png) | ![results](docs/screenshot-results.png) |

## Features

- **Reads real `.apkg` files** — ZIP (miniz) + SQLite (`collection.anki2/.anki21`)
  + the JSON media map, with media extracted to a cache dir.
- **Generic Anki template rendering** — a pragmatic subset of the card-template
  language: `{{Field}}`, `{{type:Field}}` (hidden on the question, revealed on the
  answer), `{{FrontSide}}`, `{{#Field}}…{{/Field}}` / `{{^Field}}…{{/Field}}`
  conditionals, HTML-to-text, entity decoding, and `[sound:…]` extraction.
- **Deck-selection menu** — scans a decks directory for `.apkg` files and lists
  them on startup; selecting one starts the review session.
- **Browse & download from AnkiWeb** — search ankiweb.net's shared decks from an
  on-screen keyboard, then download a deck straight into the decks directory
  where it joins the menu. (Uses AnkiWeb's own endpoints; anonymous search and
  download are rate-limited by AnkiWeb — see notes below.)
- **Audio playback** via SDL2_mixer (MP3/OGG).
- **Spaced repetition** — an SM-2–style scheduler with Again/Hard/Good/Easy
  grading and interval previews. Each deck keeps its own persisted progress file.
- **Gamepad-first UI** at 640×480, driven by SDL_GameController (keyboard also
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
key — or just type on a physical keyboard), choose **Search**, then pick a deck
and press **A** to download it. The `.apkg` is saved into the decks directory and
appears in the menu immediately.

This talks to the same undocumented endpoints ankiweb.net's website uses
(`/svc/shared/list-decks` and `/svc/shared/download-deck`). A couple of caveats:

- **Rate limits.** AnkiWeb limits anonymous searches and downloads per IP; past
  the limit it returns "please log in", which the app shows verbatim. Signed-in
  access (to lift the limit) isn't implemented yet.
- **Unofficial API.** There is no public AnkiWeb API, so these endpoints can
  change without notice.

`net_get` honours `ANKI_CACERT` (a CA bundle path) for TLS, which the port sets
to a bundled `cacert.pem`. `ANKI_SEARCH_FILE` can point at a captured protobuf
response to exercise the parser offline (used by the tests).

## Desktop build (macOS / Linux)

Requires SDL2, SDL2_ttf, SDL2_mixer. On macOS:

```sh
brew install sdl2 sdl2_ttf sdl2_mixer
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
together with a lean SDL2 stack configured for **KMSDRM video + ALSA audio** with
no desktop backends, so the bundled library set stays small and conflict-free.

```sh
bash port/build-port.sh      # needs Docker (arm64 emulation/native)
```

This produces `port/Anki/` containing the `anki` binary, the deck, the font, and
a self-contained `libs/` (SDL2/ttf/mixer + freetype chain). Install onto the SD
card:

```sh
cp    port/Anki.sh  <SDCARD>/roms/ports/
cp -r port/Anki     <SDCARD>/roms/ports/
```

Then launch **Anki Flashcards** from the Ports menu. See
[`port/README.md`](port/README.md) for details and how to add your own decks.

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
