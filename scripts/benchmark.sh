#!/bin/bash
# Measures start-up, loading and drawing in fixed scenes that are the same in every run, on all three presets at 1920x1080.
# Usage: scripts/benchmark.sh [NAME]             results in build/benchmark/NAME.txt, takes about a minute and a half
#        scripts/benchmark.sh --compare A B      two results side by side
# Close other programs that use the graphics card first. Needs python3.
set -euo pipefail
cd "$(dirname "$0")/.."
out=build/benchmark runs=${RUNS:-3} size=${SIZE:-1920x1080}
mkdir -p "$out"
table() { python3 -I - "$out" "$@" <<'P'
import json, re, statistics as st, sys
out, what, *a = sys.argv[1:]
def pct(x, y): return f"{(y - x) / x * 100:+6.1f} %" if x else "      -"
if what == "compare":
    A, B = (json.load(open(f"{out}/{n}.json")) for n in a)
    print(f"{'':34}{a[0][:12]:>12}{a[1][:12]:>12}   change   (spread)")
    for k, v in A["values"].items():
        if k in B["values"]:
            w = B["values"][k]
            print(f"{k:34}{v['v']:12.2f}{w['v']:12.2f} {pct(v['v'], w['v'])}   ({max(v['s'], w['s']):.1f} %)")
    sys.exit()
name, raw = a
got = {}
def add(k, v): got.setdefault(k, []).append(float(v))
info = ""
for block in open(raw).read().split("== ")[1:]:
    preset, text = block.split("\n", 1)
    for l in text.splitlines():
        if m := re.search(r"graphics: (.*)", l): info = m[1]
        elif m := re.search(r"start-up: (\d+) ms.*graphics (\d+), of it pipelines (\d+); sounds (\d+); models (\d+); first map (\d+)", l):
            p = "first ever start" if preset == "cold" else "start"
            if preset == "loading": continue
            for n, v in zip(["total", "graphics", "  pipelines", "sounds", "models", "first map"], m.groups()): add(f"{p}: {n}", v)
        elif preset == "loading" and (m := re.search(r"map (\w+): .* made in (\d+) ms, sent in (\d+) ms", l)): add(f"load_{m[1]}: until it is shown", int(m[2]) + int(m[3]))
        elif m := re.match(r"MEMORY (\S+) program ([\d.]+) MB graphics ([\d.]+) MB", l): add(f"{preset} memory: program MB", m[2]); add(f"{preset} memory: graphics MB", m[3])
        elif m := re.match(r"PERF (\S+) (.+?) +avg ([\d.]+) p95 ([\d.]+) p99 ([\d.]+) max ([\d.]+) over16.7 (\d+)", l):
            scene, col, avg, p95, p99, top, slow = m.groups()
            if scene.startswith("load"):
                if col == "frame": add(f"{scene}: longest frame", top)
            elif preset == "cold": pass
            elif col == "frame":
                for n, v in zip(["average", "p95", "p99", "longest", "over 16.7"], [avg, p95, p99, top, slow]): add(f"{preset} {scene}: frame {n}", v)
            elif col.startswith("CPU"): add(f"{preset} {scene}: {col}", avg)
            else: add(f"{preset} {scene}: {'GPU' if col == 'GPU total' else '  ' + col}", avg)
values = {k: {"v": st.median(v), "s": (max(v) - min(v)) / st.median(v) * 100 if st.median(v) else 0} for k, v in got.items()}
json.dump({"info": info, "values": values}, open(f"{out}/{name}.json", "w"), indent=1)
lines = [f"{name}: {info}", "Median of all runs in milliseconds, in brackets how far the runs were apart", ""] + [f"{k:34}{v['v']:12.2f}   ({v['s']:.1f} %)" for k, v in values.items()]
open(f"{out}/{name}.txt", "w").write("\n".join(lines) + "\n")
print("\n".join(lines))
P
}
if [ "${1:-}" = --compare ]; then table compare "$2" "$3"; exit; fi
name=${1:-$(date +%Y-%m-%d-%H%M)}
[ -f build/release/build.ninja ] || cmake --preset release >/dev/null
cmake --build --preset release >"$out/build.log" 2>&1 || { tail -20 "$out/build.log"; exit 1; }
game=build/release/bin/wizzwar
tmp=$(mktemp -d); trap 'rm -r "$tmp"' EXIT
scene() { echo "wait 1"; echo "perf start"; echo "wait ${2:-10}"; echo "perf report $1"; } # one second to warm up
maps=$(ls data/maps/*.json | xargs -n1 basename | sed 's/.json$//')
for preset in low medium high; do
    {
        echo "preset $preset"; echo "wait 0.1"
        echo "arena sunken_ruins"; scene calm
        echo "arena sunken_courtyard"; echo "gallery 3 0 5 0 1 fire fire earth"; echo "walls 8"; scene meteors
        echo "fight ember_rift 7"; scene fight_ember 20
        echo "fight harvest_vale 7"; scene fight_vale 20
        echo "perf memory $preset"; echo quit
    } >"$tmp/$preset.txt"
done
{ # in real time, because maps are made in the background
    echo "wait 0.5"
    for m in $maps; do echo "perf start"; echo "arena $m"; echo "wait 0.8"; echo "perf report load_$m"; done
    echo "perf start"; echo "arena sunken_ruins"; echo "wait 0.3"; echo "perf report load_again"; echo quit # it is still in memory
} >"$tmp/loading.txt"
printf '%s\n' "wait 0.1" quit >"$tmp/cold.txt"
run() { echo "== $1"; case $1 in loading) time=(--fps 1000);; *) time=(--step 60);; esac; "$game" --headless "${time[@]}" --size "$size" --script "$tmp/$1.txt"; }
raw=$out/$name.raw
: >"$raw"
mkdir "$tmp/cache" # no pipelines that the driver kept from an earlier start
__GL_SHADER_DISK_CACHE_PATH=$tmp/cache MESA_SHADER_CACHE_DIR=$tmp/cache run cold >>"$raw"
if grep -qiE 'graphics: .*(llvmpipe|lavapipe|swiftshader)' "$raw"; then echo "There is only a software renderer here. Its numbers say nothing about a graphics card."; exit 1; fi
for ((i = 1; i <= runs; ++i)); do for p in low medium high loading; do run $p >>"$raw"; done; done
table result "$name" "$raw"
