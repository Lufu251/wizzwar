#!/bin/bash
# Sets the version, builds the Windows and the Linux version, runs all tests and packs both, and the launcher, into build/dist.
# Usage: scripts/release.sh 1.0.1     scripts/release.sh --clean: deletes the small Ubuntu again
# Nothing is committed or uploaded; the last lines say what is left to do.
#
# The Linux version is built in an Ubuntu 24.04 in build/ubuntu, because a program only starts on systems that are at least as
# new as the one it was built on. It needs no admin rights. The first run downloads it and takes longer, later ones reuse it.
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD/build/ubuntu dist=build/dist
in_ubuntu() { unshare --user --map-auto --map-root-user "$@"; } # some of its files belong to other users than us
fail() { echo "ERROR: $*" >&2; exit 1; }

if [ "${1:-}" = --clean ]; then
    [ ! -d "$root" ] || in_ubuntu rm -rf --one-file-system "$root"
    echo "build/ubuntu is deleted"; exit
fi
v=${1:-}
[[ $v =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || fail "give the new version, for example: scripts/release.sh 1.0.1"
[ -z "$(git tag -l "v$v")" ] || fail "v$v is already released, choose a higher number"
for t in cmake ninja curl rsync python3 unshare newuidmap x86_64-w64-mingw32-g++; do command -v "$t" >/dev/null || fail "$t is not installed"; done
[ -x .vcpkg/vcpkg ] || fail ".vcpkg is missing, see docs/building.md"

sed -i -E "s/^(project\(Wizzwar VERSION )[0-9.]+/\1$v/" CMakeLists.txt
sed -i -E "s/(\"version-string\": \")[0-9.]+/\1$v/" vcpkg.json
grep -q "VERSION $v " CMakeLists.txt && grep -q "\"$v\"" vcpkg.json || fail "could not set the version"

mkdir -p "$dist"
tmp=$(mktemp -d build/release.XXXX)
linux= windows= ticker=
set -m # each build is a group of its own, so that all of it can be stopped
trap 'for p in $linux $windows $ticker; do kill -- -$p 2>/dev/null || true; done; rm -rf "$tmp"' EXIT
trap 'echo "Stopped. Start it again whenever you like." >&2; exit 130' INT TERM HUP
jobs=$(( ($(nproc) + 1) / 2 )) # both versions are built at the same time
files() { git ls-files -z --cached --others --exclude-standard -- "$@" | while IFS= read -rd '' f; do [ ! -e "$f" ] || printf '%s\0' "$f"; done; }

build_linux() {
    if [ ! -e "$root/packages-ready" ]; then
        [ ! -d "$root" ] || in_ubuntu rm -rf --one-file-system "$root" # a setup that was interrupted: start it over
        url=https://cdimage.ubuntu.com/ubuntu-base/releases/24.04/release
        curl -fsS "$url/SHA256SUMS" -o "$tmp/SHA256SUMS"
        f=$(grep -o 'ubuntu-base-24.04[.0-9]*-base-amd64.tar.gz' "$tmp/SHA256SUMS" | sort -V | tail -1)
        curl -fsS "$url/$f" -o "$tmp/$f"
        (cd "$tmp" && sha256sum -c --ignore-missing SHA256SUMS)
        mkdir -p "$root"
        in_ubuntu tar xzf "$tmp/$f" -C "$root"
        mkdir "$root/src"
    fi
    # Compares the contents. What differs gets the current time, so that it is certain to be compiled again
    mkdir "$tmp/src"
    files . | tar c --null -T - | tar x -C "$tmp/src"
    rsync -rlp --checksum --delete --exclude /build --exclude /.vcpkg "$tmp/src/" "$root/src/"
    rsync -a --delete --exclude /buildtrees --exclude /packages --exclude /installed .vcpkg/ "$root/src/.vcpkg/"
    in_ubuntu --mount --pid --fork --kill-child nice -n 10 bash -c '
        set -e; mount --rbind /dev "$0/dev"; mount -t proc proc "$0/proc"
        rm -f "$0/etc/resolv.conf"; cp -L /etc/resolv.conf "$0/etc/resolv.conf"
        exec chroot "$0" /bin/bash /src/scripts/release/ubuntu.sh "$1"' "$root" "$jobs"
}
progress() { # so that a long wait does not look like a crash
    local s
    while sleep 20; do
        s=$(grep -aoE '^(Installing [0-9]+/[0-9]+|\[[0-9]+/[0-9]+\])' build/release-linux.log | tail -1) || true
        case $s in
            Installing*) s="library ${s#Installing }" ;;
            \[*) s="compiling $s" ;;
            *) s="setting up Ubuntu" ;;
        esac
        echo "  Linux: still working, $((SECONDS / 60)) min $((SECONDS % 60)) s, $s"
    done
}
build_windows() {
    cmake --preset windows-cross "-DVCPKG_INSTALL_OPTIONS=--clean-buildtrees-after-build;--clean-packages-after-build" # keeps .vcpkg small
    nice -n 10 cmake --build --preset windows-cross -j "$jobs"
}
# pack NAME FOLDER_OF_THE_PROGRAMS ENDING STRIP LIBRARIES
pack() {
    local d=$tmp/wizzwar-$v-$1 x p
    mkdir -p "$d/licenses"
    files data assets ASSETS.md docs/hosting.md docs/modding.md | tar c --null -T - | tar x -C "$d"
    cp -r "$2/shaders" "$d/"
    for x in wizzwar wizzwar_server wizzwar_stats; do
        "$4" -s -o "$d/$x$3" "$2/$x$3"
        ! grep -qaF "$HOME" "$d/$x$3" || fail "$x$3 contains the path of your home folder"
    done
    for p in cgltf enet glm imgui miniaudio nlohmann-json sdl3 stb vk-bootstrap volk vulkan-headers vulkan-memory-allocator; do cp "$5/$p/copyright" "$d/licenses/$p.txt"; done
    sed "s/@VERSION@/$v/" scripts/release/README.txt >"$d/README.txt"
}
# launcher FOLDER_OF_THE_PROGRAMS ENDING STRIP: one program without a version in its name, so that the links to it never change
launcher() {
    "$3" -s -o "$tmp/wizzwar-launcher$2" "$1/wizzwar-launcher$2"
    ! grep -qaF "$HOME" "$tmp/wizzwar-launcher$2" || fail "wizzwar-launcher$2 contains the path of your home folder"
}
# The launchers that people already have do not update themselves. They only find a game that looks like this
fits_the_launcher() {
    python3 -I - "$1" "$2" "$3" <<'P' || fail "the launcher could not install $1"
import sys, tarfile, zipfile
file, top, program = sys.argv[1:]
names = zipfile.ZipFile(file).namelist() if file.endswith(".zip") else tarfile.open(file).getnames()
sys.exit({n.split("/")[0] for n in names} != {top} or f"{top}/{program}" not in names)
P
}

