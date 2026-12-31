#!/bin/bash
# Makes the moving pictures of the README: nine tricks on a stage, and real matches between bots. Takes about five minutes.
# Usage: scripts/readme_pictures.sh [NAME...]    beam lightning barrier freeze douse shove mines burst meteor gameplay capture night banner. Without names: all
# Needs a release build, ImageMagick and ffmpeg. When the rules or the bots change, the matches go another way: look for good moments again.
set -euo pipefail
cd "$(dirname "$0")/.."
export game=${GAME:-build/release/bin/wizzwar} out=${OUT:-docs/images} tmp
tmp=$(mktemp -d); trap 'rm -r "$tmp"' EXIT
mkdir -p "$out"

film() { # NAME FRAMES: the lines for a script. Each picture waits 0.05 seconds by itself, so this is about the real speed
    local i
    for ((i = 0; i < $2; ++i)); do echo "shot $tmp/$1/$(printf %03d "$i").png"; done
}
card() { # NAME FRAMES, and the script on the standard input: a small picture. Our wizard stands left of the middle, the others to the right
    mkdir "$tmp/$1"
    { echo "preset high"; cat; film "$1" "$2"; echo quit; } >"$tmp/$1.txt"
    "$game" --headless --step 60 --size 1920x1080 --script "$tmp/$1.txt" >"$tmp/$1.log" 2>&1 || { tail -3 "$tmp/$1.log"; return 1; }
    ffmpeg -loglevel error -y -framerate 20 -i "$tmp/$1/%03d.png" -vf "crop=960:540:${crop:-660:200},scale=480:270:flags=lanczos" -c:v libwebp_anim -loop 0 -quality 72 -compression_level 6 "$out/$1.webp"
}
spell() { # NAME MAP FRAMES EXTRA_LINE CAST ELEMENT...: one spell against dummies. look: which of the eight wizards
    local n=$1 map=$2 frames=$3 extra=$4 cast=$5; shift 5
    printf '%s\n' "arena $map" "look $look" "$extra" "zoom 4" "gallery $cast ${strength:-0} 5 0 1 $*" "wait 2.6" | card "$n" "$frames"
}
stage() { # NAME MAP FRAMES LINE...: wizards who do what the lines say, counted from the first picture. The even ones are friends of ours, and those that are not placed wait far away
    local n=$1 map=$2 frames=$3 i; shift 3
    { echo "stage $map 8"; for i in 0 1 2 3 4 5 6 7; do echo "put $i 60 $((i * 3))"; done; echo "put 0 -2.2 -7"; echo "zoom 4"; printf '%s\n' "$@" | awk '$1 == "cue" { $3 += 1; $4 += 1 } 1'; echo "wait 1"; } | card "$n" "$frames"
}
fights() { # NAME FRAMES QUALITY "MAP MODE BOTS SEED FOLLOW FROM"...: moments of real matches between bots, one after the other. FROM: seconds
    local n=$1 frames=$2 quality=$3 k=0 i=0 f map mode bots seed follow from; shift 3
    mkdir "$tmp/$n"
    for f in "$@"; do
        read -r map mode bots seed follow from <<<"$f"
        mkdir "$tmp/$n$k"
        { echo "preset high"; echo "match $map $mode $bots $seed"; echo "follow $follow"; echo "skip $((from - 6))"; echo "wait 6"; film "$n$k" "$frames"; echo quit; } >"$tmp/$n$k.txt"
        "$game" --headless --step 60 --size 1600x900 --script "$tmp/$n$k.txt" >"$tmp/$n$k.log" 2>&1 || { tail -3 "$tmp/$n$k.log"; return 1; }
        for f in "$tmp/$n$k"/*.png; do ln "$f" "$tmp/$n/$(printf %03d $i).png"; i=$((i + 1)); done
        k=$((k + 1))
    done
    ffmpeg -loglevel error -y -framerate 16 -i "$tmp/$n/%03d.png" -vf "scale=800:450:flags=lanczos" -c:v libwebp_anim -loop 0 -quality "$quality" -compression_level 6 "$out/$n.webp"
}
banner() {
    { echo "preset high"; echo "wait 0.2"; echo "arena pumpkin_hollow"; echo "shields 1"; echo "view 0 12.5 3.6 -0.13"; echo "wait 2.2"; echo "shot $tmp/banner.png"; echo quit; } >"$tmp/banner.txt"
    "$game" --headless --step 60 --size 1600x800 --script "$tmp/banner.txt" >"$tmp/banner.log" 2>&1
    magick "$tmp/banner.png" -font assets/fonts/LilitaOne-Regular.ttf -gravity north -pointsize 150 -fill '#16102a' -stroke '#16102a' -strokewidth 22 -annotate +0+42 Wizzwar -fill '#ffd25a' -stroke none -annotate +0+42 Wizzwar \
        -pointsize 40 -fill '#16102a' -stroke '#16102a' -strokewidth 9 -annotate +0+228 'Mix elements. Blast your friends. Say sorry later.' -fill white -stroke none -annotate +0+228 'Mix elements. Blast your friends. Say sorry later.' -quality 88 "$out/banner.jpg"
}
one() {
    case $1 in
    beam) look=0 strength=0.5 spell beam overgrown_monastery 40 "mirror 1" 0 arcane arcane lightning ;;
    meteor) look=6 spell meteor pumpkin_hollow 90 "" 2 fire fire earth ;;
    lightning) crop=740:200 stage lightning crystal_cavern 54 "put 1 1.6 -7.7" "put 3 3 -6.3" \
        "cue 0 0.3 1.0 cast 5 -7 water water" "cue 0 1.7 1.8 cast 5 -7 lightning lightning lightning" ;;
    freeze) stage freeze sunken_courtyard 74 "put 0 -5.4 -1" "put 1 -1.4 -1" \
        "cue 0 0.3 1.6 cast 5 -1 cold cold" "cue 0 2.0 2.6 cast 5 -1 earth earth" ;;
    barrier) stage barrier moonwell 64 "put 1 3.4 -7" \
        "cue 0 0.3 0.4 cast 5 -7 shield" "cue 1 0.7 2.1 cast -3 -7 fire fire" "cue 0 1.8 2.4 cast 5 -7 earth earth" ;;
    douse) stage douse harvest_vale 58 "put 1 5 -7" \
        "cue 1 0.2 0.3 cast -3 -7 shield fire fire" "cue 0 1.0 2.6 cast 5 -7 water water" ;;
    shove) stage shove shattered_span 44 "put 1 4.6 -7" "cue 0 0.4 1.6 cast 5 -7 water water water" ;;
    mines) stage mines frostmere 60 "put 1 5 -7 30" \
        "cue 0 0.3 0.4 cast 5 -7 shield arcane fire" "cue 1 0.9 3.0 move -3 -7" ;;
    burst) stage burst sunken_ruins 42 "put 1 0.2 -7" "put 3 -3.4 -8.6" "put 5 -3 -5" \
        "cue 0 0.4 0.5 self 5 -7 fire fire earth" ;;
    gameplay) fights gameplay 72 60 "pumpkin_hollow tdm 8 4 0 33" "sunken_ruins tdm 8 3 0 40" "ember_rift tdm 8 5 0 20" ;;
    capture) fights capture 84 58 "frostmere capture 8 6 0 67" ;;
    night) fights night 84 58 "ruined_chapel night 6 2 0 265" ;;
    banner) banner ;;
    *) echo "unknown picture $1"; exit 1 ;;
    esac && echo "$out/$1"
}
export -f film card spell stage fights banner one
[ $# -gt 0 ] || set -- gameplay night capture meteor freeze barrier beam lightning douse shove mines burst banner
printf '%s\n' "$@" | xargs -P 4 -I{} bash -c 'one {}'
