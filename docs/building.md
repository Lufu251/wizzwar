# Building and developing

## Build

You need CMake 3.25+, Ninja, Git, a C++20 compiler (GCC 14+, or Visual Studio 2022) and, on Linux, `curl zip unzip tar pkg-config`. No Vulkan SDK is needed. To play you need a graphics card and driver with Vulkan 1.3.

Get vcpkg into the project folder once. It then downloads and builds all libraries, which takes a while the first time.

```sh
git clone https://github.com/microsoft/vcpkg .vcpkg
git -C .vcpkg checkout 0cd8f102740ded67d1f23db399054666f3b95c90
.vcpkg/bootstrap-vcpkg.sh -disableMetrics     # Windows: .vcpkg\bootstrap-vcpkg.bat -disableMetrics
```

**Linux.** On Debian/Ubuntu first run `sudo apt install libx11-dev libxext-dev libxcursor-dev libxi-dev libxfixes-dev libxrandr-dev libxrender-dev libxtst-dev libwayland-dev libxkbcommon-dev libegl-dev` (on Arch: the matching `libx*`, `wayland` and `libxkbcommon` packages).

```sh
cmake --preset linux && cmake --build --preset linux
scripts/test.sh
```

**Windows**, in the "x64 Native Tools Command Prompt for VS 2022":

```bat
cmake --preset windows && cmake --build --preset windows
```

**Windows .exe built on Linux** with MinGW-w64: use the preset `windows-cross`.

The result is in `build/<preset>/bin`. To give the game to a friend, send them that folder: `wizzwar`, `assets`, `shaders` and `data` belong together.

## Make a release

On Linux with MinGW-w64 (on Arch: `mingw-w64-gcc`), `rsync` and `python3`:

```sh
scripts/release.sh 1.0.1
```

This sets the version, builds the Windows and the Linux version, runs all tests and puts both packages and a draft of the release notes into `build/dist`. It does not commit or upload anything, but prints the steps that are left. The Linux version is built in a small Ubuntu 24.04 in `build/ubuntu`, so that it also starts on systems older than yours. The first run sets that up and takes longer. `scripts/release.sh --clean` deletes it again.

Which number: the last one for fixes, the middle one for new content or when old and new versions cannot play together, the first one for very big changes.

## Run what you built

```sh
build/linux/bin/wizzwar_server     # terminal 1
build/linux/bin/wizzwar            # then Play > Join, address 127.0.0.1
```

For most things **Play** and **Practice** in the main menu are enough. They start the same server inside the game, reachable only from your own computer.

`wizzwar --help` lists the command line options, for example `--connect host:port --name Merla`.

## Test a bad connection

Tick "Simulate a bad connection" under "For testing" when joining, or start with `--sim-latency 100 --sim-loss 2`. This delays, shuffles and drops the real UDP packets below the network library. F3 shows ping, loss and how far the prediction had to be corrected. To see what happens when the connection breaks, end the game with `kill -9` or the task manager and start it again. Use two computers for that: games on the same one share the file that remembers the match (`rejoin.json`, next to the settings).

## How it fits together

| Folder | Content |
| --- | --- |
| `shared` | the simulation, spell rules, data loading and network messages; used by both sides |
| `server` | lobby, matches, reserved places, match files, checks everything clients send. A library for the dedicated server and for training inside the client (`local.cpp`) |
| `client` | Vulkan 1.3 renderer, input, sound, interface, prediction, reconnecting |
| `tests` | rules, spells, matches, training, and real client/server connections with latency, loss and broken connections |

The server runs the only true simulation at 60 ticks per second and sends 30 snapshots per second. Clients send inputs, never results. A client applies its own inputs immediately through the same code as the server (`shared/src/core.cpp`), and replays the unconfirmed ones on top of every snapshot. Other players are shown 100 ms in the past, and the server takes that into account when a beam or lightning is aimed at them.

### Bots

A bot plays inside the match and returns the same `InputCmd` as a player. `shared/src/bot.cpp` is its brain, `shared/src/nav.cpp` finds the ways. What it knows about others comes only from `Eyes`: the state of the world as many ticks ago as its reaction takes, and only what was inside the part of the ground that every player sees (`shared/src/view.hpp`). Tests make sure of both. On the server a bot is a `Seat` without a `Client`, so taking over in either direction only changes who sends the inputs.

`scripts/test.sh -v -k bots_ build/release/bin/wizzwar_tests` lets bots of different strengths fight each other and plays matches with eight of them on every map. `WZ_MATCHES=20` plays more.

### Dummies and the tutorial

A dummy is a wizard whose inputs come from a `Brain` (`shared/src/brain.cpp`) instead of the network: it looks at the world and returns the same `InputCmd` a player sends, so it follows the same rules and cooldowns. It is simple on purpose: it is there to be hit.