echo "Building Wizzwar $v for Linux and Windows. Progress: build/release-linux.log and build/release-windows.log"
[ -e "$root/packages-ready" ] || echo "The first time this takes longer: Ubuntu and all libraries have to be set up."
(set -e; build_linux) >build/release-linux.log 2>&1 & linux=$!
(set -e; build_windows) >build/release-windows.log 2>&1 & windows=$!
progress & ticker=$!
wait $windows || { tail -25 build/release-windows.log; fail "the Windows version could not be built, see build/release-windows.log"; }
windows=; echo "Windows: built"
wait $linux || { tail -25 build/release-linux.log; fail "the Linux version could not be built or a test failed, see build/release-linux.log"; }
linux=; kill -- -$ticker; wait $ticker 2>/dev/null || true; ticker=
echo "Linux: built, $(tail -1 build/release-linux.log)"

pack linux-x64 "$root/src/build/linux/bin" "" strip "$root/src/build/linux/vcpkg_installed/x64-linux/share"
cp scripts/release/install-menu-entry.sh "$tmp/wizzwar-$v-linux-x64/"
pack windows-x64 build/windows-cross/bin .exe x86_64-w64-mingw32-strip build/windows-cross/vcpkg_installed/x64-mingw-static/share
cp /usr/share/licenses/mingw-w64-crt/COPYING.MinGW-w64-runtime.txt "$tmp/wizzwar-$v-windows-x64/licenses/mingw-w64-runtime.txt"
sed -i 's/$/\r/' "$tmp/wizzwar-$v-windows-x64/README.txt"
tar czf "$tmp/linux.tar.gz" --owner=0 --group=0 --numeric-owner -C "$tmp" "wizzwar-$v-linux-x64"
(cd "$tmp" && python3 -I -c "import shutil, sys; shutil.make_archive('windows', 'zip', '.', sys.argv[1])" "wizzwar-$v-windows-x64")
launcher "$root/src/build/linux/bin" "" strip
launcher build/windows-cross/bin .exe x86_64-w64-mingw32-strip
tar czf "$tmp/launcher.tar.gz" --owner=0 --group=0 --numeric-owner -C "$tmp" wizzwar-launcher # as a package, so that it stays a program
(cd "$tmp" && python3 -I -m zipfile -c launcher.zip wizzwar-launcher.exe)
fits_the_launcher "$tmp/linux.tar.gz" "wizzwar-$v-linux-x64" wizzwar
fits_the_launcher "$tmp/windows.zip" "wizzwar-$v-windows-x64" wizzwar.exe
mv "$tmp/linux.tar.gz" "$dist/wizzwar-$v-linux-x64.tar.gz"
mv "$tmp/windows.zip" "$dist/wizzwar-$v-windows-x64.zip"
mv "$tmp/launcher.tar.gz" "$dist/wizzwar-launcher-linux-x64.tar.gz"
mv "$tmp/launcher.zip" "$dist/wizzwar-launcher-windows-x64.zip"

