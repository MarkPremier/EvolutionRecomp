#!/bin/bash
# Play Turok: Evolution (native Linux build).
#
#   ./play.sh ["/path/to/Turok - Evolution (USA)" or a disc image] [run_linux.py options]
#
# The disc is an extracted USA disc (the folder that holds default.xbe) or a
# disc image of it (.iso or .xiso, imported once by run_linux.py). Without one
# on the command line, play.sh uses, in order: RECOMP_DISC, the disc it used
# last time, a disc folder or image next to play.sh, or a folder picker (the
# folder holding either). So it also works when double-clicked or added to
# Steam as a non-Steam game.
# Settings go in front, e.g. RECOMP_RENDER_SCALE=2 ./play.sh. See LINUX.md.
# Each run's output goes to turok_linux.log beside play.sh.
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
config_dir="${XDG_CONFIG_HOME:-$HOME/.config}/evolutionrecomp"
saved="$config_dir/linux-disc-path"
title="Turok: Evolution"

if [ -t 2 ]; then interactive=1; else interactive=0; fi

log="$here/turok_linux.log"
if ! : > "$log" 2>/dev/null; then
    log="${XDG_DATA_HOME:-$HOME/.local/share}/evolutionrecomp/turok_linux.log"
    mkdir -p "$(dirname "$log")" && : > "$log"
fi
if [ "$interactive" = 1 ]; then
    exec > >(tee -a "$log") 2>&1
else
    exec >> "$log" 2>&1
fi
echo "play.sh $(date '+%F %T') in $here"

# A message the player sees: the terminal, or a dialog when there is none.
fail() {
    echo "ERROR: $1"
    if [ "$interactive" = 0 ]; then
        local text="$1"$'\n\n'"Log: $log"
        if command -v kdialog >/dev/null; then
            kdialog --title "$title" --error "$text"
        elif command -v zenity >/dev/null; then
            zenity --error --title "$title" --text "$text"
        elif command -v notify-send >/dev/null; then
            notify-send "$title" "$text"
        fi
    fi
    exit 1
}

# A disc image itself; else the folder if it holds default.xbe (any case), a
# folder one level down that does, or a disc image in either -- so picking the
# folder above the disc, or the one holding the image, also works.
find_disc() {
    local dir="$1" sub
    case "${dir,,}" in
        *.iso|*.xiso) [ -f "$dir" ] && { (cd "$(dirname "$dir")" && printf '%s/%s\n' "$(pwd)" "$(basename "$dir")"); return 0; } ;;
    esac
    [ -d "$dir" ] || return 1
    if [ -n "$(find -L "$dir" -maxdepth 1 -iname default.xbe -print -quit 2>/dev/null)" ]; then
        (cd "$dir" && pwd)
        return 0
    fi
    sub="$(find -L "$dir" -mindepth 2 -maxdepth 2 -iname default.xbe -print -quit 2>/dev/null)"
    if [ -z "$sub" ]; then
        sub="$(find -L "$dir" -maxdepth 2 -type f \( -iname '*.iso' -o -iname '*.xiso' \) -print -quit 2>/dev/null)"
        [ -n "$sub" ] || return 1
        (cd "$(dirname "$sub")" && printf '%s/%s\n' "$(pwd)" "$(basename "$sub")")
        return 0
    fi
    (cd "$(dirname "$sub")" && pwd)
}

pick_folder() {
    local prompt="Choose the Turok: Evolution (USA) disc folder (it holds default.xbe) or the folder with its .iso"
    if command -v kdialog >/dev/null; then
        kdialog --title "$prompt" --getexistingdirectory "$HOME"
    elif command -v zenity >/dev/null; then
        zenity --file-selection --directory --title "$prompt" --filename "$HOME/"
    else
        return 1
    fi
}

