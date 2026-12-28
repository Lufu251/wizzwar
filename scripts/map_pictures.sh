#!/bin/bash
# Takes the pictures of the maps for the lobby and the README. Run it again after changing a map or its look, then build once more.
# Usage: scripts/map_pictures.sh [MAP...]     without names: all maps. Needs a built client and ImageMagick.
cd "$(dirname "$0")/.." || exit 1
tmp=$(mktemp -d); trap 'rm -r "$tmp"' EXIT
mkdir -p assets/maps
[ $# -gt 0 ] || set -- $(ls data/maps/*.json | xargs -n1 basename | sed 's/.json$//')
for m in "$@"; do
    [ -f "data/maps/$m.json" ] || { echo "There is no data/maps/$m.json. Maps belong into the data folder of the source code, see docs/modding.md" >&2; exit 1; }
done
one() {
    # The camera stands higher over larger maps
    read -r z h < <(sed -n 's/.*"bounds": *{"\(rect\|circle\)": *\[*\([0-9.]*\)[, ]*\([0-9.]*\).*/\2 \3/p' "data/maps/$1.json" |
        LC_ALL=C awk '{ d = $2 == "" ? $1 : $2; k = $1 / 29; if (d / 18.5 > k) k = d / 18.5; printf "%.2f %.2f\n", 24 * k, 41 * k }')
    printf '%s\n' "wait 0.3" "arena $1" "empty 1" "view 0 $z $h -1.03" "wait 1.5" "shot $tmp/$1.png" "wait 0.3" "quit" >"$tmp/$1.txt"
    timeout 60 build/linux/bin/wizzwar --headless --size 1920x1190 --script "$tmp/$1.txt" >"$tmp/$1.log" 2>&1
    magick "$tmp/$1.png" -resize 960x -strip -quality 88 "assets/maps/$1.jpg" && echo "assets/maps/$1.jpg" || cat "$tmp/$1.log"
}
while [ $# -gt 0 ]; do # three at a time, they share the graphics card
    for m in "${@:1:3}"; do one "$m" & done
    wait
    shift $(($# < 3 ? $# : 3))
done
