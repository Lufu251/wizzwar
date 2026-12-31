#!/bin/bash
# Photographs the whole interface: every screen, busy fights on bright and dark maps, small and large, other keys, all team colours.
# Fights are real ones against bots, so they look a little different every time. Takes about a minute.
# Usage: scripts/ui_pictures.sh NAME [PART...]   pictures in build/ui/NAME. BIN=folder of another build
#        scripts/ui_pictures.sh --side A B       the pictures that both have side by side, in build/ui/A-B. Needs ImageMagick
set -euo pipefail
cd "$(dirname "$0")/.."
if [ "${1:-}" = --side ]; then
    out=build/ui/$2-$3; mkdir -p "$out"
    for a in "build/ui/$2"/*.png; do
        n=$(basename "$a"); b=build/ui/$3/$n
        [ -f "$b" ] && echo "$a $b $out/${n%.png}.jpg"
    done | xargs -P 8 -L1 bash -c '"$(command -v magick || echo convert)" "$0" "$1" -resize 960x +append -quality 88 "$2"'
    echo "$(ls "$out" | wc -l) pairs in $out"
    exit
fi
export dir=build/ui/${1:?name} bin=${BIN:-build/linux/bin}; shift
export tmp; tmp=$(mktemp -d); trap 'rm -r "$tmp"' EXIT
mkdir -p "$dir"
export new=; grep -q showEmotes "$bin/wizzwar" && new=1 # what 1.4.0 did not know yet
export bots=; grep -q botStrength "$bin/wizzwar_server" && bots=1 # what 1.5.1 did not know yet
export looks=; grep -q 'Surprise me' "$bin/wizzwar" && looks=1 # these three as well
export nights=; grep -q 'Begin the night' "$bin/wizzwar" && nights=1
export maps=; grep -q "Change map" "$bin/wizzwar" && maps=1
export hosts=; grep -q 'Friends over the internet' "$bin/wizzwar" && hosts=1
shot() { echo "shot $dir/$1.png"; }
play() { # NAME, the script comes from the standard input
    { echo "preset high"; cat; echo quit; } >"$tmp/$1.txt"
    timeout "${LIMIT:-100}" "$bin/wizzwar" --headless --size "${SIZE:-1920x1080}" --script "$tmp/$1.txt" >"$tmp/$1.log" 2>&1 || { echo "$1 failed:"; tail -3 "$tmp/$1.log"; }
}
menus() { # NAME SIZE
    { echo "ui $2"; echo "wait 0.8"; shot "$1_main"
      for s in ${bots:+play} ${nights:+night} ${hosts:+host internet} connect ${maps:+maps} training settings spellbook magicks ${looks:+wizard}; do echo "screen $s"; echo "wait 0.5"; shot "$1_$s"; done
      if [ -n "$new" ]; then
          echo "screen settings"
          for t in 1 2 3; do echo "tab $t"; echo "wait 0.3"; shot "$1_settings$t"; done
          echo "screen spellbook"
          i=0; for b in "0 shield arcane fire" "0 fire fire earth" "0 arcane cold" "1" "2" "3" "4"; do echo "book $b"; echo "wait 0.3"; shot "$1_book$((++i))"; done
      fi; } | play "$1"
}
training() { # NAME MAP SIZE [more commands first]
    { echo "ui $3"; echo -e "${4:-}"; echo "magicks haste meteorStorm frostNova"; echo "training $2"; echo "wait 2.5"; echo "dummies 6 mixed 0 reset"; echo "wait 0.6"
      echo "press lightning arcane fire"; echo "wait 0.15"; shot "$1_queue"
      echo "press magick"; echo "wait 0.8"; echo "press shield fire"; echo "press self"; echo "wait 0.9"; echo "press shield life"; echo "press self"; echo "wait 0.6"
      echo "press fire fire"; echo "aimrel 6 0"; echo "hold cast"; echo "wait 0.5"; shot "$1_effects"; echo "release cast"; echo "wait 0.3"; echo "press clear shield arcane cold"; echo "press cast"; echo "wait 1.2"; echo "aimrel 6 0"; echo "hold move"; echo "wait 0.6"; echo "release move"; shot "$1_frozen"; echo "press water cold" # onto their own freezing mine
      if [ -n "$new" ]; then echo "aimrel 3 2"; echo "press ping"; echo "wait 0.3"; shot "$1_ping"; echo "move 960 540"; echo "hold ping"; echo "wait 0.4"; echo "move 1100 540"; echo "wait 0.1"; shot "$1_wheel"; echo "release ping"; fi
      for i in 1 2 3 4 5 6; do echo "wait 0.8"; shot "$1_fight$i"; done
      echo "pause"; echo "wait 0.3"; shot "$1_pause"; } | play "$1"
}
lessons() { # NAME SIZE: every lesson, the list, the end, and the first match up to its results
    grep -q 'First match' "$bin/wizzwar" || return 0 # nor did it know the list of lessons
    local b=$tmp/$1.bin; mkdir "$b"; cp -r "$bin"/{assets,shaders,data,wizzwar} "$b"
    sed -i 's/"killsToWin": [0-9]*/"killsToWin": 1/' "$b/data/balance/match.json"
    { echo "ui $2"; echo "screen tutorial"; echo "wait 1"; shot "$1_list"; for i in 01 02 03 04 05 06 07 08 09 10 11 12; do echo "tutorial start $((10#$i))"; echo "wait 2.5"; shot "$1_$i"; done
      echo "tutorial skip"; echo "wait 1.5"; shot "$1_end"; echo "tutorial first"; echo "wait 5"; shot "$1_match"; echo results; echo "wait 3"; shot "$1_results"; } | bin=$b play "$1"
}
tutorial() {
    { echo "tutorial start"; echo "wait 2.5"; shot tutorial_1; echo "tutorial skip"; echo "wait 1.5"; shot tutorial_2; echo "tutorial skip"; echo "tutorial skip"; echo "wait 1.5"; shot tutorial_3; echo pause; echo "wait 0.3"; shot tutorial_pause; } | play tutorial
}
match() { # NAME MODE PORT MAP SIZE [more commands first]
    local d=$tmp/$1.data; cp -r data "$d"
    sed -i 's/"matchEndDelay": 10/"matchEndDelay": 7/; s/"roundsToWin": [0-9]*/"roundsToWin": 2/; s/"scoreToWin[A-Za-z]*": [0-9]*/&/' "$d/balance/match.json"
    python3 -I - "$d/server.json" "$3" "$2" "$4" <<'X'
import re, sys
p, port, mode, m = sys.argv[1:]; s = open(p).read()
s = s.replace('27500', port).replace('"timeLimitSeconds": 0', '"timeLimitSeconds": 24').replace('"matchLog": "matches"', '"matchLog": ""').replace('"mode": "map"', '"mode": "%s"' % mode).replace('"fitMapsToPlayers": true', '"fitMapsToPlayers": false')
s = re.sub(r'"mapRotation": \[.*?\]', '"mapRotation": ["%s"]' % m, s, flags=re.S)
open(p, 'w').write(s)
X
    "$bin/wizzwar_server" --data "$d" >"$tmp/$1.server" 2>&1 & local server=$!
    (sleep 3; exec "$bin/wizzwar_bots" "127.0.0.1:$3" 7) >"$tmp/$1.bots" 2>&1 & local bots=$! # we come first, otherwise they begin without us
    sleep 0.7
    { echo "ui $5"; echo -e "${6:-}"; echo "join 127.0.0.1:$3"; echo "players 8"; echo "lobby wait"; echo "wait 0.6"; shot "$1_lobby"; echo ready; echo "wait 0.5"; shot "$1_countdown"
      for i in 01 02 03 04 05 06 07 08 09 10 11; do for k in 1 2 3; do echo "press lightning lightning"; echo "aimrel 3 1"; echo "press cast"; echo "wait 0.7"; done; shot "$1_$i"
          [ $i = 03 ] && [ "$2" = lws ] && for k in 1 2 3 4; do echo "press clear shield arcane arcane"; echo "aimrel 6 0"; echo "press cast"; echo "wait 1.2"; echo "hold move"; echo "wait 0.6"; echo "release move"; done # over their own mines and out of the round: now we watch
          [ $i = 05 ] && [ -n "$new" ] && { echo "move 960 540"; echo "hold emote"; echo "wait 0.35"; echo "move 1060 480"; echo "wait 0.05"; shot "$1_emotes"; echo "release emote"; }
          [ $i = 06 ] && { echo "hold scoreboard"; echo "wait 0.2"; shot "$1_board"; echo "release scoreboard"; }
      done; } | play "$1"
    kill $server $bots 2>/dev/null || true; wait 2>/dev/null || true
}
alone() { # NAME MODE MAP SIZE: against bots, to the results. The results come after three kills or one round
    [ -n "$bots" ] || return 0
    local b=$tmp/$1.bin; mkdir "$b"; cp -r "$bin"/{assets,shaders,data,wizzwar} "$b"
    sed -i 's/"killsToWin": [0-9]*/"killsToWin": 3/; s/"roundsToWin": [0-9]*/"roundsToWin": 1/; s/"scoreToWin\([A-Za-z]*\)": [0-9]*/"scoreToWin\1": 20/' "$b/data/balance/match.json"
    { echo "ui $4"; echo "play 8 normal $2 $3"; echo ready; echo "wait 4"; shot "$1_fight"; echo "hold scoreboard"; echo "wait 0.2"; shot "$1_board"; echo "release scoreboard"; echo pause; echo "wait 0.3"; shot "$1_pause"; echo pause; echo results; echo "wait 3"; shot "$1_results"; } | bin=$b play "$1"
}
hosting() { # NAME PORT SIZE: a game from the menu with seven others in it, and one that finds the port in use
    [ -n "$hosts" ] || return 0
    (sleep 3.5; exec "$bin/wizzwar_bots" "127.0.0.1:$2" 7) >"$tmp/$1.bots" 2>&1 & local others=$!
    { echo "ui $3"; echo "host $2 8 4"; echo "lobby wait"; echo "wait 0.6"; shot "$1_alone"; echo "players 8"; echo "wait 0.6"; shot "$1_lobby"; echo "screen host"; echo "wait 0.5"; shot "$1_settings"; echo "screen main"; echo leave; echo "wait 0.4"; shot "$1_leave"; echo "wait 2"; } | play "$1" & local host=$!
    sleep 2.5
    { echo "ui $3"; echo "wait 0.3"; echo "host $2 8 4"; echo "wait 0.8"; shot "$1_inuse"; } | play "$1_second"
    wait $host || true; kill $others 2>/dev/null || true; wait 2>/dev/null || true
}
night() { # NAME WIZARDS SIZE: a night with little in it, through a wave, the pause and the Lich to the results
    [ -n "$nights" ] || return 0
    local b=$tmp/$1.bin; mkdir "$b"; cp -r "$bin"/{assets,shaders,data,wizzwar} "$b"
    python3 -I - "$b/data/balance/night.json" <<'X'
import re, sys
s = open(sys.argv[1]).read()
s = re.sub(r'"waves": \[.*\n  \]', '"waves": [ { "thrower": [1, 0.3], "bulwark": [1, 0.3], "frostbinder": [1, 0.3] }, { "lich": [1, 0], "sapper": [1, 0.5], "phases": 3 } ]', s, flags=re.S)
s = re.sub(r'"health": [\d.]+, "damage": [\d.]+,', '"health": 1, "damage": 1,', s) # per wave: so that it is over soon
s = s.replace('"pause": 12,', '"pause": 6,')
open(sys.argv[1], 'w').write(re.sub(r'"health": 720', '"health": 250', s))
X
    { echo "ui $3"; echo "best $2 1"; echo "play $2 normal night"; echo "ready"; for i in 01 02 03 04 05 06 07 08 09 10 11 12; do echo "wait 3.3"; shot "$1_$i"; done
      echo "hold scoreboard"; echo "wait 0.2"; shot "$1_board"; echo "release scoreboard"; echo pause; echo "wait 0.3"; shot "$1_pause"; echo pause; echo results; echo "wait 3.5"; shot "$1_results"; } | LIMIT=200 bin=$b play "$1" # the only one that takes so long
}
foes() { # every enemy in practice
    [ -n "$nights" ] || return 0
    { echo "training ruined_chapel"; echo "wait 2"; for f in thrower frostbinder bulwark sapper mender rusher lich; do n=3; [ $f = lich ] && n=1; echo "dummies $n $f 0 reset"; echo "wait 1.9"; shot "foe_$f"; done; echo pause; echo "wait 0.3"; shot foe_pause; } | play foes
}
part() {
    case $1 in
    alone) alone alone tdm sunken_ruins 1 ;;
    alone160) alone alone160 lws ember_rift 1.6 ;;
    alone60) alone alone60 capture frostmere 0.6 ;;
    hosting) hosting hosting 27615 1 ;;
    hosting160) hosting hosting160 27616 1.6 ;;
    menus) menus menu 1 ;;
    menus60) menus menu60 0.6 ;;
    menus160) menus menu160 1.6 ;;
    train) training train pumpkin_hollow 1 ;;
    bright) training bright frostmere 1 "${new:+learned 1\npalette 1}" ;;
    train60) training train60 frostmere 0.6 ;;
    train160) training train160 forgotten_citadel 1.6 "${new:+palette 2\nbind water F1\nbind life Left Ctrl\nbind shield Keypad 7\nbind cold PageUp\nbind magick Return\nbind clear Backspace}" ;;
    tutorial) tutorial ;;
    lessons) lessons lesson 1 ;;
    lessons160) lessons lesson160 1.6 ;;
    lessons60) lessons lesson60 0.6 ;;
    tdm) match tdm tdm 27611 sunken_courtyard 1 ;;
    capture) match capture capture 27612 frostmere 1 "${new:+palette 1}" ;;
    lws) match lws lws 27613 pumpkin_hollow 1 ;;
    capture160) match capture160 capture 27614 ember_rift 1.6 "${new:+palette 2}" ;;
    night) night night 8 1 ;;
    night160) night night160 4 1.6 ;;
    foes) foes ;;
    *) echo "unknown part $1"; exit 1 ;;
    esac
}
export -f night foes shot play alone hosting menus training tutorial lessons match part
[ $# -gt 0 ] || set -- tdm capture lws capture160 train bright train60 train160 menus menus60 menus160 tutorial lessons lessons160 lessons60 alone alone160 alone60 hosting hosting160 night night160 foes
printf '%s\n' "$@" | xargs -P 8 -I{} bash -c 'part {}'
echo "$(ls "$dir"/*.png | wc -l) pictures in $dir"