disc=""
if [ $# -gt 0 ] && [ "${1#-}" = "$1" ]; then
    disc="$(find_disc "$1")" || fail "No default.xbe or disc image in \"$1\". Give the extracted USA disc folder (the one that holds default.xbe) or its .iso."
    shift
elif [ -n "${RECOMP_DISC:-}" ]; then
    disc="$(find_disc "$RECOMP_DISC")" || fail "No default.xbe or disc image in RECOMP_DISC=\"$RECOMP_DISC\"."
elif [ -f "$saved" ] && disc="$(find_disc "$(cat "$saved")")"; then
    :
elif disc="$(find_disc "$here")"; then
    :
else
    disc=""
    choice="$(pick_folder)" || choice=""
    if [ -z "$choice" ]; then
        command -v kdialog >/dev/null || command -v zenity >/dev/null ||
            fail "No disc folder given. Run: ./play.sh \"/path/to/Turok - Evolution (USA)\""
        fail "No disc folder chosen. Run play.sh again and choose the extracted USA disc folder (the one that holds default.xbe) or the folder with its .iso."
    fi
    disc="$(find_disc "$choice")" || fail "No default.xbe or disc image in \"$choice\". Choose the extracted USA disc folder (the one that holds default.xbe) or the folder with its .iso."
fi
echo "disc: $disc"
# A disc image is imported once (a minute or two); say so when there is no
# terminal to show the progress.
if [ -f "$disc" ] && [ "$interactive" = 0 ]; then
    msg="Importing the disc image once; the game starts when it is done."
    if command -v kdialog >/dev/null; then kdialog --title "$title" --passivepopup "$msg" 15 &
    elif command -v notify-send >/dev/null; then notify-send "$title" "$msg"
    fi
fi
mkdir -p "$config_dir" && printf '%s\n' "$disc" > "$saved"

command -v python3 >/dev/null || fail "python3 is not installed."

# Steam starts non-Steam games with its runtime's older libraries first on
# LD_LIBRARY_PATH; this build is made for the system's own libraries.
if [ -n "${LD_LIBRARY_PATH:-}" ]; then
    kept=""
    IFS=: read -ra dirs <<< "$LD_LIBRARY_PATH"
    for d in "${dirs[@]}"; do
        case "$d" in
            *steam-runtime*|*ubuntu12_32*|*ubuntu12_64*|"") ;;
            *) kept="${kept:+$kept:}$d" ;;
        esac
    done
    if [ "$kept" != "$LD_LIBRARY_PATH" ]; then
        echo "dropped Steam runtime entries from LD_LIBRARY_PATH"
        if [ -n "$kept" ]; then export LD_LIBRARY_PATH="$kept"; else unset LD_LIBRARY_PATH; fi
    fi
fi

missing="$(ldd "$here/turok_evolution" 2>&1 | awk '/not found/ {print $1}' | tr '\n' ' ')"
[ -z "$missing" ] || fail "Missing libraries: $missing(the system needs SDL2, OpenSSL 3 and glibc 2.38 or newer)."
if ldd "$here/turok_evolution" 2>&1 | grep -q "version .* not found"; then
    fail "This system's libraries are too old: $(ldd "$here/turok_evolution" 2>&1 | grep -m1 'version .* not found' | sed 's/^[[:space:]]*//')"
fi

started=$SECONDS
python3 "$here/run_linux.py" --executable "$here/turok_evolution" "$disc" "$@"
status=$?
echo "exit status $status"
# No Vulkan, and nothing else to draw with: the game says why and stops.
reason="$(sed -n 's/^\[GPU\] \(Vulkan could not start: .*\)/\1/p' "$log" | tail -n 1)"
[ "$status" -eq 0 ] || [ -z "$reason" ] || fail "$reason"
# A quick non-zero exit is a start-up failure: show the tail of the log.
# Not when it was stopped on purpose (SIGTERM from Steam, or Ctrl+C).
if [ "$status" -ne 0 ] && [ "$status" -ne 143 ] && [ "$status" -ne 130 ] &&
   [ $((SECONDS - started)) -lt 20 ]; then
    fail "The game stopped while starting (exit status $status). Last lines:"$'\n'"$(tail -n 6 "$log" | head -n 5)"
fi
exit "$status"