notes=$dist/RELEASE_NOTES-$v.md
[ -e "$notes" ] || cat >"$notes" <<N
## What's new

- (write here what has changed)

## Download

**You have the launcher?** Then you have nothing to do: it gets this version by itself.

| System | Launcher, keeps the game up to date | Only this version |
| --- | --- | --- |
| Windows 10 / 11, 64-bit | \`wizzwar-launcher-windows-x64.zip\` | \`wizzwar-$v-windows-x64.zip\` |
| Linux, 64-bit (Ubuntu 24.04 or newer, or similar) | \`wizzwar-launcher-linux-x64.tar.gz\` | \`wizzwar-$v-linux-x64.tar.gz\` |

You need a graphics card and driver with Vulkan 1.3. Unpack the launcher, start it and press Play. Without it, unpack everything into one folder and start \`wizzwar\`; \`README.txt\` explains how to host and join.

The programs are not signed, so Windows may show a warning at the first start.
N
cat <<N

Done:
  $dist/wizzwar-$v-windows-x64.zip
  $dist/wizzwar-$v-linux-x64.tar.gz
  $dist/wizzwar-launcher-windows-x64.zip
  $dist/wizzwar-launcher-linux-x64.tar.gz
  $notes   <- write down what is new

What is left to do:
  1. Unpack one of the packages and try the game.
  2. git add -A && git commit -m "v$v"
     git tag v$v && git push origin main v$v
  3. On GitHub: Releases > Draft a new release, choose the tag v$v, title "Wizzwar v$v",
     paste the release notes, add all four files, publish it as the latest release.
     Always add the launcher too: the links in the README lead to the one of the latest release.
     Do not rename anything, the launchers that people have look for exactly these names.
N
