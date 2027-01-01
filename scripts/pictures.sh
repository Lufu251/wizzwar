#!/bin/bash
# Takes the same pictures of all maps and all spells on "High" every time, to see whether a change alters the look.
# Usage: scripts/pictures.sh NAME [maps|spells]  pictures in build/benchmark/pictures/NAME. GAME=another build than build/release
#        scripts/pictures.sh --sheets NAME [KIND...]  all spells of a kind side by side: in colour, in grey, and as somebody sees them who cannot
#                                              tell red from green. No two may look alike. Kinds: spray beam shot bolt burst ward wall storm mine blast magick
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
if [ "${1:-}" = --sheets ]; then
    dir=$out/${2:?name}; shift 2
    [ $# -gt 0 ] || set -- spray beam shot bolt burst ward wall storm mine blast magick
    for kind in "$@"; do
        n=$(ls "$dir"/spell_"${kind}"_*_2.png 2>/dev/null | wc -l); [ "$n" -gt 0 ] || continue
        columns=$((n < 4 ? n : 4)) sheet=$dir/sheet_$kind
        for i in 1 2; do
            args=(); for f in "$dir"/spell_"${kind}"_*_$i.png; do l=$(basename "$f" _$i.png); args+=(-label "${l#spell_"${kind}"_}" "$f"); done
            montage "${args[@]}" -crop "${CROP:-800x520+640+110}" +repage -resize 480x -background '#15131f' -fill white -pointsize 18 -geometry +4+4 -tile "$columns"x "$sheet"_$i.jpg
        done
        "$(command -v magick || echo convert)" "$sheet"_2.jpg -colorspace Gray "$sheet"_grey.jpg
        "$(command -v magick || echo convert)" "$sheet"_2.jpg -colorspace RGB -color-matrix '0.367 0.861 -0.228  0.280 0.673 0.047  -0.012 0.043 0.969' -colorspace sRGB "$sheet"_deutan.jpg
    done
    ls "$dir"/sheet_*.jpg
    exit
fi
dir=$out/${1:?name} only=${2:-}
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
    f=$tmp/s$((n++ % 4)).txt
    case $name in
    blast_*) { echo clean; echo "gallery $cast 0 9 0 1 $spell"; echo "wait 1.4"; echo "push 0.1 -7 0 0"; echo "wait 0.12"; shot "spell_${name}_1"; echo "wait 0.2"; shot "spell_${name}_2"; } >>"$f" ;;
    magick_*) { echo clean; echo "gallery $cast 0 5 0 1 $spell"; echo "wait 0.8"; shot "spell_${name}_1"; echo "wait 0.9"; shot "spell_${name}_2"; } >>"$f" ;;
    burst_*) { echo clean; echo "gallery $cast 0 5 0 1 $spell"; echo "wait 0.53"; shot "spell_${name}_1"; echo "wait 0.15"; shot "spell_${name}_2"; } >>"$f" ;;
    spray_*|beam_*) { echo clean; echo "gallery $cast 1 5 0 1 $spell"; echo "wait 0.6"; shot "spell_${name}_1"; echo "wait 0.7"; shot "spell_${name}_2"; } >>"$f" ;;
    *) { echo clean; echo "gallery $cast 0 5 0 1 $spell"; echo "wait 0.55"; shot "spell_${name}_1"; echo "wait 0.6"; shot "spell_${name}_2"; } >>"$f" ;;
    esac
done <<'S'
spray_fire 0 fire fire
spray_water 0 water water
spray_cold 0 cold cold
spray_steam 0 water fire water fire
beam_arcane 0 arcane arcane
beam_life 0 life life
beam_arcane_fire 0 arcane fire fire
beam_arcane_steam 0 arcane water fire
beam_arcane_cold 0 arcane cold
beam_arcane_water 0 arcane water
beam_arcane_lightning 0 arcane lightning
beam_life_fire 0 life fire
beam_life_water 0 life water
beam_life_cold 0 life cold
beam_life_lightning 0 life lightning
shot_earth 0 earth earth
shot_earth_fire 0 earth fire fire
shot_earth_water 0 earth water
shot_earth_cold 0 earth cold
shot_earth_arcane 0 earth arcane
shot_earth_life 0 earth life
shot_earth_steam 0 earth water fire
shot_ice 0 water cold water cold
shot_ice_earth 0 water cold earth
shot_ice_arcane 0 water cold arcane
bolt_lightning 0 lightning lightning
bolt_lightning_fire 0 lightning fire
bolt_lightning_cold 0 lightning cold
bolt_lightning_steam 0 water fire lightning
burst_water 1 water water
burst_life 1 life life
burst_cold 1 cold cold
burst_lightning 1 lightning lightning
burst_arcane 1 arcane arcane
burst_earth 1 earth earth
burst_fire 1 fire fire
burst_steam 1 water fire
burst_ice 1 water cold
ward_shield 1 shield
ward_water 1 shield water
ward_life 1 shield life
ward_cold 1 shield cold
ward_lightning 1 shield lightning
ward_arcane 1 shield arcane
ward_earth 1 shield earth
ward_fire 1 shield fire
ward_steam 1 shield water fire
ward_ice 1 shield water cold
wall_barrier 0 shield
wall_earth 0 shield earth
wall_ice 0 shield water cold
wall_earth_fire 0 shield earth fire
wall_earth_arcane 0 shield earth arcane
wall_earth_cold 0 shield earth cold
wall_ice_arcane 0 shield water cold arcane
storm_fire 0 shield fire
storm_water 0 shield water
storm_cold 0 shield cold
storm_lightning 0 shield lightning
storm_steam 0 shield water fire
mine_arcane 0 shield arcane
mine_life 0 shield life
mine_fire 0 shield arcane fire
mine_water 0 shield arcane water
mine_cold 0 shield arcane cold
mine_lightning 0 shield arcane lightning
mine_steam 0 shield arcane water fire
blast_arcane 0 shield arcane
blast_life 0 shield life
blast_fire 0 shield arcane fire
blast_water 0 shield arcane water
blast_cold 0 shield arcane cold
blast_lightning 0 shield arcane lightning
blast_steam 0 shield arcane water fire
magick_teleport 2 lightning lightning arcane
magick_haste 2 lightning arcane fire
magick_swap 2 arcane arcane lightning
magick_meteors 2 fire fire earth
magick_thunderbolt 2 lightning lightning lightning
magick_blizzard 2 cold cold earth
magick_rain 2 water water arcane
magick_vortex 2 arcane arcane arcane
magick_nova 2 cold cold arcane
magick_earthquake 2 earth earth arcane
magick_sanctuary 2 life life shield
magick_nullify 2 arcane arcane shield
S
{ echo "arena sunken_courtyard"; echo "shields 1"; echo "wait 0.6"; shot wards; echo "shields 0"; } >>"$tmp/s0.txt"
case $only in maps) rm "$tmp"/s*.txt ;; spells) rm "$tmp"/[0-9].txt ;; esac
for t in "$tmp"/*.txt; do { echo "wait 0.1"; case $t in */s*) echo "arena ${ARENA:-sunken_courtyard}";; esac; cat "$t"; echo quit; } >"$t.run"; done
ls "$tmp"/*.run | xargs -P 4 -I{} "$game" --headless --step 60 --size 1920x1080 --script {} >"$dir/log" 2>&1
grep -i "^error" "$dir/log" || true
echo "$(ls "$dir"/*.png | wc -l) pictures in $dir"
