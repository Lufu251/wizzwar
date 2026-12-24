#!/bin/bash
# Runs every test in its own process, several at a time. Tests called maps_* look at each map separately, so they run once per map.
# Usage: scripts/test.sh [-v] [-k text] [path to wizzwar_tests]
#   -v: show the output of all tests, not only of failed ones     -k: only tests with this in their name
only=
while :; do
    case "$1" in
    -v) verbose=1; shift ;;
    -k) only=$2; shift 2 ;;
    *) break ;;
    esac
done
export bin=${1:-build/linux/bin/wizzwar_tests} verbose
tmp=$(mktemp -d); export tmp
trap 'rm -r "$tmp"' EXIT
one() {
    name=${1%%@*}; map=${1#*@}
    [ "$map" != "$1" ] && export WZ_MAP="$map"
    if "$bin" "=$name" >"$tmp/$1" 2>&1; then
        [ -n "$verbose" ] && grep -vE '^\[[0-9:]+\]|^1 tests, 0 failed' "$tmp/$1"
        echo "$1" >>"$tmp/.passed"
    else
        echo "== FAILED: $1"; cat "$tmp/$1"; echo "$1" >>"$tmp/.failed"
    fi
}
maps=$(ls data/maps/*.json | xargs -n1 basename | sed 's/.json$//')
{
    "$bin" --list | grep '^net_'                # these run in real time, so they start first
    "$bin" --list | grep '^maps_' | while read -r t; do for m in $maps; do echo "$t@$m"; done; done
    "$bin" --list | grep -v '^net_\|^maps_'
} | grep -e "$only" >"$tmp/.jobs"
jobs_max=$(( $(nproc) * 3 / 4 )); [ "$jobs_max" -lt 2 ] && jobs_max=2
while read -r t; do
    while [ "$(jobs -r | wc -l)" -ge "$jobs_max" ]; do sleep 0.02; done
    (one "$t") &
done <"$tmp/.jobs"
wait
total=$(wc -l <"$tmp/.jobs"); passed=$(cat "$tmp/.passed" 2>/dev/null | wc -l)
echo "$passed of $total test runs passed"
[ "$passed" = "$total" ]
