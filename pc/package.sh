#!/bin/sh
# package.sh folder win.exe linux SDL2-licence : makes the two zips that are handed out, without game files.
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
out=$1
for system in Windows Linux; do
    to="$out/$system/DirtTrack"
    mkdir -p "$to/dtr1" "$to/dtr2" "$to/leadfoot" "$to/licenses"
    cp "$here/pc/README.txt" "$to/"
    cp "$here/LICENSE" "$to/licenses/DirtTrack.txt"
    cp "$here"/licenses/* "$to/licenses/"
    cp "$4" "$to/licenses/SDL2.txt"
    echo "Put data.pf, min.pf, store.pf and patch.pf of Dirt Track Racing here." > "$to/dtr1/PUT-GAME-FILES-HERE.txt"
    echo "Put data.pf, min.pf and store.pf of Leadfoot here." > "$to/leadfoot/PUT-GAME-FILES-HERE.txt"
    echo "Put data.pf, min.pf and store.pf of Dirt Track Racing 2 here." > "$to/dtr2/PUT-GAME-FILES-HERE.txt"
done
cp "$2" "$out/Windows/DirtTrack/DirtTrack.exe"
cp "$3" "$out/Linux/DirtTrack/DirtTrack"
chmod +x "$out/Linux/DirtTrack/DirtTrack"
sed -i 's/$/\r/' "$out/Windows/DirtTrack/README.txt"
(cd "$out/Windows" && zip -qr "$out/Dirt-Track-Windows.zip" DirtTrack)
(cd "$out/Linux" && zip -qr "$out/Dirt-Track-Linux.zip" DirtTrack)
