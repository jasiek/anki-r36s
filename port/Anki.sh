#!/bin/bash
# PortMaster launch script for the Anki flashcard reviewer.
# Place this file in /roms/ports/ and the Anki/ folder alongside it.

XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}

# Locate the PortMaster control library (path differs across firmwares).
if [ -d "/opt/system/Tools/PortMaster/" ]; then
  controlfolder="/opt/system/Tools/PortMaster"
elif [ -d "/opt/tools/PortMaster/" ]; then
  controlfolder="/opt/tools/PortMaster"
elif [ -d "$XDG_DATA_HOME/PortMaster/" ]; then
  controlfolder="$XDG_DATA_HOME/PortMaster"
else
  controlfolder="/roms/ports/PortMaster"
fi

source "$controlfolder/control.txt"

[ -f "$controlfolder/mod_${CFW_NAME}.txt" ] && source "$controlfolder/mod_${CFW_NAME}.txt"

get_controls

# Per-firmware roms dir is exported by control.txt as $directory.
GAMEDIR="/$directory/ports/Anki"
[ -d "$GAMEDIR" ] || GAMEDIR="/roms/ports/Anki"

cd "$GAMEDIR"
> "$GAMEDIR/log.txt" && exec > >(tee "$GAMEDIR/log.txt") 2>&1

# Bundled libraries first, so we don't depend on the device's SDL build.
export LD_LIBRARY_PATH="$GAMEDIR/libs:$LD_LIBRARY_PATH"
export SDL_GAMECONTROLLERCONFIG="$sdl_controllerconfig"

# Keep review progress on the SD card, next to the port.
# Decks are scanned from here; drop more .apkg files in to add decks.
export ANKI_DECKS="$GAMEDIR/decks"
export ANKI_PROGRESS_DIR="$GAMEDIR"     # one <deck>.progress file per deck
export ANKI_WORKDIR="$GAMEDIR/.cache"
export ANKI_FONT="$GAMEDIR/fonts/SawarabiGothic-Regular.ttf"
export ANKI_CACERT="$GAMEDIR/cacert.pem"     # CA bundle for AnkiWeb (TLS)
export ANKI_W=640
export ANKI_H=480

chmod +x "$GAMEDIR/anki" 2>/dev/null

# The app reads the pad directly via SDL3's gamepad API using the mapping
# PortMaster provides in $sdl_controllerconfig — no gptokeyb required.
# With no deck argument it opens the deck-selection menu (scans $ANKI_DECKS).
./anki

pm_finish 2>/dev/null || true
