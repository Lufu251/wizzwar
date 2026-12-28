#!/bin/bash
# Makes the moving pictures of the README: six spells, and three short fights. Takes about a minute.
# Usage: scripts/readme_pictures.sh [NAME...]    beam lightning rock ring nova meteor gameplay banner. Without names: all
# Needs a release build, ImageMagick and ffmpeg.
set -euo pipefail
cd "$(dirname "$0")/.."
export game=${GAME:-build/release/bin/wizzwar} out=${OUT:-docs/images} tmp
tmp=$(mktemp -d); trap 'rm -r "$tmp"' EXIT
mkdir -p "$out"

film() { # NAME SECONDS FRAMES PER_SECOND: the lines for a script
    for ((i = 0; i < $3; ++i)); do echo "shot $tmp/$1/$(printf %03d "$i").png"; echo "wait $2"; done
}
spell() { # NAME MAP FRAMES EXTRA_LINE CAST ELEMENT...    look: which of the eight wizards
    local n=$1 map=$2 frames=$3 extra=$4 cast=$5; shift 5
    mkdir "$tmp/$n"
    { echo "preset high"; echo "arena $map"; echo "look $look"; echo "$extra"; echo "zoom 0.6"; echo "gallery $cast ${strength:-0} 5 0 1 $*"; echo "wait 2.6"; film "$n" 0.034 "$frames"; echo quit; } >"$tmp/$n.txt"
    "$game" --headless --step 60 --size 1920x1080 --script "$tmp/$n.txt" >"$tmp/$n.log" 2>&1 || { tail -3 "$tmp/$n.log"; return 1; }
    # The caster stands left of the middle, the dummies to the right
    ffmpeg -loglevel error -y -framerate 20 -i "$tmp/$n/%03d.png" -vf "crop=960:540:660:200,scale=480:270:flags=lanczos" -c:v libwebp_anim -loop 0 -quality 72 -compression_level 6 "$out/$n.webp"
}
gameplay() { # three fights of eight, one after the other
    mkdir "$tmp/gameplay"
    local k=0
    for f in "sunken_ruins 7 3.2" "ember_rift 3 4.0" "moonwell 5 3.0"; do
        read -r map seed from <<<"$f"
        mkdir "$tmp/fight$k"
        { echo "preset high"; echo "arena $map"; echo "fight $map $seed"; echo "wait $from"; film "fight$k" 0.046 72; echo quit; } >"$tmp/fight$k.txt"
        "$game" --headless --step 60 --size 1600x900 --script "$tmp/fight$k.txt" >"$tmp/fight$k.log" 2>&1 &
        k=$((k + 1))
    done
    wait
    local n=0
    for f in "$tmp"/fight[0-2]/*.png; do ln "$f" "$tmp/gameplay/$(printf %03d $n).png"; n=$((n + 1)); done
    ffmpeg -loglevel error -y -framerate 16 -i "$tmp/gameplay/%03d.png" -vf "scale=800:450:flags=lanczos" -c:v libwebp_anim -loop 0 -quality 62 -compression_level 6 "$out/gameplay.webp"
}
banner() {
    { echo "preset high"; echo "wait 0.2"; echo "arena pumpkin_hollow"; echo "shields 1"; echo "view 0 12.5 3.6 -0.13"; echo "wait 2.2"; echo "shot $tmp/banner.png"; echo quit; } >"$tmp/banner.txt"
    "$game" --headless --step 60 --size 1600x800 --script "$tmp/banner.txt" >"$tmp/banner.log" 2>&1
    magick "$tmp/banner.png" -font assets/fonts/LilitaOne-Regular.ttf -gravity north -pointsize 150 -fill '#16102a' -stroke '#16102a' -strokewidth 22 -annotate +0+42 Wizzwar -fill '#ffd25a' -stroke none -annotate +0+42 Wizzwar \
        -pointsize 40 -fill '#16102a' -stroke '#16102a' -strokewidth 9 -annotate +0+228 'Mix elements. Blast your friends. Say sorry later.' -fill white -stroke none -annotate +0+228 'Mix elements. Blast your friends. Say sorry later.' -quality 88 "$out/banner.jpg"
}
one() {
    case $1 in
    beam) look=0 strength=0.5 spell beam overgrown_monastery 38 "mirror 1" 0 arcane arcane lightning ;;
    lightning) look=3 spell lightning crystal_cavern 35 "" 0 lightning lightning fire ;;
    rock) look=1 strength=1 spell rock sunken_courtyard 48 "" 0 earth earth fire ;;
    ring) look=5 spell ring shattered_span 35 "" 1 shield earth fire ;;
    nova) look=4 spell nova frostmere 52 "" 3 cold cold arcane ;;
    meteor) look=6 spell meteor pumpkin_hollow 94 "" 3 fire fire earth ;;
    gameplay) gameplay ;;
    banner) banner ;;
    *) echo "unknown picture $1"; exit 1 ;;
    esac && echo "$out/$1"
}
export -f film spell gameplay banner one
[ $# -gt 0 ] || set -- gameplay beam lightning rock ring nova meteor banner
printf '%s\n' "$@" | xargs -P 4 -I{} bash -c 'one {}'
