#!/bin/bash
# PortMaster launch script for Coffee Talk via pocketteaspeech (development build).

XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}

if [ -d "/opt/system/Tools/PortMaster/" ]; then
  controlfolder="/opt/system/Tools/PortMaster"
elif [ -d "/opt/tools/PortMaster/" ]; then
  controlfolder="/opt/tools/PortMaster"
elif [ -d "$XDG_DATA_HOME/PortMaster/" ]; then
  controlfolder="$XDG_DATA_HOME/PortMaster"
else
  controlfolder="/roms/ports/PortMaster"
fi

source $controlfolder/control.txt
[ -f "${controlfolder}/mod_${CFW_NAME}.txt" ] && source "${controlfolder}/mod_${CFW_NAME}.txt"
get_controls

GAMEDIR="/$directory/ports/coffeetalk"
cd "$GAMEDIR"
> "$GAMEDIR/log.txt" && exec > >(tee "$GAMEDIR/log.txt") 2>&1

export SDL_GAMECONTROLLERCONFIG="$sdl_controllerconfig"
chmod +x "$GAMEDIR/pocketteaspeech"

# Settings for the test phase (later in the options menu)
PTS_LANG=${PTS_LANG:-de}
PTS_NAME=${PTS_NAME:-Barista}
PTS_LAYOUT=${PTS_LAYOUT:-pixel}

if [ -f "$GAMEDIR/baked/story/index.json" ]; then
  "$GAMEDIR/pocketteaspeech" --play --baked "$GAMEDIR/baked" --lang "$PTS_LANG" --name "$PTS_NAME" --layout "$PTS_LAYOUT"
else
  "$GAMEDIR/pocketteaspeech" --fullscreen   # no game data yet: smoke test
fi

pm_finish 2>/dev/null
