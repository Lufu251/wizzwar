#!/bin/bash
# Takes the same pictures of all maps and the main spells on "High" every time, to see whether a change alters the look.
# Usage: scripts/pictures.sh NAME              pictures in build/benchmark/pictures/NAME
#        scripts/pictures.sh --compare A B     how many pixels differ, and by how much at most. Needs ImageMagick
set -euo pipefail
cd "$(dirname "$0")/.."
out=build/benchmark/pictures
if [ "${1:-}" = --compare ]; then
    same=0
    for a in "$out/$2"/*.png; do
        b=$out/$3/$(basename "$a")
        n=$(compare -metric AE "$a" "$b" null: 2>&1 || true); n=${n%% *}
        if [ "$n" = 0 ]; then same=$((same + 1)); continue; fi
        top=$(compare -metric PAE "$a" "$b" null: 2>&1 || true)
        echo "$(basename "$a"): $n pixels differ, at most ${top#* }"
    done
    echo "$same pictures are the same"
    exit
fi
dir=$out/${1:?name}
mkdir -p "$dir"
game=${GAME:-build/release/bin/wizzwar}
tmp=$(mktemp -d); trap 'rm -r "$tmp"' EXIT
shot() { echo "shot $dir/$1.png"; }
i=0
for f in data/maps/*.json; do # four files, so that four runs share the work
    m=$(basename "$f" .json)
    { echo "arena $m"; echo "wait 0.5"; shot "map_$m"; echo "fight $m 7"; echo "wait 6"; shot "fight_$m"; } >>"$tmp/$((i++ % 4)).txt"
done
n=0
while read -r name cast spell; do # one distance, no deaths, normal speed; a picture while it flies and one after it hit
    { echo "gallery $cast 0 5 0 1 $spell"; echo "wait 0.55"; shot "spell_${name}_1"; echo "wait 0.6"; shot "spell_${name}_2"; } >>"$tmp/s$((n++ % 4)).txt"
done <<'S'
spray_fire 0 fire fire
spray_water 0 water water
spray_cold 0 cold cold
steam 0 water fire water fire
rock 0 earth earth
fire_rock 0 earth fire fire
ice_shards 0 water cold water cold
beam_arcane 0 arcane arcane
beam_life 0 life life
beam_fire 0 arcane fire fire
beam_steam 0 arcane water fire
lightning 0 lightning lightning
area_fire 1 fire fire
area_earth 1 earth earth
area_lightning 1 lightning lightning
barrier 0 shield
wall_earth 0 shield earth
wall_ice 0 shield water cold
storm_fire 0 shield fire
storm_lightning 0 shield lightning
mines_arcane 0 shield arcane
mines_life 0 shield life
meteors 3 fire fire earth
S
for t in "$tmp"/*.txt; do { echo "wait 0.1"; case $t in */s*) echo "arena sunken_courtyard";; esac; cat "$t"; echo quit; } >"$t.run"; done
ls "$tmp"/*.run | xargs -P 4 -I{} "$game" --headless --step 60 --size 1920x1080 --script {} >"$dir/log" 2>&1
grep -i "^error" "$dir/log" || true
echo "$(ls "$dir"/*.png | wc -l) pictures in $dir"