The lessons are in `client/src/tutorial.cpp`: one sentence per task, the map, the dummies, the keys to press next, and what counts as done. Only what the server confirms counts, except cancelling elements, which happens before anything is sent. The tutorial runs on the training server; the interface only draws it: the sentence at the top, the next keys at the feet of the wizard, an arrow above the target. Each lesson can be started alone, so the tests play them in three parts at the same time.

### The interface

Dear ImGui draws everything; there are no image files. The menus are ImGui windows, the display in a match is drawn by hand.

| File in `client/src` | Content |
| --- | --- |
| `style.hpp` | the only place for colours, text sizes, spacing and the team colours. The tests check contrast and size |
| `ui_widgets.cpp` | the shared parts: panels, cards, tabs, key signs, timer rings, symbols |
| `hudlayout.hpp` | where everything in a match goes, for every screen and size. It draws nothing, so the tests can check that nothing overlaps |
| `ui_hud.cpp`, `ui_match.cpp`, `ui_menu.cpp`, `ui_book.cpp` | the fight; messages, death, signals and results; menus; spellbook |
| `effects.*`, `damage.*`, `mixture.*`, `news.hpp`, `wheel.hpp`, `keys.hpp` | what the interface says, without drawing: effects and their time, who hit you and with what, what a mix does, messages, the wheel for pings, keys |

Each kind of message has a place of its own: the match in the banner at the top, things about you above the elements, everyone else in the upper right. Use `Lane` in `news.hpp` for new ones, then nothing replaces anything else.

### Libraries

SDL3 (window, input), GLM, vk-bootstrap, VMA, ENet, cgltf, stb, miniaudio, Dear ImGui and nlohmann/json, plus two additions:

- **volk** loads Vulkan at run time. The game needs no Vulkan loader or SDK to build and shows a proper message if there is no driver.
- **glslang**, only while building, compiles the shaders. That also removes the need for the SDK.

Dear ImGui is used without its ready-made SDL3 and Vulkan backends, because their vcpkg versions pull in extra audio packages and the Vulkan loader. Small replacements are in `client/src/ui_common.cpp` and `client/src/gfx/renderer.cpp`.

### Scripted runs

`wizzwar --headless --script demo.txt --connect host:port` plays without a window and saves screenshots. With `training MAP` or `tutorial start [LESSON]` in the script it needs no server. The commands are listed at the top of `client/src/app.cpp`. `--validation` turns on the Vulkan validation layers if they are installed. Use a current version: 1.3.275 wrongly reports that `pMultisampleState` is NULL (VUID 09026).

### Music and icon

`client/src/music.cpp` makes the notes of a few instruments when the game starts and plays a small score with them live. `client/src/conductor.cpp` decides what fits the moment: calm in the menu and lobby, three levels in a match, a slow tune for The Long Night with bells between the waves, a fast one for the Lich, an ending when it is decided. Changes during a fight wait for the end of the bar. Nothing in there needs a sound device, so the tests cover both.

The icon is drawn in `icon/wizzwar.svg`, with a simpler drawing for the small sizes in `icon/wizzwar_small.svg`. After changing one of them, `scripts/icons.sh` makes all other files again (needs `rsvg-convert` and ImageMagick).

### Find errors and measure

| Tool | What it does |
| --- | --- |
| preset `asan` | finds memory errors and undefined behaviour: `cmake --preset asan && cmake --build --preset asan`, then `scripts/test.sh build/asan/bin/wizzwar_tests` |
| preset `tsan` | the same for errors between threads. Use it for the tests and the server; the game itself can crash inside the graphics driver |
| preset `release` | fully optimised, for measuring |
| `scripts/benchmark.sh NAME` | measures start, loading and drawing. `--compare A B` shows two results side by side |
| `scripts/pictures.sh NAME` | takes the same pictures of all maps and the main spells every time. `--compare A B` counts the pixels that differ |
| `scripts/ui_pictures.sh NAME [PART...]` | photographs every screen and busy fights, at 60, 100 and 160 %, with other keys and all team colours. `--side A B` puts two results next to each other |
| `scripts/readme_pictures.sh [NAME...]` | makes the moving pictures of the README again. Needs ffmpeg |
| `wizzwar_music OUT.wav SECONDS MOOD...` | writes the music into a file, to listen to it without playing: `calm`, `match0`, `match1`, `match2`, `night0`, `night1`, `night2`, `lich1`, `lich2`, `won`, `lost` |
| `wizzwar_stats FOLDER` | adds up the matches a server has recorded, see [hosting](hosting.md#match-statistics) |
| `wizzwar_bots HOST:PORT COUNT [SECONDS] [churn] [lazy]` | fills a server with players who fight on their own. With `churn` they also leave, vanish and come back. With `lazy` they are often not ready, vote, mix the teams and join later |

[Performance](performance.md) lists what has been measured so far, including what did not help.

Sources and licences of models and fonts are listed in [ASSETS.md](../ASSETS.md).
