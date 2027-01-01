# Building and developing

## Build

You need CMake 3.25+, Ninja, Git, a C++20 compiler (GCC 14+, or Visual Studio 2022) and, on Linux, `curl zip unzip tar pkg-config`. No Vulkan SDK is needed.

Get vcpkg into the project folder once. It downloads and builds all libraries, which takes a while the first time.

```sh
git clone https://github.com/microsoft/vcpkg .vcpkg
git -C .vcpkg checkout 0cd8f102740ded67d1f23db399054666f3b95c90
.vcpkg/bootstrap-vcpkg.sh -disableMetrics     # Windows: .vcpkg\bootstrap-vcpkg.bat -disableMetrics
```

**Linux.** On Debian/Ubuntu first run `sudo apt install libx11-dev libxext-dev libxcursor-dev libxi-dev libxfixes-dev libxrandr-dev libxrender-dev libxtst-dev libwayland-dev libxkbcommon-dev libegl-dev` (on Arch: the matching `libx*`, `wayland` and `libxkbcommon` packages).

```sh
cmake --preset linux && cmake --build --preset linux
scripts/test.sh
build/linux/bin/wizzwar
```

**Windows**, in the "x64 Native Tools Command Prompt for VS 2022":

```bat
cmake --preset windows && cmake --build --preset windows
```

**Windows .exe built on Linux** with MinGW-w64: use the preset `windows-cross`. **Only the server**, without graphics libraries: use the preset `server`.

The result is in `build/<preset>/bin`. `wizzwar`, `assets`, `shaders` and `data` belong together.

## Make a release

On Linux with MinGW-w64 (on Arch: `mingw-w64-gcc`), `rsync` and `python3`:

```sh
scripts/release.sh 1.0.1
```

This sets the version, builds and tests everything and puts both packages, the launcher for both systems and a draft of the release notes into `build/dist`. It commits and uploads nothing, but prints the steps that are left. `--clean` deletes the small Ubuntu that it builds the Linux version in.

Which number: the last one for fixes, the middle one for new content or when old and new versions cannot play together, the first one for very big changes.

### What the launcher relies on

The launcher does not update itself, so the ones that people have must be able to install every later release. These things have to stay as they are:

- the address of the repository, and the tag `v1.2.3` of a release that is marked as the latest
- the names `wizzwar-1.2.3-windows-x64.zip` and `wizzwar-1.2.3-linux-x64.tar.gz`, and in each of them one folder with `wizzwar.exe` or `wizzwar` in it
- both launcher files in every release, because the links in the README lead to the latest one

It only installs a higher number than the one it has. To try it without touching your own installation: `wizzwar-launcher --root /tmp/w`. `--api URL` takes the releases from elsewhere, and `--picture STATE FILE` draws one state of the window.

## How it fits together

| Folder | Content |
| --- | --- |
| `shared` | the simulation, spell rules, bots, data loading and network messages; used by both sides |
| `server` | lobby, matches, match files. A library for the server program and for games inside the client |
| `client` | Vulkan 1.3 renderer, input, sound, interface, prediction, reconnecting |
| `launcher` | gets the newest release from GitHub, installs, repairs and starts it. Draws with SDL, so it also opens without Vulkan |
| `tests` | rules, spells, matches, and real connections with latency, loss and interruptions |

- **Network:** the server runs the only true simulation at 60 ticks per second. Clients send inputs, never results. They apply their own inputs at once through the same code (`shared/src/core.cpp`) and correct themselves with every snapshot. Change `kProtocolVersion` in `shared/src/protocol.hpp` with every change to the messages or that code.
- **Bots** return the same inputs as a player and know only what a player could see (`shared/src/bot.cpp`). Tests make sure of it.
- **Interface:** Dear ImGui. Colours, text sizes and spacing are only in `client/src/style.hpp`, the places of everything in a match only in `client/src/hudlayout.hpp`. The tests check contrast and that nothing overlaps.
- **Sound, music, wizards' clothes and icon** are made by code or drawn for the game. After changing `icon/*.svg`, run `scripts/icons.sh`.

## Test and measure

| Tool | What it does |
| --- | --- |
| `scripts/test.sh [-k TEXT] [PROGRAM]` | runs all tests, or those with this in their name |
| preset `asan` | finds memory errors: build it, then `scripts/test.sh build/asan/bin/wizzwar_tests` |
| preset `tsan` | the same for errors between threads. Only for the tests and the server; the game can crash inside the graphics driver |
| `wizzwar --sim-latency 100 --sim-loss 2` | plays with a bad connection. F3 shows ping, loss and the times of each frame |
| `wizzwar --headless --script FILE` | plays without a window and saves screenshots. The commands are at the top of `client/src/app.cpp` |
| `wizzwar_bots HOST:PORT COUNT [SECONDS] [churn] [lazy]` | fills a server with players. With `churn` they leave and come back, with `lazy` they are slow in the lobby |
| `scripts/ui_pictures.sh NAME [PART...]` | photographs every screen in several sizes. `--side A B` puts two results next to each other |
| `scripts/readme_pictures.sh [NAME...]` | makes the moving pictures of the README again. Needs ffmpeg |
| `wizzwar_music OUT.wav SECONDS MOOD...` | writes the music into a file |
| `wizzwar_sounds` | measures how loud every sound seems, and marks those that stick out |

### Performance

Close other programs that use the graphics card, then measure before and after a change:

```sh
scripts/benchmark.sh before           # about a minute and a half
scripts/benchmark.sh after
scripts/benchmark.sh --compare before after
scripts/pictures.sh before            # the same with --compare, to see whether the look has changed
```

These attempts did not help, so there is no need to try them again:

| Attempt | Result |
| --- | --- |
| Own pipeline cache on disk | nothing: the driver already keeps one |
| Smaller colour format only for the glow | within the noise |
| Smaller colour format for everything on High | 4 - 6 % faster, but soft gradients show steps. Only Low uses it |
| Not drawing the back of solid things | 0.5 - 2.6 % faster, too little for the risk of holes |
| Mipmaps for textures and ground | no gain, and the picture changes slightly |
| Even smaller parts of the screen for lights | 0.5 - 2 % faster, but two to four times the work for the processor |
| Contact shading with a cheaper blur | about 1 % |
